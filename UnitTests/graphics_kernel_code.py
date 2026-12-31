# MIT License
#
# Copyright (c) 2018-2026 Jakub Melka and Contributors
#
# Permission is hereby granted, free of charge, to any person obtaining a copy
# of this software and associated documentation files (the "Software"), to deal
# in the Software without restriction, including without limitation the rights
# to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
# copies of the Software, and to permit persons to whom the Software is
# furnished to do so, subject to the following conditions:
#
# The above copyright notice and this permission notice shall be included in all
# copies or substantial portions of the Software.
#
# THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
# IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
# FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
# AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
# LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
# OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
# SOFTWARE.

"""Gate of the machine code of Pdf4QtGraphicsKernel (roadmap/transparency-renderer-speed.md, chapter 5.4).

Usage (only the standard library; run it with python -I, after the library is built):

    python -I UnitTests/graphics_kernel_code.py --config <build>/Pdf4QtGraphicsKernel/graphics_kernel_code_<configuration>.ini
    python -I UnitTests/graphics_kernel_code.py --config <the same file> --self-test

The file is written by Pdf4QtGraphicsKernel/CMakeLists.txt. It works with MSVC and clang-cl (dumpbin) and with GCC and
Clang (binutils). The checks:

1. No object contains code for the link-time optimization.
2. No object of a set defines a shared (COMDAT, weak) function, every defined name contains the name of the set.
3. In the finished library, AVX instructions are only in the functions of the AVX2 and AVX-512 classes, AVX-512 only in
   the AVX-512 class (recognized by the encoding EVEX, so also with short registers), and the others have nothing newer
   than SSE2. No class has an extension that the program does not ask the processor for (VNNI, VBMI, AES, ...), and no set
   has a function that runs when the library is loaded.
4. The headers have no code: no function body, template or inline function in their text, and an object made from them
   alone is empty; pdfgraphicskernel_impl.cpp includes no other header.
5. The compiler reports every loop of the kernels as vectorized, except the loops marked NOT VECTORIZED in the source.
6. Every kernel has packed arithmetic with the widest registers of its set, no joined multiplication and addition and
   no call of another function. The list of the kernels is KERNELS below.

The checks 5 and 6 are left out in a debug or instrumented build (sanitizers, coverage), which is not vectorized, and with
--mixing-only (the builds of packages: a slow loop does not end the program on an older computer, a mixed instruction set
does); the output says so. --self-test compiles the bad examples of graphics_kernel_code_probe, which have to be refused.
"""

import argparse
import configparser
import glob
import os
import re
import shlex
import shutil
import struct
import subprocess
import sys
import tempfile

# What has to be in the machine code of a kernel: arithmetic with floats or doubles, only a move (nothing is
# computed) or nothing (a loop that cannot be vectorized)
KERNELS = {name: 'float' for name in '''
    scale addScaled multiply multiplyBy unite uniteWith complement subtract clamp runningCoverage
    over overConstant accumulate accumulateConstant accumulatePremultiplied fillStrokeAlpha mix mixConstant unpremultiply unpremultiplyBy
    convertFromUInt16 convertToUInt16 packArgb32 packRgba64
    sampleBilinear addScaledFromUInt8 addScaledFromUInt16 addProductFromUInt8 addProductFromUInt16 mixColumns combine3 combine4 interpolate sum
    '''.split()}
KERNELS.update({'blend' + mode + variant: 'float' for variant in ('', 'Constant') for mode in '''
    Multiply Screen Overlay Darken Lighten ColorDodge ColorBurn HardLight SoftLight Difference Exclusion
    TintSoftLight TintDifference TintExclusion Hue Saturation Color Luminosity
    '''.split()})
KERNELS.update({'imagePositions': 'double', 'addRowOffset': 'double', 'fill': 'move', 'gather': 'nothing', 'gatherFromUInt8': 'nothing', 'gatherFromUInt16': 'nothing', 'reduceColumns': 'nothing', 'reducePixels': 'nothing',
                'swapBytes': 'nothing', 'interleave': 'nothing', 'deinterleave': 'nothing'})

# The check of the rules of the rows, GCC leaves the constructor of its struct Row as a function too. Only the scalar set of the tests has it in a release build, in another set it would slow down each kernel.
CHECKS_OF_SCALAR_SET = ('checkRows', 'Row')

# Functions the compilers add for the security of the stack; they are at the end of a kernel, not in its loop
ALLOWED_CALLS = ('__stack_chk_fail', '__security_check_cookie', '__chkstk')

# MSVC calls it in the loop for the remainder, which is never run (a row has whole 16 pixels): it computes the square root by
# an instruction and calls the function for a negative number, because of errno
ALLOWED_REMAINDER_CALL = 'sqrtf'

# GCC writes some minimums and maximums for SSE2 as a comparison and a selection by its mask
ARITHMETIC = '(?:mul|add|sub|div|sqrt|min|max|cmp[a-z]*)'
PACKED = {
    'float': {
        'Sse2': (r'^' + ARITHMETIC + r'ps$', 'xmm'),
        'Avx2': (r'^v' + ARITHMETIC + r'ps$', 'ymm'),
        'Avx512': (r'^v' + ARITHMETIC + r'ps$', 'zmm'),
        'Neon': (r'^f(?:mul|add|sub|div|sqrt|min|max|minnm|maxnm|cmgt)(?:\.4s)?$', '4s')},
    'double': {
        'Sse2': (r'^' + ARITHMETIC + r'pd$', 'xmm'),
        'Avx2': (r'^v' + ARITHMETIC + r'pd$', 'ymm'),
        'Avx512': (r'^v' + ARITHMETIC + r'pd$', 'zmm'),
        'Neon': (r'^f(?:mul|add|sub)(?:\.2d)?$', '2d')},
    'move': {
        'Sse2': (r'^mov[au]ps$', 'xmm'),
        'Avx2': (r'^vmov[au]ps$', 'ymm'),
        'Avx512': (r'^vmov[au]ps$', 'zmm'),
        'Neon': (r'^(?:str|stp|stur|st1|dup)(?:\.4s)?$', r'\bq\d|4s')},
}

JOINED = re.compile(r'^(?:vfn?m(?:add|sub)|fn?madd|fn?msub|fml[as])')
AVX = re.compile(r'^v[a-z]')

# Instructions with masks have the encoding VEX, the others of AVX-512 EVEX (\sa Instruction.is_evex)
MASK = re.compile(r'^k(?:mov|and|or|not|x?n?or|xor|add|shift|unpck|test)')

# Extensions that PDFGraphicsKernel::getX64Sets does not test, by their mnemonics: VNNI, IFMA, VBMI, VBMI2, BITALG, VPOPCNTDQ,
# BF16, FP16, VP2INTERSECT, ER, PF, AES, PCLMUL, GFNI, SHA
UNTESTED = re.compile(r'''^(?:v?aes\w+|v?pclmul\w+|v?gf2p8\w+|v?sha\d+\w+|vsm[34]\w+|vpdp\w+|vpmadd52\w+|vpermb|vperm[it]2b|vpmultishiftqb|
    vpcompress[bw]|vpexpand[bw]|vpsh[lr]d[vwdq]\w*|vpopcnt[bwdq]|vpshufbitqmb|vcvtne\w+|vdpbf16ps|vp2intersect[dq]|
    v(?:add|sub|mul|div|min|max|sqrt|rcp|rsqrt|cmp\w*|fn?m(?:add|sub)\w*|reduce|rndscale|scalef)(?:ph|sh)|vexp2p[sd]|vrcp28\w+|vrsqrt28\w+|
    v(?:gather|scatter)pf\w+)$''', re.VERBOSE)

# A function made by the compiler for a variable, whose value is computed when the library is loaded: on every processor
INITIALIZER = re.compile(r'\?\?__[EF]|_GLOBAL__(?:sub_)?[ID]_|__cxx_global_var_init')

# Instructions after SSE2, which the compilers use when they are allowed to (SSE3 - SSE4.2, SSE4a, BMI, MOVBE, LZCNT). TZCNT is not
# here: an older processor runs it as BSF, and the compilers use it so.
NEWER_THAN_SSE2 = re.compile(r'''^(?:addsubp[sd]|haddp[sd]|hsubp[sd]|lddqu|movntdqa|movddup|movs[hl]dup|pshufb|palignr|pabs[bwd]|phadd\w+|
    phsub\w+|pmulhrsw|pmaddubsw|psign[bwd]|blendv?p[sd]|pblendvb|pblendw|dpp[sd]|round[ps][sd]|insertps|extractps|pinsr[bdq]|
    pextr[bdq]|pmulld|pmuldq|pminsb|pminsd|pminu[dw]|pmaxsb|pmaxsd|pmaxu[dw]|packusdw|pmov[sz]x\w+|ptest|pcmpeqq|pcmpgtq|mpsadbw|
    popcnt|crc32\w*|andn[lq]?|bextr|bls(?:i|r|msk)\w?|bzhi|mulx|pdep|pext|rorx|sarx|shlx|shrx|lzcnt\w?|movbe\w?|adcx\w?|adox\w?|rdrand\w?|rdseed\w?|extrq|insertq|movnts[sd]|cmpxchg16b)$''', re.VERBOSE)

# Counters, runtime and initialization of the sanitizers and of the coverage
INSTRUMENTATION = re.compile(r'__|_sub_[ID]_')

SETS = ('Scalar', 'Default', 'Sse2', 'Avx2', 'Avx512', 'Neon')


class GateError(Exception):
    """The gate cannot check anything (a missing tool or file, a failed command)"""


class Instruction:
    """An instruction, code is its first byte"""

    def __init__(self, mnemonic, operands, code=''):
        self.mnemonic = mnemonic
        self.operands = operands
        # The first byte of EVEX; in the 64-bit mode nothing else starts so
        self.is_evex = code.lower() == '62'

    def __str__(self):
        return (self.mnemonic + ' ' + self.operands).strip()


class Function:
    """A function in the machine code: its name as in the object and its instructions"""

    def __init__(self, name):
        self.name = name
        self.instructions = []

    def get_set(self):
        """The set whose class (or function getTable...) it belongs to, None for the others"""
        for name in SETS:
            if re.search(r'(?:PDFGraphicsKernel|getTable)' + name, self.name):
                return name
        return None

    def get_kernel(self):
        """The name of the member of the class of a set, None for the others"""
        match = re.match(r'\?(\w+)@PDFGraphicsKernel[A-Z][a-z0-9]+@pdf@@', self.name)
        if match:
            return match.group(1)
        match = re.match(r'_ZN3pdf\d+PDFGraphicsKernel(?:Avx512|Avx2|Sse2|Scalar|Default|Neon)(\d+)(\w+)', self.name)
        if match:
            # The length and the name are joined: 512 + 8multiply is found by the names of the sets above
            return match.group(2)[:int(match.group(1))]
        return None


class Symbol:
    def __init__(self, name, is_code, is_shared, is_external):
        self.name = name
        self.is_code = is_code
        self.is_shared = is_shared
        self.is_external = is_external


class Toolchain:
    """Compiler and the tools reading the objects"""

    def __init__(self, library):
        self.compiler = library['compiler']
        self.is_msvc_like = library['frontend'] == 'MSVC' or library['compiler_id'] == 'MSVC'
        self.is_msvc = library['compiler_id'] == 'MSVC'
        self.is_gcc = library['compiler_id'] == 'GNU'
        if self.is_msvc_like:
            self.dumpbin = self.find_dumpbin(library['linker'])
        else:
            self.objdump = self.find_tool('objdump')
            self.readelf = self.find_tool('readelf')
            self.nm = self.find_tool('nm')

    def find_dumpbin(self, linker):
        folders = [os.path.dirname(self.compiler), os.path.dirname(linker)]
        visual_studio = re.split(r'/Tools/(?:Llvm|MSVC)/', self.compiler.replace('\\', '/'))[0]
        folders += sorted(glob.glob(glob.escape(visual_studio) + '/Tools/MSVC/*/bin/Hostx64/x64'), reverse=True)
        for folder in folders:
            path = os.path.join(folder, 'dumpbin.exe')
            if os.path.isfile(path):
                return path
        path = shutil.which('dumpbin')
        if not path:
            raise GateError('dumpbin was not found')
        return path

    def find_tool(self, name):
        """The tool of the compiler: a cross compiler has a prefix"""
        match = re.match(r'(.*-)(?:g\+\+|c\+\+|gcc)(?:-\d+)?$', os.path.basename(self.compiler))
        for candidate in ([match.group(1) + name] if match else []) + [name, 'llvm-' + name]:
            path = shutil.which(candidate)
            if path:
                return path
        raise GateError(name + ' was not found')

    def run(self, arguments, is_checked=True):
        environment = dict(os.environ, LC_ALL='C', VSLANG='1033')
        result = subprocess.run(arguments, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, env=environment, check=False)
        output = result.stdout.decode('utf-8', errors='replace')
        if is_checked and result.returncode != 0:
            raise GateError('command failed: ' + ' '.join(arguments) + '\n' + output)
        return output

    def compile(self, source, target, flags):
        if self.is_msvc_like:
            return self.run([self.compiler, '/nologo', '/c', '/std:c++20', *flags, '/Fo' + target, source])
        return self.run([self.compiler, '-c', '-std=c++20', '-fPIC', *flags, '-o', target, source])

    def get_report_flags(self):
        if self.is_msvc:
            return ['/Qvec-report:2']
        if self.is_gcc:
            return ['-fopt-info-vec-optimized']
        prefix = '/clang:' if self.is_msvc_like else ''
        return [prefix + '-Rpass=loop-vectorize', prefix + '-Rpass-missed=loop-vectorize']

    @staticmethod
    def get_vectorized_lines(report):
        """Lines of the loops, which the compiler reports as vectorized"""
        patterns = (r'\((\d+)\) ?: info C5001:', r':(\d+):\d+: optimized: +loop vectorized', r'[:(](\d+)[:,]\d+\)?: remark: vectorized loop')
        return {int(line) for pattern in patterns for line in re.findall(pattern, report)}

    # Objects

    def is_link_time_object(self, path):
        with open(path, 'rb') as file:
            data = file.read(64)
        if data[:4] in (b'BC\xc0\xde', b'\xde\xc0\x17\x0b'):
            return True
        if self.is_msvc_like:
            return is_anonymous_coff(data)
        return '.gnu.lto_' in self.run([self.readelf, '-S', '-W', path])

    def get_symbols(self, path):
        """Symbols defined in the object"""
        if self.is_msvc_like:
            return read_coff_symbols(path)
        symbols = []
        for line in self.run([self.nm, '--defined-only', '-P', path]).splitlines():
            parts = line.split()
            if len(parts) >= 2 and len(parts[1]) == 1:
                kind = parts[1]
                symbols.append(Symbol(parts[0], kind in 'TtWwi', kind in 'WwVvu', kind.isupper() or kind in 'wvu'))
        return symbols

    def get_functions(self, path, map_path=None):
        """Functions with their instructions; a library of Windows needs the map of the linker"""
        if self.is_msvc_like:
            return parse_dumpbin(self.run([self.dumpbin, '/nologo', '/disasm', path]), read_map(map_path) if map_path else None)
        return parse_objdump(self.run([self.objdump, '-d', '-r', path]))


BIG_OBJECT_CLASS = bytes.fromhex('c7a1bad1eebaa94baf20faf66aa4dcb8')


def is_anonymous_coff(data):
    """An object of MSVC without machine code (/GL): an anonymous header, which is not the one of /bigobj"""
    return data[:4] == b'\x00\x00\xff\xff' and data[12:28] != BIG_OBJECT_CLASS


def read_coff_symbols(path):
    with open(path, 'rb') as file:
        data = file.read()
    if is_anonymous_coff(data) or data[:2] == b'BC':
        return []
    if data[:4] == b'\x00\x00\xff\xff':
        section_count, symbol_offset, symbol_count = struct.unpack_from('<III', data, 44)
        section_offset, symbol_size, symbol_format = 56, 20, '<IiHBB'
    else:
        section_count, _, symbol_offset, symbol_count, optional_size = struct.unpack_from('<HIIIH', data, 2)
        section_offset, symbol_size, symbol_format = 20 + optional_size, 18, '<IhHBB'
    sections = [struct.unpack_from('<I', data, section_offset + 40 * i + 36)[0] for i in range(section_count)]
    strings = symbol_offset + symbol_count * symbol_size

    symbols = []
    i = 0
    while i < symbol_count:
        offset = symbol_offset + i * symbol_size
        _, section, kind, storage, auxiliary_count = struct.unpack_from(symbol_format, data, offset + 8)
        if data[offset:offset + 4] == b'\0\0\0\0':
            start = strings + struct.unpack_from('<I', data, offset + 4)[0]
            name = data[start:data.index(b'\0', start)]
        else:
            name = data[offset:offset + 8].rstrip(b'\0')
        i += 1 + auxiliary_count
        # External and static symbols, without the symbols of the sections themselves
        if section <= 0 or storage not in (2, 3) or name.startswith(b'.') or (storage == 3 and auxiliary_count):
            continue
        flags = sections[section - 1]
        symbols.append(Symbol(name.decode('latin-1'), bool(flags & 0x20), bool(flags & 0x1000), storage == 2))
    return symbols


def read_map(path):
    """Addresses and names of the symbols in the map of the linker"""
    symbols = []
    with open(path, encoding='utf-8', errors='replace') as file:
        for line in file:
            match = re.match(r'\s*[0-9a-f]{4}:[0-9a-f]{8}\s+(\S+)\s+([0-9a-f]{8,16})\s', line, re.IGNORECASE)
            if match:
                symbols.append((int(match.group(2), 16), match.group(1)))
    if not symbols:
        raise GateError('no symbols in the map ' + path)
    return sorted(symbols)


def parse_dumpbin(text, symbols=None):
    functions = []
    current = None
    index = 0
    for line in text.splitlines():
        match = re.match(r'^  ([0-9A-F]{8,16}): ((?:[0-9A-F]{2} )+) *(?:([a-z]\w*)\s*(.*))?$', line)
        if match:
            address = int(match.group(1), 16)
            if symbols is not None:
                while index < len(symbols) and symbols[index][0] <= address:
                    current = Function(symbols[index][1])
                    functions.append(current)
                    index += 1
            mnemonic, operands = match.group(3), match.group(4) or ''
            if mnemonic in ('rep', 'repne', 'lock', 'bnd', 'data16'):
                mnemonic, _, operands = operands.partition(' ')
            if mnemonic:
                if current is None:
                    current = Function('')
                    functions.append(current)
                current.instructions.append(Instruction(mnemonic, operands.strip(), match.group(2)[:2]))
            continue
        match = re.match(r'^([^\s:]+)(?: \(.*\))?:$', line)
        if match and symbols is None:
            current = Function(match.group(1))
            functions.append(current)
    return [function for function in functions if function.instructions]


def parse_objdump(text):
    functions = []
    current = None
    for line in text.splitlines():
        match = re.match(r'^[0-9a-f]+ <(.+)>:$', line)
        if match:
            current = Function(match.group(1))
            functions.append(current)
            continue
        match = re.match(r'^\s*[0-9a-f]+:\s+R_\w+\s+(\S+)', line)
        if match:
            if current and current.instructions:
                current.instructions[-1].operands += ' <' + re.split(r'[-+]0x', match.group(1))[0] + '>'
            continue
        # Address, bytes, instruction; the second line of a long instruction has only bytes
        match = re.match(r'^\s*[0-9a-f]+:\s*([0-9a-f]{2,8})[0-9a-f ]*\t(.*)$', line)
        if match and current:
            parts = [part for part in match.group(2).split('#')[0].split() if part not in ('rep', 'repz', 'repnz', 'lock', 'bnd', 'notrack', 'data16', 'cs', '{vex}', '{evex}')]
            if parts:
                current.instructions.append(Instruction(parts[0], ' '.join(parts[1:]), match.group(1)))
    return functions


# Checks. Each returns a list of problems.

def check_object(toolchain, path, set_name, is_debug, is_instrumented=False):
    """1 and 2: no code for the link-time optimization, no shared function, the name of the set in all names"""
    if toolchain.is_link_time_object(path):
        return ['{}: code for the link-time optimization'.format(path)]

    problems = []
    symbols = toolchain.get_symbols(path)
    if set_name is None:
        return problems
    if not any(symbol.is_code for symbol in symbols):
        problems.append('{}: no function was found'.format(path))
    for symbol in symbols:
        if is_instrumented and INSTRUMENTATION.match(symbol.name) and set_name not in symbol.name:
            continue
        if symbol.is_code:
            if INITIALIZER.search(symbol.name):
                problems.append('{}: the function {} runs when the library is loaded, on every processor'.format(path, symbol.name))
            elif set_name not in symbol.name:
                problems.append('{}: the function {} does not belong to the set {}'.format(path, symbol.name, set_name))
            # The helpers are not inlined in a debug build; their names differ in each set
            elif symbol.is_shared and not is_debug:
                problems.append('{}: the function {} is shared, the linker may join it with another one'.format(path, symbol.name))
        elif symbol.is_external and set_name not in symbol.name and not re.match(r'__(?:real|xmm|ymm|zmm)@', symbol.name):
            problems.append('{}: the data {} do not belong to the set {}'.format(path, symbol.name, set_name))
    return problems


def check_mixing(functions, place, is_x64):
    """3: the instruction sets in the finished library"""
    problems = []
    if not is_x64:
        return problems
    for function in functions:
        set_name = function.get_set()
        for instruction in function.instructions:
            mnemonic = instruction.mnemonic
            text = '{}: {} in {}'.format(place, instruction, function.name)
            is_avx = AVX.match(mnemonic) or MASK.match(mnemonic) or instruction.is_evex
            if UNTESTED.match(mnemonic):
                problems.append(text + ', an extension that the program does not test')
                break
            if is_avx and set_name not in ('Avx2', 'Avx512'):
                problems.append(text + ', an AVX instruction outside of the AVX2 and AVX-512 classes')
                break
            if set_name == 'Avx2' and (instruction.is_evex or MASK.match(mnemonic)):
                problems.append(text + ', an AVX-512 instruction in the AVX2 class')
                break
            if NEWER_THAN_SSE2.match(mnemonic) and set_name not in ('Avx2', 'Avx512'):
                problems.append(text + ', an instruction newer than SSE2')
                break
    return problems


def check_kernels(functions, set_name, place, kernels=None):
    """6: packed arithmetic, no joined multiplication and addition, no call"""
    kernels = kernels or KERNELS
    problems = []
    found = set()
    for function in functions:
        joined = [instruction for instruction in function.instructions if JOINED.match(instruction.mnemonic)]
        if joined:
            problems.append('{}: {} joins a multiplication and an addition in {}'.format(place, joined[0], function.name))
        kernel = function.get_kernel()
        if kernel is None or function.get_set() != set_name:
            continue
        has_square_root = any(instruction.mnemonic == 'call' and instruction.operands == ALLOWED_REMAINDER_CALL for instruction in function.instructions)
        for instruction in function.instructions:
            operands = instruction.operands
            is_call = instruction.mnemonic in ('call', 'callq', 'bl', 'blr')
            # A jump out of the function has a relocation or a name instead of an address
            is_jump = instruction.mnemonic in ('jmp', 'jmpq', 'b') and ('?' in operands or re.search(r'<(?!.*' + re.escape(function.name) + ')', operands) is not None)
            if set_name != 'Scalar' and (is_call or is_jump) and operands != ALLOWED_REMAINDER_CALL and not any(name in operands for name in ALLOWED_CALLS):
                problems.append('{}: the kernel {} calls {}'.format(place, kernel, operands))
        if set_name == 'Scalar' and kernel in CHECKS_OF_SCALAR_SET:
            continue
        if kernel not in kernels:
            problems.append('{}: the function {} is not in the list KERNELS of the gate'.format(place, kernel))
            continue
        found.add(kernel)
        if set_name in ('Scalar', 'Default') or kernels[kernel] == 'nothing':
            continue
        pattern, register = PACKED[kernels[kernel]][set_name]
        packed = {instruction.mnemonic for instruction in function.instructions if re.match(pattern, instruction.mnemonic) and re.search(register, str(instruction))}
        if has_square_root and not any('sqrt' in mnemonic for mnemonic in packed):
            problems.append('{}: the kernel {} calls sqrtf and has no packed square root'.format(place, kernel))
        if not packed:
            problems.append('{}: the kernel {} has no packed instruction with the registers {}'.format(place, kernel, register))
    for kernel in sorted(set(kernels) - found):
        problems.append('{}: the kernel {} was not found'.format(place, kernel))
    return problems


def check_report(source, report):
    """5: every loop is reported as vectorized or marked"""
    with open(source, encoding='utf-8') as file:
        lines = file.read().splitlines()
    vectorized = Toolchain.get_vectorized_lines(report)
    problems = []
    function = ''
    is_checking_code = False
    for number, line in enumerate(lines, 1):
        if line.startswith('#if defined(PDF4QT_KERNEL_CHECKED)'):
            is_checking_code = True
        elif line.startswith('#endif'):
            is_checking_code = False
        match = re.match(r'^\w.*::(\w+)\(', line)
        if match:
            function = match.group(1)
        if is_checking_code or not re.match(r'\s+(?:for|while|do)\b', line) or 'NOT VECTORIZED:' in line or number in vectorized:
            continue
        problems.append('{}:{}: a loop of {} is not vectorized'.format(source, number, function))
    if not vectorized:
        problems.append('{}: the compiler reported no vectorized loop'.format(source))
    return problems


def strip_comments(text):
    return re.sub(r'//[^\n]*|/\*.*?\*/', '', text, flags=re.DOTALL)


def check_header_text(path):
    """4: only declarations"""
    with open(path, encoding='utf-8') as file:
        text = strip_comments(file.read())
    problems = []
    for word in re.findall(r'\b(?:template|inline|constexpr|consteval|auto|operator\s*""|static_assert|requires)\b', text):
        problems.append('{}: {} in a header, which may have only declarations'.format(path, word))
    if re.search(r'\)\s*(?:const\s*|noexcept\s*|override\s*)*(?::[^:;{]*)?\{', text):
        problems.append('{}: a function with a body in a header'.format(path))
    for name in re.findall(r'#\s*include\s*[<"]([^>"]*)[>"]', text):
        if name != 'pdf4qtgraphicskernel_export.h':
            problems.append('{}: the header includes {}'.format(path, name))
    return problems


def check_includes(path):
    with open(path, encoding='utf-8') as file:
        names = re.findall(r'#\s*include\s*[<"]([^>"]*)[>"]', strip_comments(file.read()))
    return ['{}: includes {}, only pdfgraphicskernel.h is allowed'.format(path, name) for name in names if name != 'pdfgraphicskernel.h']


def check_empty_object(toolchain, path, place, is_instrumented=False):
    return ['{}: the headers define {}'.format(place, symbol.name) for symbol in toolchain.get_symbols(path)
            if symbol.is_code and not (is_instrumented and INSTRUMENTATION.match(symbol.name))]


def is_on(value):
    return value.upper() in ('1', 'ON', 'TRUE')


def get_flags(section, name):
    return [flag for flag in section[name].split(';') if flag]


def check_library(config, folder, is_mixing_only):
    library = config['library']
    toolchain = Toolchain(library)
    is_debug = is_on(library['debug'])
    is_instrumented = is_on(library['instrumented'])
    is_vectorized = not is_debug and not is_instrumented and not is_mixing_only
    set_names = [name for name in config.sections() if name != 'library']
    is_x64 = 'Sse2' in set_names
    source = os.path.join(library['source'], 'pdfgraphicskernel_impl.cpp')
    headers = [os.path.join(library['source'], name) for name in ('pdfgraphicskernel.h', 'pdfgraphicskernelmemory.h')]
    common_flags = shlex.split(library['flags'])
    include_flags = ['-I' + library['source'], '-I' + library['export']]

    problems = []
    for path in get_flags(library, 'objects'):
        problems += check_object(toolchain, path, None, is_debug)
    for header in headers:
        problems += check_header_text(header)
    problems += check_includes(source)

    header_source = os.path.join(folder, 'headers.cpp')
    with open(header_source, 'w', encoding='ascii') as file:
        file.write(''.join('#include "{}"\n'.format(os.path.basename(header)) for header in headers))

    for name in set_names:
        flags = common_flags + get_flags(config[name], 'flags')
        objects = get_flags(config[name], 'objects')
        if not objects:
            raise GateError('the set {} has no object'.format(name))
        for path in objects:
            problems += check_object(toolchain, path, name, is_debug, is_instrumented)
            if is_vectorized:
                problems += check_kernels(toolchain.get_functions(path), name, path)

        header_object = os.path.join(folder, 'headers_' + name + '.obj')
        toolchain.compile(header_source, header_object, flags + include_flags)
        problems += check_empty_object(toolchain, header_object, name, is_instrumented)

        if is_vectorized and name not in ('Scalar', 'Default'):
            definitions = ['-D' + definition for definition in get_flags(config[name], 'definitions')]
            report = toolchain.compile(source, os.path.join(folder, 'report_' + name + '.obj'), flags + include_flags + definitions + toolchain.get_report_flags())
            problems += ['{}: {}'.format(name, problem) for problem in check_report(source, report)]

    functions = toolchain.get_functions(library['file'], library['map'] or None)
    counts = {name: sum(function.get_set() == name for function in functions) for name in set_names}
    for name, count in counts.items():
        if count < len(KERNELS):
            problems.append('{}: only {} functions of the set {} were found, are the symbols stripped?'.format(library['file'], count, name))
    problems += check_mixing(functions, library['file'], is_x64)

    print('{}: {} functions ({})'.format(library['file'], len(functions), ', '.join('{} {}'.format(name, count) for name, count in counts.items())))
    if not is_vectorized:
        reason = 'a debug build' if is_debug else 'an instrumented build' if is_instrumented else '--mixing-only'
        print('NOT CHECKED: the vectorization (checks 5 and 6), {}'.format(reason))
    return problems


def self_test(config, folder):
    """Compiles the examples of graphics_kernel_code_probe; the first one is right, each of the others has to be refused"""
    toolchain = Toolchain(config['library'])
    probes = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'graphics_kernel_code_probe')
    is_x64 = 'Sse2' in config.sections()
    failures = []
    count = 0

    if toolchain.is_msvc:
        optimization, joined_flags, link_time_flags = ['/O2', '/Gy-'], ['/fp:contract'], ['/GL']
        avx2_flags = ['/arch:AVX2']
    elif toolchain.is_msvc_like:
        optimization, joined_flags, link_time_flags = ['/O2', '/Gy-', '/clang:-ffp-contract=off'], ['/clang:-ffp-contract=fast'], ['-flto']
        avx2_flags = ['/clang:-march=x86-64-v3']
    else:
        optimization, joined_flags, link_time_flags = ['-O3', '-ffp-contract=off'], ['-ffp-contract=fast'], ['-flto']
        avx2_flags = ['-march=x86-64-v3']
    set_name, set_flags = ('Avx2', avx2_flags) if is_x64 else ('Neon', [])

    def compile_probe(name, flags, class_set=set_name):
        source = os.path.join(probes, name)
        target = os.path.join(folder, '{}_{}.obj'.format(os.path.splitext(name)[0], len(os.listdir(folder))))
        report = toolchain.compile(source, target, optimization + flags + ['-DPDF4QT_KERNEL_CLASS=PDFGraphicsKernel' + class_set] + toolchain.get_report_flags())
        return source, target, report

    def expect(title, problems, pattern):
        """The problems have to contain the pattern; None: there may be no problem"""
        nonlocal count
        count += 1
        if pattern is None and problems:
            failures.append('{}: refused: {}'.format(title, problems))
        elif pattern is not None and not any(re.search(pattern, problem) for problem in problems):
            failures.append('{}: not refused by "{}", found {}'.format(title, pattern, problems))

    # The right kernel, all checks
    source, target, report = compile_probe('probe_good.cpp', set_flags)
    kernels = {'accumulate': 'float'}
    expect('right kernel, object', check_object(toolchain, target, set_name, False), None)
    expect('right kernel, code', check_kernels(toolchain.get_functions(target), set_name, 'probe', kernels), None)
    expect('right kernel, report', check_report(source, report), None)
    expect('right kernel, mixing', check_mixing(toolchain.get_functions(target), 'probe', is_x64), None)
    expect('missing kernel', check_kernels(toolchain.get_functions(target), set_name, 'probe', {'accumulate': 'float', 'other': 'float'}), 'other was not found')
    expect('unknown kernel', check_kernels(toolchain.get_functions(target), set_name, 'probe', {'other': 'float'}), 'not in the list')

    # Link-time optimization
    _, target, _ = compile_probe('probe_good.cpp', set_flags + link_time_flags)
    expect('link-time optimization', check_object(toolchain, target, set_name, False), 'link-time')

    # A template shared by two sets: each object has its own copy of the function under the same name
    for class_set, flags in ((set_name, set_flags), ('Sse2' if is_x64 else 'Scalar', [])):
        _, target, _ = compile_probe('probe_template.cpp', flags, class_set)
        expect('shared template, ' + class_set, check_object(toolchain, target, class_set, False), 'does not belong|do not belong')

    # A shared function whose name is right
    _, target, _ = compile_probe('probe_inline.cpp', set_flags)
    expect('shared member function', check_object(toolchain, target, set_name, False), 'is shared')

    # Loops that are not vectorized
    for name in ('probe_continue.cpp', 'probe_call.cpp'):
        source, target, report = compile_probe(name, set_flags)
        problems = check_kernels(toolchain.get_functions(target), set_name, 'probe', kernels)
        expect(name + ', report', check_report(source, report), 'is not vectorized')
        expect(name + ', code', problems, 'has no packed instruction' if name == 'probe_continue.cpp' else 'calls')

    if is_x64:
        # A joined multiplication and addition gives other bits
        _, target, _ = compile_probe('probe_good.cpp', set_flags + joined_flags)
        expect('joined operations', check_kernels(toolchain.get_functions(target), set_name, 'probe', kernels), 'joins')

        # A function of the basic class with the flags of AVX2, and a function without a class
        _, target, _ = compile_probe('probe_good.cpp', avx2_flags, 'Sse2')
        expect('AVX in the SSE2 class', check_mixing(toolchain.get_functions(target), 'probe', True), 'outside of the AVX2')
        expect('narrow registers', check_kernels(toolchain.get_functions(target), 'Sse2', 'probe', kernels), 'has no packed instruction')
        _, target, _ = compile_probe('probe_template.cpp', avx2_flags)
        expect('AVX in a shared function', check_mixing(toolchain.get_functions(target), 'probe', True), 'outside of the AVX2')
        avx512_flags = ['/arch:AVX512'] if toolchain.is_msvc else ['/clang:-march=x86-64-v4', '/clang:-mprefer-vector-width=512'] if toolchain.is_msvc_like else ['-march=x86-64-v4', '-mprefer-vector-width=512']
        _, target, _ = compile_probe('probe_good.cpp', avx512_flags)
        expect('AVX-512 in the AVX2 class', check_mixing(toolchain.get_functions(target), 'probe', True), 'an AVX-512 instruction')

    # The check of the rows is only in the scalar set
    expect('check in the scalar set', check_kernels([Function('_ZN3pdf23PDFGraphicsKernelScalar' + name) for name in ('9checkRowsEv', '3RowEv', '5scaleEv')], 'Scalar', 'probe', {'scale': 'nothing'}), None)
    expect('check in another set', check_kernels([Function('_ZN3pdf21PDFGraphicsKernelAvx2' + name) for name in ('9checkRowsEv', '5scaleEv')], 'Avx2', 'probe', {'scale': 'nothing'}), 'the function checkRows is not in the list')

    # A variable computed when the library is loaded
    _, target, _ = compile_probe('probe_initializer.cpp', set_flags)
    expect('initializer', check_object(toolchain, target, set_name, False), 'runs when the library is loaded')

    # Instructions that the compilers do not use by the flags of the sets: listings of both tools with one instruction in a
    # function, its name says whether it is right
    for name, parse in (('listing_dumpbin.txt', parse_dumpbin), ('listing_objdump.txt', parse_objdump)):
        with open(os.path.join(probes, name), encoding='ascii') as file:
            functions = parse(file.read())
        expect(name + ', all functions are read', [] if len(functions) == 14 else ['{} functions'.format(len(functions))], None)
        for function in functions:
            is_right = 'right' in function.name
            expect('{}, {} in {}'.format(name, function.instructions[0], function.name), check_mixing([function], name, True), None if is_right else re.escape(str(function.instructions[0])))

    # Code in a header, and a header of the standard library in the source of the kernels
    expect('code in a header', check_header_text(os.path.join(probes, 'probe_header.h')), 'with a body')
    expect('template in a header', check_header_text(os.path.join(probes, 'probe_header.h')), 'template')
    expect('include in a header', check_header_text(os.path.join(probes, 'probe_include.h')), 'the header includes cmath')
    _, target, _ = compile_probe('probe_header.cpp', set_flags)
    expect('object of a header', check_empty_object(toolchain, target, 'probe'), 'define')
    expect('include in a kernel', check_includes(os.path.join(probes, 'probe_include.h')), 'is allowed')

    print('Self-test: {} checks, {} failures'.format(count, len(failures)))
    return failures


def main():
    parser = argparse.ArgumentParser(description='Gate of the machine code of Pdf4QtGraphicsKernel')
    parser.add_argument('--config', required=True, help='graphics_kernel_code_<configuration>.ini of the build tree')
    parser.add_argument('--mixing-only', action='store_true', help='leave out the checks of the vectorization')
    parser.add_argument('--self-test', action='store_true', help='check that the bad examples of graphics_kernel_code_probe are refused')
    arguments = parser.parse_args()

    config = configparser.ConfigParser(interpolation=None, delimiters=('=',))
    if not config.read(arguments.config, encoding='utf-8'):
        print('FAIL: {} was not found'.format(arguments.config))
        return 1

    with tempfile.TemporaryDirectory(dir=os.path.dirname(os.path.abspath(arguments.config))) as folder:
        try:
            problems = self_test(config, folder) if arguments.self_test else check_library(config, folder, arguments.mixing_only)
        except GateError as error:
            problems = [str(error)]
    for problem in problems:
        print('FAIL: ' + problem)
    if not problems:
        print('OK')
    return 1 if problems else 0


if __name__ == '__main__':
    sys.exit(main())
