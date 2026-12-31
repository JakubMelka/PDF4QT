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

"""Systematic mutation run: does a test fail, when one place of a source is changed? (arch/tests.md, "Mutation run")

Usage (only the standard library; run it with python -I, Windows with a release tree of MSVC and Ninja, which is built):

    python -I UnitTests/mutation_run.py --tree <build dir> [options] <source> ...

    <source>         a .cpp of a library or of a test, a path from the root of the repository; its header of the same name is
                     mutated too (constants, inline functions), then every source of the linked programs including it is compiled
    --tests A,B      programs of the tests in the order of their first use, default TESTS below; "A:function" leaves the function out
    --out DIR        results, copies of the sources and programs (default <tree>/mutation)
    --jobs N         workers, each has one process at a time (default 8), of the lowest priority
    --sample N       only N mutations of each source, chosen by --seed (default 1)
    --share N        only one of N mutations, which are not in mutation_known.txt, and at least one of each function. The keys and --seed
                     choose them, not the results, so it is the same share in each run
    --base COMMIT    only the lines changed since the commit
    --lines A-B      only these lines of the source (one source without its header)
    --functions A,B  only the member functions with these names (one source without its header); --functions=-A all but this one
    --rules A,B      only these rules (RULES below)
    --repeat S,S     repeat the mutations with these results: survived, timeout, killed, broken, equivalent, or a key;
                     those of mutation_known.txt only by their key or by "known"
    --list           print the mutations, run nothing
    --report         print the table and the survivors of the results, run nothing
    --minutes N      end after this time (it is always possible to continue, also after a break by Ctrl+C)
    --users N        a header read by more sources is not mutated, one compilation of them would take minutes (default 40)
    --self-test      checks the script itself; with --tree, or with a build directory in the variable of the environment
                     PDF4QT_MUTATION_RUN_TREE, also by the compiler of the tree (two minutes)
    --alone          a program for each mutation and all the tests, for a result that surprises; one that has survived with the same
                     tests is run only by the functions that found another value there

The sources are never changed: a worker compiles a changed copy, links the libraries and the tests, which contain the source, again
and runs the tests. The first failure ends them. The functions of a test, which have found the mutations of the near lines, are run
first. A test without an answer for 5 times its usual time has found the mutation too (it gets more, when other programs take the
processor).

All mutations of a source are in one program, and a variable of the environment says, which one is on:

1. The condition of an if, the value of a variable, a statement and so on are there once as they are and once more with each of their
   mutations (class Instrumenter). What the compiler refuses there is left out by the lines of its errors.
2. A second program records for each function of the tests, which mutations are reached and whether their value is ever another one. The
   other value is computed in advance, only when it has no side effect. A mutation, which is never reached, is a gap of the coverage;
   both it and one, whose value is never another one, survive without any run.
3. Each of the others runs alone in a process, only with the functions of the tests, in which its value was another one: first those
   that found the near mutations, the quick ones and those with the most differences.

The rows of a function of the tests, which takes longer than 0.3 s, are divided into parts for 2 and 3. If a part does not pass alone
(the rows need one another), the function stays whole.

What cannot be a condition (a constexpr constant, the declaration in an if) gets a program of its own, a part of them as copies of their
functions in common programs. If the end of a function is reached without its return, the program says nothing, and a program of its own
decides. --alone compiles every mutation and runs all the tests: slow, but it depends on nothing of this.

Every mutation has a line in results.jsonl with a key made of its function and of the text of its line, so a run goes on, where the last
one ended. A result is used again, when nothing has changed in its function. A survivor is asked again also after a change of the
tests (their sources, --tests); those of mutation_known.txt are not. What the function calls is not compared: use a new --out
for a run that decides. The results: killed (with the test), timeout; survived (with the reason, when it was not run); equivalent = the
same object code, only in a program of its own; broken = it cannot be compiled, it is not counted.
mutation_known.txt beside this script has the survivors judged by a man: "<key> <reason>".
"""

import argparse
import bisect
import collections
import concurrent.futures
import copy
import ctypes
import glob
import hashlib
import json
import math
import os
import queue
import random
import re
import shutil
import subprocess
import sys
import tempfile
import threading
import time

# Tests of the sources; the quick ones and those written for the source are the first ones. A program that is not in the tree is left out.
TESTS = {
    'pdfpathboolean': 'UnitTestsPathBoolean,UnitTestsRasterClip,UnitTestsPainterUtils,UnitTestsRedact,UnitTestsPageDrawing,UnitTestsRasterCoverage',
    'pdfrasterresolver': 'UnitTestsRasterResolver,UnitTestsRasterCoverage,UnitTestsRasterClip',
    'pdfrastercoverage': 'UnitTestsRasterClip,UnitTestsRasterCoverage,UnitTestsRasterPattern:randomPages,UnitTestsRasterDrawList,UnitTestsCompositor,UnitTestsTileRenderer',
    'pdfrastercolors': 'UnitTestsRasterColor,UnitTestsRasterSink,UnitTestsRasterDrawList,UnitTestsTileRenderer,UnitTestsCompositor',
    'pdfrastersink': 'UnitTestsRasterSink,UnitTestsTileRenderer,UnitTestsRasterDrawList,UnitTestsCompositor',
    'pdfrasterdrawlist': 'UnitTestsRasterDrawList,UnitTestsRasterColor,UnitTestsRasterSoftMask:randomPages,UnitTestsRasterPattern:randomPages,UnitTestsRasterImage,UnitTestsTileRenderer,UnitTestsCompositor',
    'pdftilerenderer': 'UnitTestsTileRenderer,UnitTestsRasterSink,UnitTestsRasterColor,UnitTestsRasterSoftMask:randomPages,UnitTestsRasterPattern:randomPages,UnitTestsRasterDrawList,UnitTestsCompositor',
    'pdfrasterscenerecorder': 'UnitTestsRasterScene,UnitTestsDefaultColorSpaces',
    'pdfpagecontentprocessor': 'UnitTestsDefaultColorSpaces,UnitTestsPageDrawing,UnitTestsRasterScene,UnitTestsContentProcessor,UnitTestsTransparencyRenderer',
    'pdfrastersources': 'UnitTestsRasterImage,UnitTestsRasterShading,UnitTestsRasterPattern:randomPages,UnitTestsRasterSoftMask:randomPages',
    'pdfdecodedimage': 'UnitTestsDecodedImage,UnitTestsRasterImage',
    'pdfrasterimage': 'UnitTestsRasterImage,UnitTestsDecodedImage,UnitTestsRasterPattern:randomPages',
    'pdfimage': 'UnitTestsImageOptimizer,UnitTestsDecodedImage,UnitTestsRasterImage,UnitTestsColorsAndShadings,UnitTestsDocumentColorSpaces,UnitTestsPageDrawing',
    'pdfrastersoftmask': 'UnitTestsRasterSoftMask:randomPages,UnitTestsRasterPattern:randomPages',
    'pdfrasterpattern': 'UnitTestsRasterPattern:randomPages,UnitTestsRasterSoftMask:randomPages',
    'pdfrastershading': 'UnitTestsRasterShading,UnitTestsTileRenderer',
    'pdfrastershadingmesh': 'UnitTestsRasterShadingMesh,UnitTestsRasterShading,UnitTestsTileRenderer',
    'pdfpattern': 'UnitTestsColorsAndShadings,UnitTestsShadingGradient,UnitTestsRasterShading,UnitTestsPageDrawing',
    'pdffunction': 'UnitTests,UnitTestsContentHelpers,UnitTestsColorsAndShadings,UnitTestsShadingGradient,UnitTestsRasterSoftMask:randomPages',
    'pdfshadinggradient': 'UnitTestsShadingGradient,UnitTestsRasterShading,UnitTestsColorsAndShadings',
    'pdfcolorspaces': 'UnitTestsColor,UnitTestsColorsAndShadings,UnitTestsDocumentColorSpaces,UnitTestsDefaultColorSpaces,UnitTestsRasterColor',
    'pdfcontentcolor': 'UnitTestsContentColor,UnitTestsRasterColor',
    'pdfgraphicskernel': 'UnitTestsGraphicsKernel,UnitTestsGraphicsKernelAccess',
    'pdfgraphicskernel_impl': 'UnitTestsGraphicsKernel',
    'pdfgraphicskernelmemory': 'UnitTestsGraphicsKernel',
}

# Headers mutated with a source beside its own one
HEADERS = {
    'pdfrasterscenerecorder': ('pdfrasterscene.h',),
    'pdfcolorspaces': ('pdfcolor.h',),
}

RULES = ('compare', 'logic', 'condition', 'operand', 'arithmetic', 'assign', 'function', 'member', 'constant', 'boolean', 'remove', 'swap')

COMPARISONS = {'<': ('<=', '>='), '<=': ('<', '>'), '>': ('>=', '<='), '>=': ('>', '<'), '==': ('!=',), '!=': ('==',)}
ARITHMETIC = {'+': '-', '-': '+', '*': '/', '/': '*', '%': '*', '|': '&', '&': '|', '^': '|', '<<': '>>', '>>': '<<'}
ASSIGNMENTS = {'+=': '-=', '-=': '+=', '*=': '/=', '/=': '*=', '|=': '&=', '&=': '|='}
FUNCTIONS = {'min': 'max', 'max': 'min', 'qMin': 'qMax', 'qMax': 'qMin', 'floor': 'ceil', 'ceil': 'floor', 'qFloor': 'qCeil', 'qCeil': 'qFloor',
             'lower_bound': 'upper_bound', 'upper_bound': 'lower_bound', 'any_of': 'all_of', 'all_of': 'any_of', 'none_of': 'any_of'}
MEMBERS = {'x': 'y', 'y': 'x', 'rx': 'ry', 'ry': 'rx', 'left': 'right', 'right': 'left', 'top': 'bottom', 'bottom': 'top', 'width': 'height', 'height': 'width',
           'first': 'second', 'second': 'first', 'front': 'back', 'back': 'front'}

# The order of the arguments of these functions does not matter, or nothing is computed by them
COMMUTATIVE = {'min', 'max', 'qMin', 'qMax', 'hypot', 'swap', 'minmax', 'pair', 'Q_ASSERT', 'Q_UNUSED', 'static_assert'}
SKIPPED_CALLS = {'Q_ASSERT', 'Q_ASSERT_X', 'Q_UNUSED', 'static_assert', 'assert', 'Q_DECLARE_METATYPE', 'qWarning', 'qDebug'}
CONTROL = {'if', 'for', 'while', 'switch', 'catch', 'return', 'sizeof', 'decltype', 'alignas', 'alignof', 'noexcept'}
NOT_EXPRESSION = {'const', 'constexpr', 'static', 'auto', 'using', 'typedef', 'struct', 'class', 'enum', 'template', 'union', 'if', 'for', 'while', 'switch', 'do', 'else', 'case',
                  'default', 'try', 'catch', 'public', 'private', 'protected', 'namespace', 'friend', 'explicit', 'virtual', 'extern', 'inline', 'goto', 'unsigned', 'signed',
                  'volatile', 'mutable', 'thread_local', 'delete', 'new', 'operator'}
OPERATORS = sorted(['<<=', '>>=', '<=>', '->*', '...', '::', '->', '++', '--', '<<', '>>', '<=', '>=', '==', '!=', '&&', '||', '+=', '-=', '*=', '/=', '%=', '&=', '|=', '^=', '##'], key=len, reverse=True)
UNARY_BEFORE = {'(', '[', '{', ',', ';', '=', '==', '!=', '<', '>', '<=', '>=', '+', '-', '*', '/', '%', '?', ':', '&&', '||', '!', 'return', '+=', '-=', '*=', '/=', '}'}

NO_WINDOW = getattr(subprocess, 'CREATE_NO_WINDOW', 0)

SLACK_SECONDS = 5.0
TIME_FACTOR = 5.0
STARVED_FACTOR = 4.0             # A process, which gets no processor because of others, has so many times more
MEMORY_LIMIT = 6 << 30

LARGEST_USERS = 40              # Sources, which include a mutated header
LARGEST_BUILD = 24              # Copies of functions in one program
BUSY_MESSAGE = 'more processor time than usual'
OTHER_PROGRAMS = 10.0           # So many times later comes a function of a program, which only uses the source
LONG_SECONDS = 10.0             # Such functions are always the last ones
PART_SECONDS = 0.3              # A function of the tests with a longer time is divided into parts of its rows
LARGEST_PARTS = 40
LARGEST_COMMAND = 30000         # Characters
RECORD_FACTOR = 60.0            # The recording is so many times slower at most, else all is taken as different in the function

# Which copies of the functions are used
SWITCH = '''
#include <atomic>
#include <cstdlib>
static bool s_isMutationOn[256];
static std::atomic<bool> s_isMutationRead;
static bool isMutationOn(int index)
{
    // Read by the first use, which can be in the initialization of another source
    if (!s_isMutationRead.load(std::memory_order_acquire))
    {
        const char* text = std::getenv("PDF4QT_MUTATIONS");
        while (text && *text)
        {
            char* end = nullptr;
            const long number = std::strtol(text, &end, 10);
            s_isMutationOn[number & 255] = true;
            text = *end ? end + 1 : end;
        }
        s_isMutationRead.store(true, std::memory_order_release);
    }
    return s_isMutationOn[index];
}
'''

# Included at the beginning of a source with the mutations. The numbers are those of one build. One mutation is on in a process.
RUN_TEXT = '''
#pragma warning(disable: 4996)
#include <atomic>
#include <cstdlib>
#include <type_traits>
inline std::atomic<int> s_mutation = -2;
inline int readMutation()
{
    // Read by the first use, which can be in the initialization of another source
    const char* text = std::getenv("PDF4QT_MUTATION");
    const int number = text ? std::atoi(text) : -1;
    s_mutation.store(number, std::memory_order_relaxed);
    return number;
}
inline bool isMutationIn(int first, int count)
{
    int number = s_mutation.load(std::memory_order_relaxed);
    if (number == -2)
    {
        number = readMutation();
    }
    return unsigned(number - first) < unsigned(count);
}
inline bool isMutationOn(int number) { return isMutationIn(number, 1); }
template<typename First, typename Second>
    requires std::is_same_v<std::remove_cvref_t<First>, std::remove_cvref_t<Second>>
inline bool isMutationOf(int number) { return isMutationIn(number, 1); }
[[noreturn]] inline void endMutation() { std::_Exit(113); }
'''

# The recording: is a mutation reached, and is its value another one? The other value is computed in advance, only where it has no side effect;
# when it cannot be computed (a null pointer, a division by zero), it is another one.
RECORD_TEXT = '''
#pragma warning(disable: 4996)
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <initializer_list>
#include <memory>
#include <type_traits>
#include <utility>
#include <excpt.h>
inline std::atomic<unsigned> s_mutationReached[@COUNT@];
inline std::atomic<unsigned> s_mutationDifferent[@COUNT@];
/// The object of an expression, or its value: with another object, which has the same value now, an assignment or a reference has another effect
template<typename Value>
auto getMutationObject(Value&& value)
{
    if constexpr (std::is_lvalue_reference_v<Value>)
    {
        return static_cast<const volatile void*>(std::addressof(value));
    }
    else
    {
        return std::decay_t<Value>(std::forward<Value>(value));
    }
}
struct MutationWriter
{
    ~MutationWriter()
    {
        if (const char* name = std::getenv("PDF4QT_MUTATION_RECORD"))
        {
            // More modules of a process can contain the source
            char path[2048];
            std::snprintf(path, sizeof(path), "%s.%p", name, static_cast<const void*>(this));
            if (std::FILE* file = std::fopen(path, "w"))
            {
                for (int i = 0; i < @COUNT@; ++i)
                {
                    if (s_mutationReached[i] > 0)
                    {
                        std::fprintf(file, "%d %u %u\\n", i, s_mutationReached[i].load(), s_mutationDifferent[i].load());
                    }
                }
                std::fclose(file);
            }
        }
    }
};
// Not inline: the compiler of MSVC does not always call the destructor of such a variable
static const MutationWriter s_mutationWriter;
inline void countMutation(std::atomic<unsigned>& count)
{
    const unsigned value = count.load(std::memory_order_relaxed);
    if (value < 16)
    {
        count.store(value + 1, std::memory_order_relaxed);
    }
}
inline void reachMutations(std::initializer_list<int> numbers)
{
    for (const int number : numbers)
    {
        countMutation(s_mutationReached[number]);
        countMutation(s_mutationDifferent[number]);
    }
}
template<typename Function>
bool tryMutation(const Function& function)
{
    __try
    {
        function();
        return true;
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        return false;
    }
}
template<typename Value, typename Function>
void compareMutation(int number, const Value& value, const Function& function)
{
    countMutation(s_mutationReached[number]);
    if (s_mutationDifferent[number].load(std::memory_order_relaxed) < 16)
    {
        bool isSame = false;
        using Other = std::decay_t<decltype(function())>;
        if constexpr (std::is_same_v<Value, Other> && std::is_trivially_copyable_v<Value>)
        {
            // By bits: a zero with a sign and what is not a number too
            const bool isComputed = tryMutation([&] { const Other other = function(); isSame = std::memcmp(&value, &other, sizeof(Value)) == 0; });
            isSame = isSame && isComputed;
        }
        if (!isSame)
        {
            countMutation(s_mutationDifferent[number]);
        }
    }
}
template<typename Value, typename... Functions>
void compareMutations(std::initializer_list<int> numbers, const Value& value, const Functions&... functions)
{
    const int* number = numbers.begin();
    const auto result = value();
    (compareMutation(*number++, result, functions), ...);
}
'''

# Exit code of a program, in which a copy came to its end without a return. The copy does not say anything about the mutation then.
UNDECIDED_CODE = 113

Token = collections.namedtuple('Token', 'kind text begin end')
Mutation = collections.namedtuple('Mutation', 'key file line rule begin end text')
Unit = collections.namedtuple('Unit', 'first scope name words fingerprint')     # A function, or a declaration out of functions


def fail(message):
    print('mutation_run.py: ' + message, file=sys.stderr)
    sys.exit(1)


def run_process(command, **options):
    """No process opens a window: its console is hidden, and its children have the same one"""
    return subprocess.run(command, creationflags=NO_WINDOW, **options)


def get_hash(texts):
    return hashlib.sha1('\n'.join(texts).encode()).hexdigest()[:12]


# ---- the mutations --------------------------------------------------------------------------------------------------


def tokenize(text):
    """Tokens of a source without comments and without the lines of the preprocessor"""
    pattern = re.compile(r'(?P<skip>\s+|//[^\n]*|/\*.*?\*/)|(?P<raw>R"\w*\(.*?\)\w*")|(?P<string>"(?:\\.|[^"\\\n])*")|(?P<char>\'(?:\\.|[^\'\\\n])+\')|'
                         r'(?P<number>\.?\d(?:[eEpP][+-]|\'?[\w.])*)|(?P<name>[A-Za-z_]\w*)|(?P<operator>' + '|'.join(re.escape(operator) for operator in OPERATORS) + r'|.)', re.DOTALL)
    directive = re.compile(r'[ \t]*#(?:\\\n|[^\n])*')
    tokens = []
    position = 0
    while position < len(text):
        if position == 0 or text[position - 1] == '\n':
            match = directive.match(text, position)
            if match:
                position = match.end()
                continue
        match = pattern.match(text, position)
        if match.lastgroup == 'skip':
            # A directive has to be seen at the beginning of its line
            newline = match.group().rfind('\n')
            position = match.end() if newline < 0 else match.start() + newline + 1
            if newline >= 0 and position < match.end() and not directive.match(text, position):
                position = match.end()
            continue
        tokens.append(Token(match.lastgroup, match.group(), match.start(), match.end()))
        position = match.end()
    return tokens


class Source:
    """Finds the places of a source, which can be changed"""

    def __init__(self, name, path, text=None):
        self.name = name
        self.path = path
        self.text = text
        if text is None:
            # Without the mark at the beginning, which must not be behind the declarations of a changed source
            with open(path, encoding='utf-8-sig', newline='') as file:
                self.text = file.read()
        self.newline = '\r\n' if '\r\n' in self.text else '\n'
        self.text = self.text.replace('\r\n', '\n')
        self.lines = self.text.split('\n')
        self.starts = [0]
        for line in self.lines:
            self.starts.append(self.starts[-1] + len(line) + 1)
        self.tokens = tokenize(self.text)
        self.token_begins = [token.begin for token in self.tokens]
        self.partner = {}
        self.find_partners()
        self.skipped = [False] * len(self.tokens)
        self.is_code = [False] * len(self.tokens)
        self.is_block = set()
        self.scopes = [-1] * len(self.tokens)       # The brace, in which the token is
        self.functions = []                         # (first token, brace) of the functions
        self.units = {}
        self.find_blocks()
        self.find_skipped()
        self.mutations = []
        self.seen = set()

    def find_partners(self):
        stack = []
        for index, token in enumerate(self.tokens):
            if token.kind != 'operator':
                continue
            if token.text in '([{':
                stack.append(index)
            elif token.text in ')]}' and stack:
                begin = stack.pop()
                self.partner[begin] = index
                self.partner[index] = begin

    def text_of(self, index):
        return self.tokens[index].text if 0 <= index < len(self.tokens) else ''

    def find_blocks(self):
        """Which braces contain statements, and which tokens are inside of a function"""
        stack = []
        braces = []
        statement = 0       # The first token of the statement
        for index, token in enumerate(self.tokens):
            in_code = bool(stack) and stack[-1] == 'code'
            self.scopes[index] = braces[-1] if braces else -1
            if token.text == '{' and token.kind == 'operator':
                before = self.text_of(index - 1)
                words = [other.text for other in self.tokens[statement:index]]
                if in_code or any(kind == 'code' for kind in stack):
                    is_block = before in (')', 'else', 'do', 'try', ';', '{', '}', ':', 'const', 'noexcept', 'mutable') or '->' in words[-6:] and before not in ('=', '(', ',', '[', '?')
                    kind = 'code' if is_block else 'list'
                    if is_block and any(word in ('struct', 'class', 'enum') for word in words[:2]):
                        kind = 'scope'
                    if any(word in ('struct', 'class', 'enum', 'union') for word in words[:2]):
                        kind = 'scope'
                elif any(word in ('namespace', 'class', 'struct', 'enum', 'union') for word in words) and '=' not in words and ')' not in words[-1:]:
                    kind = 'enum' if 'enum' in words else 'scope'
                else:
                    kind = 'code' if before in (')', 'const', 'noexcept', 'override', 'final', '}') and '=' not in words[-2:] else 'list'
                if kind == 'code' and 'code' not in stack:
                    self.functions.append((statement, index))
                stack.append(kind)
                braces.append(index)
                if kind == 'code':
                    self.is_block.add(index)
                if kind != 'list':
                    statement = index + 1
            elif token.text == '}' and token.kind == 'operator':
                kind = stack.pop() if stack else 'scope'
                if braces:
                    braces.pop()
                if kind != 'list':
                    statement = index + 1
            elif token.text == ';':
                statement = index + 1
            self.is_code[index] = 'code' in stack

    def find_skipped(self):
        """Asserts, template arguments, declarations of templates and labels"""
        for index, token in enumerate(self.tokens):
            if token.kind == 'name' and token.text in SKIPPED_CALLS and self.text_of(index + 1) == '(':
                self.skip(index, self.partner.get(index + 1, index))
            elif token.text in ('case', 'using', 'typedef', 'static_assert', 'friend'):
                end = index
                while end < len(self.tokens) and self.tokens[end].text not in (';', ':'):
                    end += 1
                self.skip(index, end)
            elif token.text == '<' and index > 0 and self.tokens[index - 1].end == token.begin and self.tokens[index - 1].kind == 'name' or token.text == '<' and self.text_of(index - 1) == 'template':
                depth = 0
                for end in range(index, min(index + 80, len(self.tokens))):
                    text = self.tokens[end].text
                    if text in (';', '{', '&&', '||'):
                        break
                    depth += {'<': 1, '>': -1, '>>': -2}.get(text, 0)
                    if depth <= 0:
                        self.skip(index, end)
                        break

    def skip(self, begin, end):
        for index in range(begin, end + 1):
            self.skipped[index] = True

    def is_binary(self, index):
        """The binary operators have a space on both sides in this code"""
        token = self.tokens[index]
        return index > 0 and self.text[token.begin - 1].isspace() and token.end < len(self.text) and self.text[token.end].isspace() and self.tokens[index - 1].text not in UNARY_BEFORE

    def add(self, rule, first, last, text):
        """Replaces the tokens from first to last; the number of the lines stays"""
        begin = self.tokens[first].begin
        end = self.tokens[last].end
        original = self.text[begin:end]
        if text == original or any(self.skipped[index] for index in range(first, last + 1) if rule != 'condition'):
            return
        text += '\n' * max(0, original.count('\n') - text.count('\n'))
        if (begin, end, text) in self.seen:
            return
        self.seen.add((begin, end, text))
        line = bisect.bisect_right(self.starts, begin) - 1
        content = self.lines[line].strip()
        # The place in the function (all of the same name), so that a change of another function does not matter
        unit = self.get_unit(begin)
        occurrence = sum(1 for other, start in zip(self.lines[:line], self.starts) if other.strip() == content and self.get_unit(start + len(other) - len(other.lstrip())).name == unit.name)
        column = begin - self.starts[line] - (len(self.lines[line]) - len(self.lines[line].lstrip()))
        key = hashlib.sha1('|'.join([self.name, unit.name, content, str(occurrence), str(column), ' '.join(original.split()), ' '.join(text.split())]).encode()).hexdigest()[:12]
        self.mutations.append(Mutation(key, self.name, line + 1, rule, begin, end, text))

    def get_mutations(self):
        for index, token in enumerate(self.tokens):
            text = token.text
            following = self.text_of(index + 1)
            before = self.text_of(index - 1)
            if token.kind == 'operator':
                if text in COMPARISONS and self.is_binary(index):
                    for other in COMPARISONS[text]:
                        self.add('compare', index, index, other)
                elif text in ('&&', '||') and self.is_binary(index):
                    self.add('logic', index, index, '||' if text == '&&' else '&&')
                    self.add_operands(index)
                elif text in ARITHMETIC and self.is_binary(index):
                    self.add('arithmetic', index, index, ARITHMETIC[text])
                elif text in ASSIGNMENTS:
                    self.add('assign', index, index, ASSIGNMENTS[text])
                elif text == '-' and before in UNARY_BEFORE and not self.text[token.end].isspace():
                    self.add('arithmetic', index, index, '')
                elif text == '!' and following != '=':
                    self.add('condition', index, index, '')
                elif text == '?':
                    begin = self.get_operand_begin(index, ('=', 'return', ',', ';', '?', ':', '+=', '-=', '*=', '&&=', '<<'))
                    self.add('condition', begin, index - 1, 'true')
                    self.add('condition', begin, index - 1, 'false')
            elif token.kind == 'name':
                if text in FUNCTIONS and following == '(':
                    self.add('function', index, index, FUNCTIONS[text])
                elif text in MEMBERS and before in ('.', '->'):
                    self.add('member', index, index, MEMBERS[text])
                elif text in ('true', 'false'):
                    self.add('boolean', index, index, 'false' if text == 'true' else 'true')
                elif text in ('if', 'while') and following == '(':
                    self.add_condition(index, text)
                elif text == 'for' and following == '(':
                    self.add_loop(index)
                elif text == 'return' and self.is_code[index]:
                    self.add_return(index)
                if following == '(' and self.is_code[index] and text not in CONTROL and text not in COMMUTATIVE:
                    self.add_swaps(index + 1)
            elif token.kind == 'number' and not self.skipped[index]:
                self.add_constants(index)
        self.add_removals()
        return self.mutations

    def get_operand_begin(self, index, stops):
        begin = index
        while begin > 0:
            text = self.text_of(begin - 1)
            if text in (')', ']', '}') and begin - 1 in self.partner:
                begin = self.partner[begin - 1]
                continue
            if text in ('(', '[', '{') or text in stops:
                break
            begin -= 1
        return begin

    def get_operand_end(self, index, stops):
        end = index
        while end + 1 < len(self.tokens):
            text = self.text_of(end + 1)
            if text in ('(', '[', '{') and end + 1 in self.partner:
                end = self.partner[end + 1]
                continue
            if text in (')', ']', '}') or text in stops:
                break
            end += 1
        return end

    def add_operands(self, index):
        """An operand of a logical operator without any effect"""
        value = 'true' if self.tokens[index].text == '&&' else 'false'
        stops = ('&&', '||', '=', 'return', ',', ';', '?', ':')
        begin = self.get_operand_begin(index, stops)
        if begin < index:
            self.add('operand', begin, index - 1, value)
        end = self.get_operand_end(index, stops)
        if end > index:
            self.add('operand', index + 1, end, value)

    def add_condition(self, index, keyword):
        begin = index + 2
        end = self.partner.get(index + 1, begin) - 1
        for other in range(begin, end + 1):
            if self.tokens[other].text == ';' and self.partner.get(index + 1):
                begin = other + 1
        if end < begin:
            return
        text = self.text[self.tokens[begin].begin:self.tokens[end].end]
        if keyword == 'if':
            self.add('condition', begin, end, '!(' + text + ')')
            self.add('condition', begin, end, 'true')
        self.add('condition', begin, end, 'false')

    def add_loop(self, index):
        end = self.partner.get(index + 1)
        semicolons = []
        other = index + 2
        while end and other < end:
            if self.text_of(other) in ('(', '[', '{'):
                other = self.partner.get(other, other)
            elif self.text_of(other) == ';':
                semicolons.append(other)
            other += 1
        if len(semicolons) == 2 and semicolons[1] > semicolons[0] + 1:
            self.add('condition', semicolons[0] + 1, semicolons[1] - 1, 'false')

    def add_return(self, index):
        end = index + 1
        logical = False
        while end < len(self.tokens) and self.text_of(end) != ';':
            if self.text_of(end) in ('(', '[', '{') and end in self.partner:
                end = self.partner[end]
            elif self.text_of(end) in COMPARISONS and self.is_binary(end) or self.text_of(end) in ('&&', '||', '!'):
                logical = True
            elif self.text_of(end) == '?':
                return
            end += 1
        if logical:
            self.add('condition', index + 1, end - 1, 'true')
            self.add('condition', index + 1, end - 1, 'false')

    def add_constants(self, index):
        text = self.tokens[index].text
        match = re.fullmatch(r"(0[xX][\da-fA-F']+|\d[\d']*)([uUlLzZ]*)", text)
        if match:
            value = int(match.group(1).replace("'", ''), 0 if match.group(1)[:2] in ('0x', '0X') else 10)
            for other in (value + 1, value - 1):
                if other >= 0:
                    self.add('constant', index, index, str(other) + match.group(2))
            return
        match = re.fullmatch(r"([\d'.]+(?:[eE][+-]?\d+)?)([fFlL]?)", text)
        if not match:
            return
        value = float(match.group(1).replace("'", ''))
        if value == 0.0:
            self.add('constant', index, index, '1.0' + match.group(2))
            return
        # A tolerance or a limit needs a larger step
        steps = (2.0, 0.5) if not 1e-3 <= value <= 1e4 else (1.1, 0.9)
        for step in steps:
            other = repr(value * step)
            self.add('constant', index, index, other + match.group(2))

    def add_swaps(self, begin):
        """Exchanges two arguments one after another, which are simple expressions"""
        end = self.partner.get(begin)
        if not end or end == begin + 1:
            return
        arguments = []
        first = begin + 1
        other = begin + 1
        while other <= end:
            if other == end or self.text_of(other) == ',':
                arguments.append((first, other - 1))
                first = other + 1
            elif self.text_of(other) in ('(', '[', '{'):
                other = self.partner.get(other, other)
            other += 1
        if len(arguments) > 8:
            return
        for left, right in zip(arguments, arguments[1:]):
            if all(self.is_simple(argument) for argument in (left, right)):
                left_text = self.text[self.tokens[left[0]].begin:self.tokens[left[1]].end]
                right_text = self.text[self.tokens[right[0]].begin:self.tokens[right[1]].end]
                if left_text != right_text:
                    self.add('swap', left[0], right[1], right_text + ', ' + left_text)

    def is_simple(self, argument):
        first, last = argument
        if last < first or last - first > 8:
            return False
        tokens = self.tokens[first:last + 1]
        if any(token.kind == 'string' or token.text in ('&', '*', '{', '<', 'const', '=') for token in tokens):
            return False
        return not any(left.kind == 'name' and right.kind == 'name' for left, right in zip(tokens, tokens[1:]))

    def add_removals(self):
        """Removes the statements, which are not declarations"""
        depths = []
        depth = 0
        brackets = []           # The semicolons of a loop are inside of its brackets
        in_brackets = []
        for index, token in enumerate(self.tokens):
            if index in self.is_block:
                depth += 1
            depths.append(depth)
            if token.kind == 'operator' and token.text in ('(', '[', '{'):
                brackets.append(index)
            elif token.kind == 'operator' and token.text in (')', ']', '}') and brackets:
                brackets.pop()
            in_brackets.append(bool(brackets) and brackets[-1] not in self.is_block)
            if token.text == '}' and self.partner.get(index) in self.is_block:
                depth -= 1
        index = 0
        is_start = False
        while index < len(self.tokens):
            text = self.text_of(index)
            if is_start and self.is_code[index] and text not in (';', '{', '}'):
                end = index
                while end < len(self.tokens) and self.text_of(end) != ';':
                    if self.text_of(end) in ('(', '[', '{') and end in self.partner:
                        end = self.partner[end]
                    elif self.text_of(end) in (')', ']', '}', ':') and self.text_of(end) != ':':
                        break
                    end += 1
                if end < len(self.tokens) and self.text_of(end) == ';' and self.is_removable(index, end, depths[index]):
                    self.add('remove', index, end - 1, '')
            is_start = (text == ';' and not in_brackets[index] or index in self.is_block or text == '}' or text == 'else' or text == ':' and self.is_label(index) or
                        text == ')' and self.partner.get(index, 0) > 0 and self.text_of(self.partner[index] - 1) in ('if', 'for', 'while'))
            index += 1

    def is_label(self, index):
        other = index - 1
        while other > 0 and self.text_of(other) not in (';', '{', '}', '?'):
            if self.text_of(other) in ('case', 'default'):
                return True
            other -= 1
        return False

    def is_removable(self, begin, end, depth):
        text = self.text_of(begin)
        if text in ('continue', 'break', 'throw'):
            return True
        if text == 'return':
            return depth > 1
        if text in NOT_EXPRESSION or self.skipped[begin]:
            return False
        # A declaration is a type and a name
        other = begin
        while other < end:
            if self.text_of(other) == '<' and self.skipped[other]:
                while other < end and self.skipped[other]:
                    other += 1
                continue
            if self.tokens[other].kind == 'name' and other > begin and (self.tokens[other - 1].kind == 'name' or self.text_of(other - 1) in ('&', '*', '>', '&&') and not self.is_binary(other - 1)):
                return False
            if self.tokens[other].kind != 'name' and self.text_of(other) not in ('::', '&', '*', '>', '&&'):
                break
            other += 1
        return True

    def get_unit(self, begin):
        """The function or the declaration at the place of the text"""
        index = bisect.bisect_right(self.token_begins, begin) - 1
        for first, brace in self.functions:
            last = self.partner.get(brace, brace)
            if first <= index <= last:
                # The name is before the arguments
                bracket = next((other for other in range(first, brace) if self.text_of(other) == '(' and not self.skipped[other - 1]), brace)
                scope = -1
                name = self.text_of(bracket - 1)
                break
        else:
            first = index
            while first > 0 and self.text_of(first - 1) not in (';', '{', '}'):
                first -= 1
            last = index
            while last + 1 < len(self.tokens) and self.text_of(last) != ';':
                last += 1
            end = next((other for other in range(first, last) if self.text_of(other) in ('=', '{', '(')), last)
            scope = self.scopes[index]
            name = self.text_of(end - 1)
        if first not in self.units:
            fingerprint = get_hash(token.text for token in self.tokens[first:last + 1])
            self.units[first] = Unit(first, scope, name, frozenset(self.text_of(other) for other in range(first, last + 1) if self.tokens[other].kind == 'name' and self.text_of(other + 1) != '::'), fingerprint)
        return self.units[first]

    def get_function_name(self, begin):
        """The name with its class and place, or nothing for a declaration out of the functions"""
        index = bisect.bisect_right(self.token_begins, begin) - 1
        first = next((first for first, brace in self.functions if first <= index <= self.partner.get(brace, brace)), None)
        return '{}:{}'.format(self.get_unit(begin).name, first) if first is not None else ''

    def get_switched(self, mutation):
        """(first token, brace, is a function): the function with the mutation, or the value of a variable or of a member; None = a compile time
        constant can depend on it, or it is another declaration"""
        index = bisect.bisect_right(self.token_begins, mutation.begin) - 1
        for first, brace in self.functions:
            last = self.partner.get(brace, brace)
            if first <= index <= last:
                words = [self.text_of(other) for other in range(first, brace)]
                if index < brace or 'constexpr' in words or 'consteval' in words or self.get_arguments(first, brace) is None:
                    return None
                # Without a return, the end of the function could be reached: the copy would go on with the original function
                is_return = mutation.rule == 'remove' and self.text_of(index) == 'return' and self.text_of(index + 1) != ';'
                return None if is_return and not self.has_last_return(last) else (first, brace, True)
        first = index
        while first > 0 and self.text_of(first - 1) not in (';', '{', '}', ':'):
            first -= 1
        equals = next((other for other in range(first, index) if self.text_of(other) == '='), None)
        if equals is None or self.text_of(equals + 1) == '{' or any(self.text_of(other) in ('constexpr', 'using', 'enum', 'template', '(') for other in range(first, equals)):
            return None
        end = equals
        while end + 1 < len(self.tokens) and self.text_of(end + 1) != ';':
            end = self.partner.get(end + 1, end + 1) if self.text_of(end + 1) in ('(', '[', '{') else end + 1
            if self.text_of(end) in (',', '}'):
                return None         # An enumeration, or more variables
        return equals + 1, end, False

    def has_last_return(self, last):
        """Is the last statement of the function with the closing brace a return?"""
        begin = last - 1
        if self.text_of(begin) != ';':
            return False
        while self.text_of(begin - 1) not in (';', '{', '}') or self.text_of(begin - 1) == '}' and self.partner[begin - 1] not in self.is_block:
            begin = self.partner[begin - 1] if self.text_of(begin - 1) in (')', ']', '}') else begin - 1
        return self.text_of(begin) == 'return'

    def get_arguments(self, first, brace):
        """The bracket of the arguments of a function"""
        return next((other for other in range(first, brace) if self.text_of(other) == '(' and not self.skipped[other - 1]), None)

    def is_without_value(self, first, bracket):
        """Is the function a constructor, a destructor or void? The bracket of its arguments is given."""
        words = []
        index = first
        while index < bracket - 1:
            if self.text_of(index) == 'template' and self.text_of(index + 1) == '<':
                depth = 0
                while index < bracket - 1:
                    index += 1
                    depth += {'<': 1, '>': -1, '>>': -2}.get(self.text_of(index), 0)
                    if depth <= 0:
                        break
            elif self.text_of(index) not in ('static', 'inline', 'explicit', 'virtual', 'friend', 'public', 'private', 'protected', ':', '~'):
                words.append(self.text_of(index))
            index += 1
        while len(words) > 1 and words[-1] == '::':
            words = words[:-2]          # The class of the function
        return not words or words[-1] == 'void'

    def apply_switched(self, mutations):
        """The source, in which each mutation can be switched on: a changed copy of the function, or the other value. Returns the text and the lines
        [(first, last)] of the copies."""
        copies = collections.defaultdict(list)
        for number, mutation in enumerate(mutations):
            copies[self.get_switched(mutation)].append((number, mutation))
        position = self.tokens[0].begin
        text = self.text[:position] + SWITCH
        places = [None] * len(mutations)
        for first, brace, is_function in sorted(copies):
            items = copies[(first, brace, is_function)]
            begin = self.tokens[brace if is_function else first].begin
            end = self.tokens[self.partner[brace] if is_function else brace].end
            if not is_function:
                text += self.text[position:begin]
                for number, mutation in items:
                    line = text.count('\n') + 1
                    text += '\nisMutationOn({}) ? ({}) :\n'.format(number, self.text[begin:mutation.begin] + mutation.text + self.text[mutation.end:end])
                    places[number] = (line, text.count('\n') + 1)
                text += '(' + self.text[begin:end] + ')'
                position = end
                continue
            text += self.text[position:begin + 1]
            position = begin + 1
            # A function without a value has to end after the copy, the others end in it
            ending = 'return;' if self.is_without_value(first, self.get_arguments(first, brace)) else 'std::_Exit({});'.format(UNDECIDED_CODE)
            for number, mutation in items:
                line = text.count('\n') + 1
                body = self.text[begin:mutation.begin] + mutation.text + self.text[mutation.end:end]
                text += '\nif (isMutationOn({}))\n{{\n{}\n{}\n}}\n'.format(number, body, ending)
                places[number] = (line, text.count('\n') + 1)
        return (text + self.text[position:]).replace('\n', self.newline), places

    def apply(self, mutations):
        text = self.text
        for mutation in sorted(mutations, key=lambda mutation: mutation.begin, reverse=True):
            text = text[:mutation.begin] + mutation.text + text[mutation.end:]
        return text.replace('\n', self.newline)

    def describe(self, mutation):
        original = ' '.join(self.text[mutation.begin:mutation.end].split())
        text = ' '.join(mutation.text.split()) or '(nothing)'
        return '{} -> {}'.format(original if len(original) <= 90 else original[:87] + '...', text if len(text) <= 90 else text[:87] + '...')


Host = collections.namedtuple('Host', 'first last kind')            # Tokens of an expression: condition, expression, value (out of a function)
Node = collections.namedtuple('Node', 'begin end kind numbers')     # A part of the text with its mutations

PURE_FUNCTIONS = {'size', 'length', 'empty', 'width', 'height', 'left', 'right', 'top', 'bottom', 'x', 'y', 'begin', 'end', 'cbegin', 'cend', 'rbegin', 'rend', 'crbegin', 'crend', 'front', 'back',
                  'data', 'constData', 'at', 'contains', 'intersects', 'intersected', 'united', 'value', 'value_or', 'has_value', 'm11', 'm12', 'm21', 'm22', 'dx', 'dy', 'p1', 'p2', 'topLeft', 'topRight',
                  'bottomLeft', 'bottomRight', 'center', 'min', 'max', 'abs', 'fabs', 'floor', 'ceil', 'round', 'lround', 'trunc', 'sqrt', 'pow', 'hypot', 'exp', 'log', 'log2', 'clamp', 'lerp', 'cos', 'sin',
                  'tan', 'acos', 'asin', 'atan', 'atan2', 'fmod', 'isfinite', 'isnan', 'isinf', 'signbit', 'copysign', 'nextafter', 'bit_cast', 'qMin', 'qMax', 'qAbs', 'qBound', 'qFloor', 'qCeil', 'qRound',
                  'qFuzzyCompare', 'qFuzzyIsNull', 'infinity', 'epsilon', 'quiet_NaN', 'lowest', 'static_cast', 'reinterpret_cast', 'const_cast', 'sizeof', 'int', 'unsigned', 'double', 'float', 'bool', 'char',
                  'size_t', 'qint64', 'quint64', 'qint32', 'quint32', 'qint16', 'quint16', 'qint8', 'quint8', 'uint8_t', 'uint16_t', 'uint32_t', 'uint64_t', 'int64_t', 'qsizetype', 'ptrdiff_t', 'uintptr_t',
                  'quintptr', 'PDFReal', 'PDFInteger', 'PDFColorComponent', 'QPointF', 'QPoint', 'QRect', 'QRectF', 'QSize', 'QSizeF'}
PURE_NAME = re.compile(r'(?:is|has)[A-Z](?!\w*(?:ancel|top))\w*')

# The operators by their precedence, the weakest first
PRECEDENCE = (('||',), ('&&',), ('|',), ('^',), ('&',), ('==', '!='), ('<', '>', '<=', '>=', '<=>'), ('<<', '>>'), ('+', '-'), ('*', '/', '%'))
ALL_ASSIGNMENTS = ('=', *ASSIGNMENTS, '%=', '^=', '<<=', '>>=')


class Instrumenter:
    """Writes the mutations of a source as conditions into one text. An expression with mutations (the condition of an if, the value of a
    variable, an argument of a declaration, a whole statement) is there once as it is and once more with each of its mutations:
    isMutationOn(17) ? (a <= b) : (a < b). A removed statement has its own condition. The mutations out of such expressions
    have no place here."""

    def __init__(self, source):
        self.source = source
        self.hosts = []
        for first, brace in source.functions:
            if brace not in source.partner:
                continue
            words = [source.text_of(other) for other in range(first, brace)]
            if 'constexpr' in words or 'consteval' in words:
                continue
            self.scan_initializers(first, brace)
            self.scan_block(brace)
        # The innermost expression of each token
        self.host_of = [None] * len(source.tokens)
        for host in sorted(self.hosts, key=lambda host: host.first - host.last):
            for index in range(host.first, host.last + 1):
                self.host_of[index] = host

    # ---- the expressions ----

    def text_of(self, index):
        return self.source.text_of(index)

    def jump(self, index):
        """The end of the bracket at the index, or the index"""
        return self.source.partner.get(index, index) if self.text_of(index) in ('(', '[', '{') else index

    def add_host(self, first, last, kind='expression'):
        if first > last:
            return
        self.hosts.append(Host(first, last, kind))
        self.scan_inner_blocks(first, last)

    def scan_inner_blocks(self, first, last):
        index = first
        while index <= last:
            if index in self.source.is_block and index in self.source.partner:
                self.scan_block(index)
                index = self.source.partner[index]
            index += 1

    def split(self, first, last, separator):
        """Parts of the tokens between the separators, which are in no bracket"""
        parts = []
        begin = index = first
        while index <= last:
            if self.text_of(index) == separator and not self.source.skipped[index]:
                parts.append((begin, index - 1))
                begin = index + 1
            index = self.jump(index) + 1
        parts.append((begin, last))
        return parts

    def scan_elements(self, first, last):
        for begin, end in self.split(first, last, ','):
            if self.text_of(begin) == '{' and self.source.partner.get(begin) == end:
                self.scan_elements(begin + 1, end - 1)
            elif self.text_of(begin) == '.' and self.text_of(begin + 2) == '=':
                self.add_host(begin + 3, end)
            else:
                self.add_host(begin, end)

    def scan_initializers(self, first, brace):
        """The members of a constructor"""
        arguments = self.source.get_arguments(first, brace)
        index = self.jump(arguments) + 1 if arguments is not None else brace
        while index < brace and self.text_of(index) != ':':
            index = self.jump(index) + 1
        while index < brace:
            if self.text_of(index) in ('(', '{') and self.source.partner.get(index, brace) < brace:
                self.scan_elements(index + 1, self.source.partner[index] - 1)
                index = self.source.partner[index]
            index += 1

    def scan_block(self, brace):
        index = brace + 1
        end = self.source.partner[brace]
        while index < end:
            index = max(self.scan_statement(index, end), index + 1)

    def find_end(self, index, end):
        while index < end and self.text_of(index) != ';':
            index = self.jump(index) + 1
        return index

    def scan_statement(self, index, end):
        """Returns the first token after the statement"""
        text = self.text_of(index)
        if text == '{':
            self.scan_block(index)
            return self.source.partner[index] + 1
        if text in ('if', 'while', 'switch', 'for', 'catch'):
            bracket = index + 1
            is_constant = self.text_of(bracket) == 'constexpr'
            bracket += 1 if is_constant else 0
            if self.text_of(bracket) != '(' or bracket not in self.source.partner:
                return index + 1
            last = self.source.partner[bracket] - 1
            if not is_constant and text != 'catch':
                self.scan_control(text, bracket + 1, last)
            return last + 2
        if text in ('else', 'do', 'try'):
            return index + 1
        if text in ('case', 'default'):
            while index < end and self.text_of(index) != ':':
                index = self.jump(index) + 1
            return index + 1
        finish = self.find_end(index, end)
        if text in ('struct', 'class', 'enum', 'union'):
            self.scan_inner_blocks(index, finish)
        elif text in ('return', 'throw', 'co_return', 'delete'):
            if self.text_of(index + 1) == '{':
                self.scan_elements(index + 2, self.source.partner[index + 1] - 1)
            else:
                self.add_host(index + 1, finish - 1)
        elif text not in ('using', 'typedef', 'static_assert', 'friend', 'template', 'goto', 'break', 'continue', ';'):
            self.scan_simple(index, finish - 1)
        return finish + 1

    def scan_control(self, keyword, first, last):
        parts = self.split(first, last, ';')
        if keyword == 'for':
            if len(parts) == 1:
                index = first
                while index <= last and self.text_of(index) != ':':
                    index = self.jump(index) + 1
                self.scan_elements(index + 1, last)         # It can be a list in braces
            elif len(parts) == 3:
                self.scan_simple(*parts[0])
                self.add_host(*parts[1], 'condition')
                self.add_host(*parts[2])
            return
        for part in parts[:-1]:
            self.scan_simple(*part)
        if self.is_declaration(*parts[-1]):
            self.scan_simple(*parts[-1])
        else:
            self.add_host(*parts[-1], 'expression' if keyword == 'switch' else 'condition')

    def is_declaration(self, first, last):
        if self.text_of(first) in ('const', 'auto', 'static', 'unsigned', 'signed', 'volatile', 'thread_local', 'constexpr', 'mutable'):
            return True
        return first <= last and not self.source.is_removable(first, last + 1, 2)

    def scan_simple(self, first, last):
        """An expression or a declaration"""
        if self.text_of(first) in ('Q_EMIT', 'emit'):
            first += 1
        if first > last:
            return
        if not self.is_declaration(first, last):
            self.add_host(first, last)
            return
        index = first
        while index <= last:
            text = self.text_of(index)
            if self.source.skipped[index] or text not in ('=', '(', '{', '[', 'constexpr'):
                index += 1
                continue
            if text == 'constexpr':
                return
            if text == '=':
                # More variables can be declared
                end = index + 1
                while end <= last and (self.text_of(end) != ',' or self.source.skipped[end]):
                    end = self.jump(end) + 1
                if self.text_of(index + 1) == '{' and self.source.partner.get(index + 1) == end - 1:
                    self.scan_elements(index + 2, end - 2)
                else:
                    self.add_host(index + 1, end - 1)
                index = end
                continue
            if text in ('(', '{') and self.text_of(index - 1) not in ('decltype', 'alignas'):
                self.scan_elements(index + 1, self.source.partner[index] - 1)
            index = self.jump(index) + 1

    # ---- the places of the mutations ----

    def get_tokens(self, mutation):
        begins = self.source.token_begins
        return bisect.bisect_right(begins, mutation.begin) - 1, bisect.bisect_left(begins, mutation.end) - 1

    def get_place(self, mutation):
        """(first token, last token, kind), None = the mutation cannot be a condition"""
        first, last = self.get_tokens(mutation)
        if mutation.rule == 'remove':
            return (first, last + 1, 'statement') if any(brace < first < self.source.partner.get(brace, brace) for _, brace in self.get_function(first)) else None
        host = self.host_of[first]
        if host:
            return tuple(host) if last <= host.last else None
        place = self.source.get_switched(mutation)
        return (place[0], place[1], 'value') if place and not place[2] else None

    def get_function(self, index):
        """[(first token, brace)] of the function around the token, which is not constexpr"""
        for first, brace in self.source.functions:
            if first <= index <= self.source.partner.get(brace, brace):
                words = [self.text_of(other) for other in range(first, brace)]
                return [] if 'constexpr' in words or 'consteval' in words else [(first, brace)]
        return []

    def is_pure(self, first, last):
        """Can the expression be computed once more without a side effect?"""
        for index in range(first, last + 1):
            token = self.source.tokens[index]
            text = token.text
            if token.kind == 'operator':
                if text in ('++', '--', ';') or text in ALL_ASSIGNMENTS:
                    return False
                if text == '[' and self.source.tokens[index - 1].kind != 'name' and self.text_of(index - 1) not in (')', ']'):
                    return False            # A lambda
                if text == '(':
                    before = index - 1
                    while self.source.skipped[before] and before > 0:
                        before -= 1         # Arguments of a template
                    name = self.text_of(before)
                    if self.source.tokens[before].kind == 'name' and name not in PURE_FUNCTIONS and not PURE_NAME.fullmatch(name):
                        return False
                    if self.source.tokens[before].kind != 'name' and name in (')', ']'):
                        return False        # A call of a result
            elif text in ('new', 'delete', 'throw', 'co_await', 'return'):
                return False
        return True

    def is_read(self, first, last):
        """Is only the value of the expression used? Else it can be assigned, or a reference can be made of it."""
        before, after = self.text_of(first - 1), self.text_of(last + 1)
        if after in ALL_ASSIGNMENTS or after in ('?', ':') or before in ('?', ':'):
            return after == '?'
        if before in ALL_ASSIGNMENTS:
            # Type& name = ..., auto& [a, b] = ...
            index = first - 2
            index = self.source.partner.get(index, index) if self.text_of(index) == ']' else index
            return self.text_of(index - 1) not in ('&', '&&')
        return before == '[' or self.source.is_binary(first - 1) or self.source.is_binary(last + 1)

    def get_parts(self, first, last, host):
        """Expressions around the tokens, from the whole one to the smallest one"""
        parts = [(host[0], host[1])]
        begin, end = host[0], host[1]
        while True:
            # The arguments of a function
            for part in self.split(begin, end, ','):
                if part[0] <= first and last <= part[1]:
                    begin, end = part
                    parts.append(part)
                    break
            else:
                return parts
            marks = list(self.get_operators(begin, end, ALL_ASSIGNMENTS + ('?',)))
            for operators in ((ALL_ASSIGNMENTS,) if marks and self.text_of(marks[0]) != '?' else ()) + (('?', ':'), ALL_ASSIGNMENTS) + PRECEDENCE:
                operand = self.get_operand(begin, end, first, last, operators)
                if not operand:
                    return parts
                begin, end = operand
                parts.append((begin, end))
            # Into the bracket around the tokens
            index = begin
            while index <= end:
                partner = self.jump(index)
                if index < first and last < partner:
                    begin, end = index + 1, partner - 1
                    break
                index = partner + 1
            else:
                return parts
            if self.text_of(begin - 1) == '{' and begin - 1 in self.source.is_block:
                return parts

    def get_operators(self, begin, end, operators):
        """The places of the operators, which are not in a bracket"""
        index = begin
        while index <= end:
            text = self.text_of(index)
            if text in operators and not self.source.skipped[index] and (text in ('?', ':') or text in ALL_ASSIGNMENTS or self.source.is_binary(index)):
                yield index
            index = self.jump(index) + 1

    def get_operand(self, begin, end, first, last, operators):
        """The operand of the operators, in which the tokens are. None, if the tokens contain one of them: they have no smaller expression around."""
        for index in self.get_operators(begin, end, operators):
            if index < first:
                begin = index + 1
            elif index > last:
                return begin, index - 1
            else:
                return None
        return begin, end

    # ---- the text ----

    def arrange(self, mutations):
        """The mutations that can be conditions, those of one expression one after another"""
        placed = [(self.get_place(mutation), mutation) for mutation in mutations]
        placed = [(place, mutation) for place, mutation in placed if place]
        return [mutation for place, mutation in sorted(placed, key=lambda item: (item[0][0], -item[0][1], item[0][2], item[1].begin, item[1].end, item[1].text))]

    def get_text(self, begin, end, mutation=None):
        """The text of the source, also with one mutation"""
        text = self.source.text
        return text[begin:end] if mutation is None else text[begin:mutation.begin] + mutation.text + text[mutation.end:end]

    def get_offsets(self, first, last):
        return self.source.tokens[first].begin, self.source.tokens[last].end

    def render(self, begin, end, nodes, render_node):
        """[(text, numbers of its mutations)] with the nodes in place of their text"""
        parts = []
        position = begin
        index = 0
        while index < len(nodes):
            node = nodes[index]
            inner = index + 1
            while inner < len(nodes) and nodes[inner].begin < node.end:
                inner += 1
            parts.append((self.get_text(position, node.begin), (), position))
            parts += render_node(node, self.render(node.begin, node.end, nodes[index + 1:inner], render_node))
            position = node.end
            index = inner
        parts.append((self.get_text(position, end), (), position))
        return parts

    def finish(self, nodes, render_node, prelude):
        """Returns the text, for each line the numbers of the mutations written there, and [(line, place in the source)] of the parts of the source"""
        nodes = sorted(nodes, key=lambda node: (node.begin, node.begin != node.end, -node.end))
        begin = self.source.tokens[0].begin
        parts = [(self.get_text(0, begin), (), 0), (prelude, ())] + self.render(begin, len(self.source.text), nodes, render_node)
        lines = {}
        origins = []
        line = 1
        for text, numbers, *place in parts:
            origins.append((line, place[0] if place else None))
            following = line + text.count('\n')
            if numbers:
                for other in range(line, following + 1):
                    lines.setdefault(other, set()).update(numbers)
            line = following
        return ''.join(part[0] for part in parts).replace('\n', self.source.newline), lines, origins

    def get_run_text(self, mutations, left_out):
        """The mutations by their numbers without those left out"""
        self.mutations = mutations
        groups = collections.defaultdict(list)
        ends = set()
        for number, mutation in enumerate(mutations):
            if number in left_out:
                continue
            place = self.get_place(mutation)
            groups[place].append(number)
            if mutation.rule == 'remove' and self.text_of(place[0]) == 'return' and self.text_of(place[0] + 1) != ';':
                for first, brace in self.get_function(place[0]):
                    last = self.source.partner[brace]
                    if not self.source.is_without_value(first, self.source.get_arguments(first, brace)) and not self.source.has_last_return(last):
                        ends.add(self.source.tokens[last].begin)
        nodes = [Node(*self.get_offsets(first, last), kind, tuple(numbers)) for (first, last, kind), numbers in groups.items()]
        nodes += [Node(position, position, 'end', ()) for position in ends]
        return self.finish(nodes, self.render_run_node, RUN_TEXT)

    def render_run_node(self, node, inner):
        numbers = node.numbers
        if node.kind == 'end':
            return [('endMutation();\n', ())]
        if node.kind == 'statement':
            return [('{{ if (!isMutationOn({})) {{\n'.format(numbers[0]), numbers)] + inner + [('\n} }', ())]
        opening = 'static_cast<bool>(' if node.kind == 'condition' else '('
        parts = [('(!isMutationIn({}, {}) ? {}'.format(numbers[0], numbers[-1] - numbers[0] + 1, opening), numbers)] + inner + [(')', ())]
        original = self.get_text(node.begin, node.end)
        for chunk in range(0, len(numbers), 50):
            part = numbers[chunk:chunk + 50]
            if chunk + 50 < len(numbers):
                parts.append((' :\nisMutationIn({}, {}) ? ('.format(part[0], part[-1] - part[0] + 1), part))
            else:
                parts.append((' :\n(', part))
            for number in part:
                mutation = self.mutations[number]
                text = opening + self.get_text(node.begin, node.end, mutation) + ')'
                function = 'isMutationOn'
                if mutation.rule in ('member', 'function', 'swap') and node.kind != 'condition':
                    # Else both would get a common type
                    function = 'isMutationOf<decltype(({})), decltype({})>'.format(original, text)
                if number == part[-1]:
                    parts.append(('\n({}({}), {})\n'.format(function, number, text) if function != 'isMutationOn' else '\n' + text + '\n', (number,)))
                else:
                    parts.append(('\n{}({}) ? {} :\n'.format(function, number, text), (number,)))
            parts.append((')', ()))
        return parts + [(')', ())]

    def get_record_text(self, mutations, levels):
        """The levels say, how much is recorded for the number: 0 = the values are compared, 1 = the expression is reached, 2 = the function is reached,
        3 = nothing. What has no place gets the level 3 here."""
        self.mutations = mutations
        self.record = collections.defaultdict(lambda: collections.defaultdict(list))       # (begin, end, kind): {what: numbers}
        for number, mutation in enumerate(mutations):
            level = levels.get(number, 0)
            place = self.get_place(mutation)
            first, last = self.get_tokens(mutation)
            if level <= 1 and place:
                if place[2] == 'statement':
                    self.record[(*self.get_offsets(place[0], place[1]), 'statement')]['reach'].append(number)
                    continue
                if place[2] == 'value':
                    self.record[(*self.get_offsets(place[0], place[1]), 'expression')]['reach'].append(number)
                    continue
                parts = self.get_parts(first, last, place) if level == 0 else [place[:2]]
                pure = next((part for part in parts if self.is_pure(*part)), None) if level == 0 else None
                if pure:
                    key = (*self.get_offsets(*pure), 'condition' if pure == place[:2] and place[2] == 'condition' else 'expression')
                    self.record[key]['compare'].append(number)
                    if key[2] != 'condition' and not self.is_read(*pure):
                        self.record[key]['object'].append(number)
                else:
                    self.record[(*self.get_offsets(*place[:2]), 'condition' if place[2] == 'condition' else 'expression')]['reach'].append(number)
                continue
            brace = next((brace for _, brace in self.get_function(first) if first > brace), None)
            if level <= 2 and brace is not None:
                position = self.source.tokens[brace].end
                self.record[(position, position, 'begin')]['reach'].append(number)
            else:
                levels[number] = 3
        nodes = []
        opened = []
        for key in sorted(self.record, key=lambda key: (key[0], -key[1], key[2] != 'statement')):
            while opened and opened[-1] <= key[0]:
                opened.pop()
            if opened and key[1] > opened[-1]:
                for number in self.record[key]['reach'] + self.record[key]['compare']:
                    levels[number] = 3      # It does not fit into the other expression
                continue
            opened.append(key[1])
            nodes.append(Node(*key, ()))
        return self.finish(nodes, self.render_record_node, RECORD_TEXT.replace('@COUNT@', str(max(len(mutations), 1))))

    def render_record_node(self, node, inner):
        record = self.record[(node.begin, node.end, node.kind)]
        reached = record['reach']
        reach = 'reachMutations({{ {} }})'.format(', '.join(str(number) for number in reached))
        if node.kind == 'begin':
            return [('\n' + reach + ';\n', tuple(reached))]
        if node.kind == 'statement':
            return [('{\n' + reach + ';\n', tuple(reached))] + inner + [('\n}', ())]
        opening = 'static_cast<bool>(' if node.kind == 'condition' else '('
        parts = [('(', ())]
        if reached:
            parts.append(('\n' + reach + ',\n', tuple(reached)))
        if record['compare']:
            numbers = record['compare']
            value = 'getMutationObject(' if record['object'] else opening
            parts.append(('compareMutations({{ {} }}, [&] {{ return {}{}); }}'.format(', '.join(str(number) for number in numbers), value, self.get_text(node.begin, node.end)), tuple(numbers)))
            for number in numbers:
                parts.append((',\n[&] {{ return {}{}); }}\n'.format(value, self.get_text(node.begin, node.end, self.mutations[number])), (number,)))
            parts.append(('), ', ()))
        return parts + [(opening, ())] + inner + [('))', ())]


# ---- the build tree -------------------------------------------------------------------------------------------------


def limit_processes():
    """This process and all its children: no dialog after a crash, a limit of the memory, the lowest priority; they end together"""
    kernel = ctypes.WinDLL('kernel32', use_last_error=True)
    kernel.SetErrorMode(0x0001 | 0x0002 | 0x8000)
    kernel.GetCurrentProcess.restype = ctypes.c_void_p
    kernel.CreateJobObjectW.restype = ctypes.c_void_p
    kernel.SetPriorityClass.argtypes = [ctypes.c_void_p, ctypes.c_uint32]
    kernel.SetPriorityClass(kernel.GetCurrentProcess(), 0x00000040)     # IDLE_PRIORITY_CLASS, the children have it too

    class Limits(ctypes.Structure):
        _fields_ = [('PerProcessUserTimeLimit', ctypes.c_int64), ('PerJobUserTimeLimit', ctypes.c_int64), ('LimitFlags', ctypes.c_uint32), ('MinimumWorkingSetSize', ctypes.c_size_t),
                    ('MaximumWorkingSetSize', ctypes.c_size_t), ('ActiveProcessLimit', ctypes.c_uint32), ('Affinity', ctypes.c_size_t), ('PriorityClass', ctypes.c_uint32),
                    ('SchedulingClass', ctypes.c_uint32), ('IoInfo', ctypes.c_uint64 * 6), ('ProcessMemoryLimit', ctypes.c_size_t), ('JobMemoryLimit', ctypes.c_size_t),
                    ('PeakProcessMemoryUsed', ctypes.c_size_t), ('PeakJobMemoryUsed', ctypes.c_size_t)]

    limits = Limits()
    # The memory of a process, the end of all with the job, no dialog of an unhandled exception
    limits.LimitFlags = 0x00000100 | 0x00002000 | 0x00000400
    limits.ProcessMemoryLimit = MEMORY_LIMIT
    job = kernel.CreateJobObjectW(None, None)
    kernel.SetInformationJobObject.argtypes = [ctypes.c_void_p, ctypes.c_int, ctypes.c_void_p, ctypes.c_uint32]
    kernel.AssignProcessToJobObject.argtypes = [ctypes.c_void_p, ctypes.c_void_p]
    if not kernel.SetInformationJobObject(job, 9, ctypes.byref(limits), ctypes.sizeof(limits)) or not kernel.AssignProcessToJobObject(job, kernel.GetCurrentProcess()):
        fail('the processes cannot be limited, error {}'.format(ctypes.get_last_error()))
    return job


def get_process_time(process):
    """Seconds of the processor of one process"""
    kernel = ctypes.WinDLL('kernel32', use_last_error=True)
    kernel.GetProcessTimes.argtypes = [ctypes.c_void_p] + 4 * [ctypes.c_void_p]
    times = (ctypes.c_int64 * 4)()
    kernel.GetProcessTimes(int(process._handle), *(ctypes.addressof(times) + 8 * index for index in range(4)))
    return (times[2] + times[3]) * 1e-7


def get_processor_time(job):
    """Seconds of all processes of the job, also of those which have ended"""
    kernel = ctypes.WinDLL('kernel32', use_last_error=True)
    kernel.QueryInformationJobObject.argtypes = [ctypes.c_void_p, ctypes.c_int, ctypes.c_void_p, ctypes.c_uint32, ctypes.c_void_p]
    times = (ctypes.c_int64 * 6)()      # JOBOBJECT_BASIC_ACCOUNTING_INFORMATION, the times are the first ones
    kernel.QueryInformationJobObject(job, 1, times, ctypes.sizeof(times), None)
    return (times[0] + times[1]) * 1e-7


def get_compiler_environment(cache):
    """The environment of the compiler of the tree (vcvars64.bat of the same Visual Studio)"""
    compiler = cache.get('CMAKE_CXX_COMPILER', '')
    position = compiler.replace('\\', '/').upper().find('/VC/TOOLS/MSVC/')
    if position < 0:
        fail('the tree is not of MSVC: ' + compiler)
    script = os.path.join(compiler[:position], 'VC', 'Auxiliary', 'Build', 'vcvars64.bat')
    process = run_process('cmd /s /c ""{}" >nul && set"'.format(script), stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, check=False)
    environment = dict(line.split('=', 1) for line in process.stdout.decode(errors='replace').splitlines() if '=' in line)
    if process.returncode != 0 or 'INCLUDE' not in {name.upper() for name in environment}:
        fail('the environment of the compiler cannot be read: ' + script)
    return environment


class Tree:
    """A release tree of Ninja: its commands and programs"""

    def __init__(self, path):
        self.path = os.path.abspath(path)
        cache_path = os.path.join(self.path, 'CMakeCache.txt')
        if not os.path.isfile(cache_path) or not os.path.isfile(os.path.join(self.path, 'build.ninja')):
            fail('no build tree of Ninja: ' + path)
        self.cache = self.read_cache(self.path)
        self.source = os.path.normpath(self.cache['CMAKE_HOME_DIRECTORY'])
        self.binaries = next((path for path in (os.path.join(self.path, 'usr', 'bin'), os.path.join(self.path, 'bin')) if os.path.isdir(path)), None)
        self.environment = get_compiler_environment(self.cache)
        self.dependencies = None        # object: headers
        self.statements = []
        with open(os.path.join(self.path, 'build.ninja'), encoding='utf-8', errors='replace') as file:
            text = file.read().replace('$\n', '')
        for match in re.finditer(r'^build ([^\n]*?)(?<!\$): (\S+)([^\n]*)\n((?:  [^\n]*\n)*)', text, re.MULTILINE):
            inputs = re.split(r' \|\|? ', match.group(3) + ' ')[0]
            variables = dict(re.findall(r'^  (\w+) = (.*)$', match.group(4), re.MULTILINE))
            self.statements.append((self.split(match.group(1)), match.group(2), self.split(inputs), variables))

    @staticmethod
    def read_cache(path):
        cache = {}
        with open(os.path.join(path, 'CMakeCache.txt'), encoding='utf-8', errors='replace') as file:
            for line in file:
                match = re.match(r'([^#/:=][^:=]*):[A-Z]+=(.*)', line.rstrip('\r\n'))
                if match:
                    cache[match.group(1)] = match.group(2)
        return cache

    @staticmethod
    def split(text):
        """Paths of a statement of Ninja"""
        return [re.sub(r'\$(.)', r'\1', path) for path in re.findall(r'(?:\$.|[^\s$])+', text) if path != '|']

    def get_objects(self, source_path):
        """[(object, {target: statement})] of a source"""
        path = os.path.normcase(os.path.normpath(source_path))
        objects = []
        for outputs, rule, inputs, _ in self.statements:
            if 'CXX_COMPILER' in rule and any(os.path.normcase(os.path.normpath(os.path.join(self.path, name))) == path for name in inputs):
                targets = [statement for statement in self.statements if '_LINKER_' in statement[1] and outputs[0] in statement[2]]
                objects.append((outputs[0], targets))
        return objects

    def get_users(self, header, targets, left_out):
        """[(object, source)]: the other sources of the targets, which include the header, also through another one"""
        if self.dependencies is None:
            process = run_process([self.cache.get('CMAKE_MAKE_PROGRAM', 'ninja'), '-C', self.path, '-t', 'deps'], stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, check=True)
            self.dependencies = {}
            headers = None
            for line in process.stdout.decode(errors='replace').splitlines():
                if line.startswith('    '):
                    headers.append(line.strip())
                elif ': #deps ' in line:
                    headers = self.dependencies.setdefault(os.path.normpath(line.partition(': #deps ')[0]), [])
        inputs = {path for target in targets for path in target[2]}
        name = os.path.normcase(os.path.normpath(header))
        users = []
        for outputs, rule, sources, _ in self.statements:
            if 'CXX_COMPILER' in rule and outputs[0] in inputs and outputs[0] not in left_out:
                headers = [path for path in self.dependencies.get(os.path.normpath(outputs[0]), ()) if path.endswith(os.path.basename(header))]
                if any(os.path.normcase(os.path.normpath(os.path.join(self.path, path))) == name for path in headers):
                    users.append((outputs[0], os.path.normpath(os.path.join(self.path, sources[0]))))
        return users

    def get_command(self, output):
        """The command of the compiler"""
        ninja = self.cache.get('CMAKE_MAKE_PROGRAM', 'ninja')
        process = run_process([ninja, '-C', self.path, '-t', 'commands', '-s', output], stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, check=False)
        lines = [line for line in process.stdout.decode(errors='replace').splitlines() if ' -c ' in line or ' /c ' in line]
        if len(lines) != 1:
            fail('no command for {}'.format(output))
        return lines[0]

    def check_built(self, programs):
        """The programs and their libraries have to be built from the present sources, also of the tests: an older program does not have the new tests.
        It is a dry run of Ninja; the rule of build.ninja is left out, because it has always work in a tree with CONFIGURE_DEPENDS."""
        with open(os.path.join(self.path, 'build.ninja'), encoding='utf-8') as file:
            text = file.read()
        name = 'mutation_check_{}.ninja'.format(os.getpid())
        path = os.path.join(self.path, name)
        try:
            with open(path, 'w', encoding='utf-8', newline='\n') as file:
                file.write(re.sub(r'^build build\.ninja[^\n]*\n(?:  [^\n]*\n)*', '', text, flags=re.MULTILINE))
            process = run_process([self.cache.get('CMAKE_MAKE_PROGRAM', 'ninja'), '-C', self.path, '-f', name, '-n'] + sorted(programs), stdin=subprocess.DEVNULL,
                                     stdout=subprocess.PIPE, stderr=subprocess.STDOUT, check=False)
        finally:
            if os.path.exists(path):
                os.remove(path)
        output = process.stdout.decode(errors='replace')
        if process.returncode != 0 or 'no work to do' not in output:
            fail('build the tests first, they are not of the present sources:\n' + '\n'.join(output.splitlines()[:6]))

    def get_test_sources(self, program):
        """The sources of a program of the tests and the headers beside them"""
        statement = next(statement for statement in self.statements if '_EXECUTABLE_LINKER_' in statement[1] and os.path.splitext(os.path.basename(statement[0][0]))[0] == program)
        inputs = set(statement[2])
        objects = {outputs[0]: os.path.normpath(os.path.join(self.path, sources[0])) for outputs, rule, sources, _ in self.statements if 'CXX_COMPILER' in rule and outputs[0] in inputs}
        paths = {path for path in objects.values() if not path.startswith(self.path)}
        directories = {os.path.dirname(path) for path in paths}
        process = run_process([self.cache.get('CMAKE_MAKE_PROGRAM', 'ninja'), '-C', self.path, '-t', 'deps'] + sorted(objects), stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, check=False)
        for line in process.stdout.decode(errors='replace').splitlines():
            path = os.path.normpath(os.path.join(self.path, line.strip())) if line.startswith('    ') else ''
            if os.path.dirname(path) in directories and os.path.isfile(path):
                paths.add(path)
        return sorted(paths)

    def get_test_environment(self, directory):
        prefixes = [prefix for prefix in self.cache.get('CMAKE_PREFIX_PATH', '').split(';') if prefix]
        if self.cache.get('Qt6_DIR'):
            prefixes.append(os.path.join(self.cache['Qt6_DIR'], '..', '..', '..'))
        if self.cache.get('VCPKG_TARGET_TRIPLET') and self.cache.get('VCPKG_INSTALLED_DIR'):
            prefixes.append(os.path.join(self.cache['VCPKG_INSTALLED_DIR'], self.cache['VCPKG_TARGET_TRIPLET']))
        environment = dict(os.environ)
        environment['PATH'] = os.pathsep.join([directory] + [os.path.normpath(os.path.join(prefix, 'bin')) for prefix in prefixes] + [environment.get('PATH', '')])
        environment['QT_QPA_PLATFORM'] = 'offscreen'
        environment['PDF4QT_TEST_TIMEOUT_FACTOR'] = '5'
        return environment


# ---- the runs -------------------------------------------------------------------------------------------------------


class TestProgram:
    """A program of tests with the usual time of its functions. The rows of a long function are divided: 'function#3' is a part of them."""

    def __init__(self, name, left_out):
        self.name = name
        self.left_out = left_out
        self.times = {}                 # function or a part of it: seconds
        self.rows = {}                  # function: names of its rows
        self.parts = {}                 # part of a function: (its rows, seconds of the function)

    def set_times(self, output):
        self.times = {}
        self.rows = {}
        self.parts = {}
        for match in re.finditer(r'<TestFunction name="(\w+)">(.*?)</TestFunction>', output, re.DOTALL):
            durations = re.findall(r'<Duration msecs="([\d.]+)"', match.group(2))
            if match.group(1) not in ('initTestCase', 'cleanupTestCase'):
                self.times[match.group(1)] = float(durations[-1]) / 1000.0 if durations else 0.0
                self.rows[match.group(1)] = list(dict.fromkeys(re.findall(r'<DataTag><!\[CDATA\[(.*?)\]\]></DataTag>', match.group(2))))

    def divide(self, function):
        """The rows of a long function are recorded and run in parts. Returns the parts, or the function."""
        rows = self.rows.get(function, [])
        seconds = self.times[function]
        count = min(len(rows), LARGEST_PARTS, math.ceil(seconds / PART_SECONDS))
        if count < 2 or not all(row.isascii() and row.isprintable() for row in rows):
            return [function]
        parts = ['{}#{}'.format(function, index) for index in range(count)]
        del self.times[function]
        for index, part in enumerate(parts):
            self.parts[part] = (rows[len(rows) * index // count:len(rows) * (index + 1) // count], seconds)
            self.times[part] = seconds / count
        return parts

    def unite(self, function):
        for part in [part for part in self.parts if get_function(part) == function]:
            self.times[function] = self.parts.pop(part)[1]
            del self.times[part]

    def get_arguments(self, functions):
        """[(function or part, argument of the program)]"""
        arguments = []
        for function in functions:
            arguments += [(function, get_function(function) + ':' + row) for row in self.parts[function][0]] if function in self.parts else [(function, function)]
        return arguments

    def get_longest(self, function):
        """The seconds that the function or a part of it can take"""
        return self.parts[function][1] if function in self.parts else self.times.get(function, 0.0)


def get_function(part):
    return part.partition('#')[0]


class History:
    """The functions, which have found the mutations: those of the near lines are asked first"""

    def __init__(self):
        self.kills = collections.defaultdict(list)      # file: [(line, program, function)]
        self.lock = threading.Lock()

    def add(self, mutation, program, function):
        with self.lock:
            bisect.insort(self.kills[mutation.file], (mutation.line, program, function))

    def get_best(self, mutations, times):
        """The functions of the dictionary of the times, which can find the mutations soonest"""
        weights = collections.defaultdict(float)
        with self.lock:
            for mutation in mutations:
                for line, program, function in self.kills[mutation.file]:
                    weights[(program, function)] += 1.0 / (1.0 + abs(line - mutation.line)) + 1e-3
        # An older result does not know the part of the function
        for program, part in times:
            weights[(program, part)] += weights.get((program, get_function(part)), 0.0) if part != get_function(part) else 0.0
        return sorted((item for item in weights if item in times and weights[item] > 0.0), key=lambda item: weights[item] / (0.05 + times[item]), reverse=True)[:6]

    def get_order(self, mutation, programs, functions):
        """[(program, [functions])] in the order of the runs. The functions are {(program, function): how often was the value different}."""
        times = {(program.name, function): seconds for program in programs for function, seconds in program.times.items() if (program.name, function) in functions}
        best = self.get_best([mutation], times)
        # The first program is the own test of the source, the others only use it
        first = programs[0].name
        rest = sorted((item for item in times if item not in best), key=lambda item: (times[item] > LONG_SECONDS, (0.02 + times[item]) / (1.0 + functions[item]) * (1.0 if item[0] == first else OTHER_PROGRAMS)))
        order = []
        for program, function in best + rest:
            if order and order[-1][0] == program:
                order[-1][1].append(function)
            else:
                order.append((program, [function]))
        return order


class Candidate:
    """A mutation, which is not decided yet"""

    def __init__(self, mutation, functions):
        self.mutation = mutation
        self.functions = functions      # {(program, function): how often was the value different}
        self.reason = ''                # Why is it a survivor without a run?
        self.seconds = 0.0
        self.reached = set()            # {(program, function)}

    def get_survivor(self):
        """The result of a survivor with the functions of the tests that reach it: '*' = its value was another one there"""
        different = {(program, get_function(part)) for program, part in self.functions}
        names = {(program, get_function(part)) for program, part in self.reached} | different
        return {'result': 'survived', **({'reason': self.reason} if self.reason else {}), 'reached': sorted('{}.{}{}'.format(*name, '*' if name in different else '') for name in names)}


class Worker:
    """Compiles the changed copies of one source in its own directory and runs the tests there"""

    def __init__(self, run, name):
        self.run = run
        self.directory = os.path.join(run.directory, name)
        self.sources = os.path.join(self.directory, 'src')
        self.binaries = os.path.join(self.directory, 'bin')
        for path in (self.sources, self.binaries):
            shutil.rmtree(path, ignore_errors=True)
            os.makedirs(path)
        for path in glob.glob(os.path.join(glob.escape(run.tree.binaries), '*')):
            name = os.path.basename(path)
            if name.lower().endswith('.dll') or os.path.splitext(name)[0] in [program.name for program in run.programs]:
                shutil.copy2(path, self.binaries)
        self.changed_programs = []      # Linked with a changed header, the next mutation needs the original ones
        self.environment = run.tree.get_test_environment(self.binaries)
        self.objects = {}               # Without a change
        self.error = ''

    def write(self, mutations, text=None):
        for source in self.run.sources:
            is_changed = any(mutation.file == source.name for mutation in mutations)
            path = os.path.join(self.sources, os.path.basename(source.path))
            # A copy of the header would hide nothing, but it is compiled only for its mutations
            if source.path.endswith('.h') and not is_changed:
                if os.path.exists(path):
                    os.remove(path)
                continue
            with open(path, 'w', encoding='utf-8', newline='') as file:
                file.write(text if is_changed and text else source.apply(mutations if is_changed else []))

    def copy_program(self, path):
        for attempt in range(20):
            try:
                shutil.copy2(path, self.binaries)
                return
            except PermissionError:
                # The program has just been ended, its file is locked for a moment
                time.sleep(0.25 * (attempt + 1))
        fail('{} cannot be copied'.format(path))

    def get_object_path(self, build):
        return os.path.join(self.directory, build.name + '.obj')

    def compile_original(self):
        """The objects without a change, they are compared with those of a mutation"""
        self.write([])
        for build in self.run.builds:
            data = self.compile(build)
            if data is None:
                fail('the source without a change cannot be compiled:\n' + self.error)
            self.objects[build.object] = data

    def compile(self, build, header=None, is_checked=False):
        """Returns the content of the object, None = an error. The syntax is only checked, if it is wanted."""
        path = self.get_object_path(build)
        if os.path.exists(path):
            os.remove(path)
        source = build.user or os.path.join(self.sources, os.path.basename(self.run.sources[0].path))
        if header:
            # The changed header is read as the first one, its guard hides the original one then
            source += '" "/FI' + os.path.join(self.sources, header)
        command = '{} "/Fo{}" {} "{}"'.format(build.command_for_header if header else build.command, path, '/Zs' if is_checked else '-c', source)
        process = run_process(command, cwd=self.run.tree.path, env=self.run.tree.environment, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, check=False)
        self.error = process.stdout.decode(errors='replace')
        if is_checked and process.returncode == 0:
            return b''
        if process.returncode != 0 or not os.path.isfile(path):
            return None
        with open(path, 'rb') as file:
            return file.read()

    def link(self, target, users=()):
        outputs, _, inputs, variables = target
        name = os.path.basename(outputs[0])
        changed = {build.object: self.get_object_path(build) for build in self.run.builds + list(users)}
        paths = [changed.get(path, path) for path in inputs]
        response = os.path.join(self.directory, name + '.rsp')
        with open(response, 'w', encoding='utf-8') as file:
            file.write('\n'.join('"{}"'.format(path) for path in paths) + '\n' + re.sub(r'\$(.)', r'\1', variables.get('LINK_LIBRARIES', '')))
            for build in self.run.builds:
                if build.object in inputs and build.extra_object:
                    file.write('\n"{}"'.format(build.extra_object))
        kind = ' /dll' if name.lower().endswith('.dll') else ''
        command = '"{}" /nologo "@{}" "/out:{}" "/implib:{}"{} /machine:x64 /INCREMENTAL:NO /OPT:NOREF /OPT:NOICF /ignore:4217,4286'.format(
            self.run.linker, response, os.path.join(self.binaries, name), os.path.join(self.directory, name + '.lib'), kind)
        for attempt in range(5):
            process = run_process(command, cwd=self.run.tree.path, env=self.run.tree.environment, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, check=False)
            if process.returncode == 0:
                return True
            # The file of a program, which has just been ended, can be locked for a moment
            time.sleep(0.5 * (attempt + 1))
        self.error = process.stdout.decode(errors='replace')
        return False

    def get_error(self):
        """The first error of the compiler or of the linker"""
        return next((line.strip() for line in self.error.splitlines() if 'error' in line), self.error.strip())[-200:]

    def run_functions(self, name, functions, limit):
        """Returns (result, function, message): passed, killed, timeout. The limits are the seconds for all of them and {function: seconds}. The logger
        of plain texts does not write to a pipe on Windows."""
        program = self.run.get_program(name)
        arguments = program.get_arguments(functions)
        size = 0
        for index, (function, argument) in enumerate(arguments):
            size += len(argument) + 3
            if size > LARGEST_COMMAND:
                following = [other for other in functions if other in {other for other, _ in arguments[index:]} and other not in {other for other, _ in arguments[:index]}] or [function]
                first = [other for other in functions if other not in following]
                if first:
                    result = self.run_functions(name, first, limit)
                    return result if result[0] != 'passed' else self.run_functions(name, following, limit)
        command = [os.path.join(self.binaries, name + '.exe'), '-nocrashhandler', '-o', '-,xml'] + [argument for _, argument in arguments]
        process = subprocess.Popen(command, creationflags=NO_WINDOW, cwd=self.directory, env=self.environment, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        lines = queue.Queue()

        def read():
            for line in process.stdout:
                lines.put(line)
            lines.put(None)

        reader = threading.Thread(target=read, daemon=True)
        reader.start()
        total, limits = limit
        longest = max(limits.values())
        count = 0                   # Of the functions begun
        begin = last = time.monotonic()
        last_time = 0.0             # Of the processor
        current = functions[0] if functions else ''
        result = None
        message = None              # The lines of a failure
        while result is None:
            wait = min(begin + total, last + longest) - time.monotonic()
            try:
                line = lines.get(timeout=max(wait, 0.01))
            except queue.Empty:
                now = time.monotonic()
                if now >= min(begin + total, last + longest):
                    # The priority is the lowest one, so it is possible that the process did not run
                    used = get_process_time(process)
                    is_starved = used < total and used - last_time < longest and now < min(begin + STARVED_FACTOR * total, last + STARVED_FACTOR * longest)
                    if not is_starved:
                        result = ('timeout', current, BUSY_MESSAGE if used >= total or used - last_time >= longest else '')
                    else:
                        time.sleep(0.2)
                continue
            if line is None:
                code = process.wait()
                result = ('passed', '', '') if code == 0 else ('undecided', current, '') if code == UNDECIDED_CODE else ('killed', current, 'exit code {}'.format(code))
                break
            last = time.monotonic()
            last_time = get_process_time(process)
            text = line.decode(errors='replace').strip()
            if message is not None:
                message += ' ' + text
                if '</Incident>' in text or len(message) > 2000:
                    result = ('killed', current, re.sub(r'<!\[CDATA\[|\]\]>|</?\w+>', '', message).strip())
                continue
            match = re.match(r'<TestFunction name="(\w+)">', text)
            if match:
                if match.group(1) not in ('initTestCase', 'cleanupTestCase') and count < len(arguments):
                    current = arguments[count][0]
                    longest = limits[current]
                    count += 1
            elif re.match(r'<Incident type="(?:fail|xpass)"', text):
                message = ''
        if process.poll() is None:
            process.kill()
            process.wait()
        reader.join()
        process.stdout.close()
        return result

    def build_mutations(self, mutations, text=None):
        """Compiles the source with the mutations. Returns broken, equivalent, or None. The programs are linked before their first use."""
        self.write(mutations, text)
        self.linked = set()
        self.environment.pop('PDF4QT_MUTATIONS', None)
        header = os.path.basename(mutations[0].file) if mutations[0].file.endswith('.h') else None
        self.users_of_header = self.run.users.get(header, [])
        for output in self.changed_programs:
            self.copy_program(os.path.join(self.run.tree.path, output))
        self.changed_programs = self.run.programs_with_header.get(header, [])
        is_changed = False
        for build in self.run.builds + self.users_of_header:
            data = self.compile(build, header)
            if data is None:
                return 'broken'
            if header or data != self.objects.get(build.object):
                is_changed = True
        return None if is_changed else 'equivalent'

    def run_tests(self, mutation, functions):
        """Runs the functions {(program, function): differences} up to the first failure. Returns (result, program, function, message)."""
        for name, names in self.run.history.get_order(mutation, self.run.programs, functions):
            if not self.link_program(name):
                return 'broken', name, '', self.get_error()
            while names:
                limit = self.run.get_limit(name, names)
                result, function, message = self.run_functions(name, names, limit)
                if result != 'passed' and (result == 'timeout' and message != BUSY_MESSAGE or re.search(r'\d ms\b|timer|elapsed', message)):
                    # The machine can be busy: the same function alone again, then the next ones
                    position = names.index(function) if function in names else 0
                    repeated = [function] if function in names else names
                    result, _, message = self.run_functions(name, repeated, (2 * limit[0], {item: 2 * seconds for item, seconds in limit[1].items()}))
                    if result == 'passed':
                        names = names[position + 1:] if function in names else []
                        continue
                if result != 'passed':
                    return result, name, function, message
                break
        return 'passed', '', '', ''

    def link_program(self, name):
        """The program and its libraries, once after each compilation"""
        for output in self.run.needed[name] + [output for output in self.changed_programs if os.path.splitext(os.path.basename(output))[0] == name]:
            if output not in self.linked:
                if not self.link(self.run.targets[output], self.users_of_header):
                    return False
                self.linked.add(output)
        return True

    def build_conditions(self, source, get_text, leave_out):
        """Compiles the source with all its mutations in one text and links all programs. get_text returns (text, numbers by lines, places by lines);
        the numbers with an error are given to leave_out, and the text is made again."""
        header = os.path.basename(source.path) if source.path.endswith('.h') else None
        path = os.path.join(self.sources, os.path.basename(source.path))
        builds = self.run.builds + self.run.users.get(header, [])
        for is_checked in (True, False):
            while True:
                text, lines, origins = get_text()
                self.write([])
                with open(path, 'w', encoding='utf-8', newline='') as file:
                    file.write(text)
                compilers = [copy.copy(self) for _ in builds]
                contents = self.run.share(lambda item: item[0].compile(item[1], header, is_checked), list(zip(compilers, builds)), (self.run.arguments.jobs + 1) // 2)
                errors = [compiler.error for compiler, content in zip(compilers, contents) if content is None]
                if not errors:
                    break
                self.error = '\n'.join(errors)
                numbers = get_wrong_numbers(self.error, os.path.basename(path), source, lines, origins)
                if not numbers:
                    fail('the source with the mutations cannot be compiled:\n' + self.error[-2000:])
                leave_out(numbers)
        self.linked = set()
        self.users_of_header = self.run.users.get(header, [])
        self.changed_programs = self.run.programs_with_header.get(header, [])
        for program in self.run.programs:
            if not self.link_program(program.name):
                fail('{} cannot be linked:\n{}'.format(program.name, self.error))

    def get_runner(self, index):
        """Runs the same programs in another directory"""
        runner = copy.copy(self)
        runner.directory = os.path.join(self.directory, 'run{}'.format(index))
        os.makedirs(runner.directory, exist_ok=True)
        runner.environment = dict(self.environment)
        return runner

    def build_switched(self, candidates):
        """Compiles the source with a copy of a function for each candidate. Returns those that are in the program; the others have to be compiled alone."""
        source = self.run.get_source(candidates[0].mutation)
        while candidates:
            mutations = [candidate.mutation for candidate in candidates]
            text, places = source.apply_switched(mutations)
            if self.build_mutations(mutations, text) != 'broken':
                break
            # The copies with an error, or a use of a template with an error
            lines = []
            is_error = False
            for line in self.error.splitlines():
                kind = re.search(r'\) ?: (?:fatal )?(error|warning)', line)
                is_error = kind.group(1) == 'error' if kind else is_error
                lines += [int(number) for number in re.findall(re.escape(os.path.basename(source.path)) + r'\((\d+)', line)] if is_error else []
            wrong = {index for index, (first, last) in enumerate(places) for line in lines if first <= line <= last}
            if not wrong:
                # A value, which has to be a compile time constant elsewhere, else all of them
                wrong = {index for index, mutation in enumerate(mutations) if not source.get_switched(mutation)[2]} or set(range(len(mutations)))
            candidates = [candidate for index, candidate in enumerate(candidates) if index not in wrong]
        return candidates

    def switch(self, numbers):
        self.environment['PDF4QT_MUTATIONS'] = ','.join(str(number) for number in numbers)

    def execute_switched(self, candidates):
        """Each candidate alone, all of them in one program as copies of their functions"""
        self.time = time.monotonic()
        built = self.build_switched(candidates)
        self.spend(candidates)
        for number, candidate in enumerate(built):
            if self.run.arguments.stop.is_set():
                return
            self.switch([number])
            if self.decide(candidate):
                candidates = [other for other in candidates if other is not candidate]
        self.switch([])
        for candidate in candidates:
            self.execute_alone(candidate)

    def spend(self, candidates):
        """The time from the last call belongs to the candidates"""
        now = time.monotonic()
        for candidate in candidates:
            candidate.seconds += (now - self.time) / len(candidates)
        self.time = now

    def is_broken(self, candidate):
        """Only the syntax is checked; the result is saved, if the source cannot be compiled"""
        self.time = time.monotonic()
        mutation = candidate.mutation
        header = os.path.basename(mutation.file) if mutation.file.endswith('.h') else None
        self.write([mutation])
        is_broken = self.compile(self.run.builds[0], header, True) is None
        self.spend([candidate])
        if is_broken:
            self.run.save(mutation, {'result': 'broken', 'message': self.get_error()}, candidate.seconds)
        return is_broken

    def execute_alone(self, candidate):
        """Compiles the source with this mutation only"""
        self.time = time.monotonic()
        if not self.objects:
            self.compile_original()
        result = self.build_mutations([candidate.mutation])
        self.spend([candidate])
        if result:
            self.run.save(candidate.mutation, {'result': result, **({'message': self.get_error()} if result == 'broken' else {})}, candidate.seconds)
            return
        self.decide(candidate)

    def execute_condition(self, candidate, number):
        """The program has the mutation as a condition"""
        self.time = time.monotonic()
        self.environment['PDF4QT_MUTATION'] = str(number)
        return self.decide(candidate)

    def decide(self, candidate):
        """Runs the functions with one mutation. Returns False, if only a program of its own can decide."""
        result, name, function, message = self.run_tests(candidate.mutation, candidate.functions)
        self.spend([candidate])
        if result == 'undecided':
            return False
        record = candidate.get_survivor() if result == 'passed' else {'result': result}
        if name:
            record['test'] = name + '.' + get_function(function)
            self.run.history.add(candidate.mutation, name, function)
        if message:
            record['message'] = message[:300]
        self.run.save(candidate.mutation, record, candidate.seconds)
        return True


def get_wrong_numbers(error, name, source, lines, origins):
    """The numbers of the mutations, from which the errors of the compiler come"""
    pattern = re.compile(re.escape(name) + r'\((\d+)(?:,\d+)?\)')
    blocks = []
    followers = set()                   # The variable has no type because of an error before it
    for line in error.splitlines():
        kind = re.search(r'\) ?: (?:fatal )?(error|warning)', line)
        if kind:
            blocks.append([] if kind.group(1) == 'error' else None)
            if 'C3536' in line:
                followers.add(len(blocks) - 1)
        if blocks and blocks[-1] is not None:
            blocks[-1] += [int(number) for number in pattern.findall(line)]
    wrong = set()
    units = set()
    everything = set().union(*lines.values()) if lines else set()
    spoiled = set()
    for index, block in enumerate(blocks):
        if block is None:
            continue
        numbers = next((lines[line] for line in block if line in lines), None)
        if numbers:
            unit = source.unit_of_number.get(min(numbers))
            if index in followers and wrong:
                spoiled.add(unit)
            if unit in spoiled:
                continue
            wrong |= numbers
            continue
        # The error is in another place: a constant is not constant any more
        for line in block[:1]:
            place = next(((begin, offset) for begin, offset in reversed(origins) if begin <= line and offset is not None), None)
            if place:
                offset = source.starts[min(bisect.bisect_right(source.starts, place[1]) - 1 + line - place[0], len(source.starts) - 1)]
                units.add(source.get_unit(offset).first)
    if units and not wrong:
        return {number for number in everything if source.unit_of_number.get(number) in units} or everything
    return wrong or everything


class Build:
    """How an object of the source is compiled"""

    def __init__(self, run, index, output, user=None):
        self.object = output
        self.user = user                # Another source, which is compiled only for the mutations of the header
        self.name = '{}{}{}'.format(os.path.basename(run.sources[0].path).split('.')[0], '_user' if user else '', index)
        command = run.tree.get_command(output)
        self.extra_object = None
        command = re.sub(r'\s(?:/showIncludes|/FS)(?=\s|$)', ' ', command)
        command = re.sub(r'\s/F[od]\S+', ' ', command)
        command = re.sub(r'\s[-/]c\s+\S+', ' ', command) + ' /Brepro "/I{}"'.format(os.path.dirname(run.sources[0].path))
        # The mutated header must not be in the precompiled headers, also as a header of another one. Those of the tree are used, when they are
        # only of Qt and of the standard library.
        self.command_for_header = command
        forced = re.search(r'\s/FI(\S+)', command)
        command = re.sub(r'\s(?:/Yu|/Fp|/FI)\S+', ' ', command)
        if forced:
            with open(os.path.join(run.tree.path, forced.group(1)), encoding='utf-8', errors='replace') as file:
                if re.search(r'#include\s+"', file.read()):
                    self.command_for_header = command
        if user:
            return

        # The headers of the source are precompiled, they take the most of the time
        includes = re.match(r'(?:\s*(?://[^\n]*|#include[^\n]*)?\n)*', run.sources[0].text).group()
        includes = re.findall(r'^#include[^\n]*', includes, re.MULTILINE)
        self.command = self.precompile(run, command, forced.group(1) if forced else None, includes, 'all')
        self.extra_object = self.precompiled

    def precompile(self, run, command, forced, includes, name):
        base = os.path.join(run.directory, self.name + '_' + name)
        with open(base + '.h', 'w', encoding='utf-8') as file:
            file.write(''.join('#include "{}"\n'.format(path) for path in [forced] if path) + '\n'.join(includes) + '\n')
        with open(base + '.cpp', 'w', encoding='utf-8') as file:
            file.write('')
        options = ' "/Fp{0}.pch" "/FI{0}.h"'.format(base)
        process = run_process('{0} "/Yc{1}.h"{2} "/Fo{1}.obj" -c "{1}.cpp"'.format(command, base, options), cwd=run.tree.path, env=run.tree.environment, stdin=subprocess.DEVNULL,
                                 stdout=subprocess.PIPE, stderr=subprocess.STDOUT, check=False)
        if process.returncode != 0:
            fail('the headers cannot be precompiled:\n' + process.stdout.decode(errors='replace'))
        self.precompiled = base + '.obj'
        return command + ' "/Yu{}.h"'.format(base) + options


class Run:
    """The mutations of one source"""

    def __init__(self, tree, path, programs, out, arguments):
        self.tree = tree
        self.programs = programs
        self.arguments = arguments
        self.directory = os.path.join(out, os.path.basename(path).split('.')[0])
        os.makedirs(self.directory, exist_ok=True)
        self.sources = [Source(os.path.relpath(path, tree.source).replace('\\', '/'), path)]
        stem = os.path.splitext(path)[0]
        for header in (stem + '.h',) + tuple(os.path.join(os.path.dirname(path), name) for name in HEADERS.get(os.path.basename(stem), ())):
            if os.path.isfile(header):
                self.sources.append(Source(os.path.relpath(header, tree.source).replace('\\', '/'), header))
        self.history = History()
        # What the tests were: their sources and the functions left out
        texts = []
        for program in sorted(programs, key=lambda program: program.name):
            texts += [program.name] + sorted(program.left_out)
            for source in tree.get_test_sources(program.name):
                with open(source, encoding='utf-8', errors='replace') as file:
                    texts.append(file.read())
        self.tests = get_hash(texts)
        self.results_path = os.path.join(out, 'results.jsonl')
        self.write_lock = threading.Lock()

    def prepare(self):
        self.tree.check_built([program.name for program in self.programs])
        found = self.tree.get_objects(self.sources[0].path)
        if not found:
            fail('{} is not compiled in the tree'.format(self.sources[0].name))
        self.targets = {}
        for _, targets in found:
            for target in targets:
                self.targets[target[0][0]] = target
        # Each test needs its own program, when it contains the source, else the libraries with the source
        libraries = [output for output in self.targets if output.lower().endswith('.dll')]
        names = {os.path.splitext(os.path.basename(output))[0]: output for output in self.targets}
        self.needed = {program.name: [names[program.name]] if program.name in names else libraries for program in self.programs}
        used = {output for outputs in self.needed.values() for output in outputs}
        objects = [output for output, targets in found if any(target[0][0] in used for target in targets)]
        self.builds = [Build(self, index, output) for index, output in enumerate(objects)]
        self.users = {}                 # header: the builds of the other sources, which include it
        self.left_out = set()           # Headers with too many users
        self.programs_with_header = {}  # header: programs of the tests with such a source
        programs = {os.path.splitext(os.path.basename(statement[0][0]))[0]: statement for statement in self.tree.statements if '_EXECUTABLE_LINKER_' in statement[1]}
        programs = {name: programs[name] for name in self.needed if name in programs}
        for source in self.sources[1:]:
            header = os.path.basename(source.path)
            users = self.tree.get_users(source.path, [self.targets[output] for output in used] + list(programs.values()), objects)
            if len(users) > self.arguments.users:
                self.left_out.add(source.name)
                print('{} is read by {} sources, it is not mutated (--users)'.format(source.name, len(users)), flush=True)
                users = []
            self.users[header] = [Build(self, '{}_{}'.format(header.split('.')[0], index), output, path) for index, (output, path) in enumerate(users)]
            self.programs_with_header[header] = []
            for name, statement in programs.items():
                output = statement[0][0]
                if output not in self.needed[name] and any(user in statement[2] for user, _ in users):
                    self.targets[output] = statement
                    self.programs_with_header[header].append(output)
        linker = os.path.join(self.tree.environment.get('VCINSTALLDIR', self.tree.environment.get('VCInstallDir', '')), 'Tools', 'Llvm', 'x64', 'bin', 'lld-link.exe')
        self.linker = linker if os.path.isfile(linker) else 'link.exe'

    def measure(self, runners):
        """The usual time of the tests in the program with the mutations, with as many processes as later"""
        def run_program(item):
            runner, program = item
            process = run_process([os.path.join(runner.binaries, program.name + '.exe'), '-o', '-,xml'], cwd=runner.directory, env=runner.environment, stdin=subprocess.DEVNULL,
                                     stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, check=False)
            if process.returncode != 0:
                fail('{} fails without a mutation (exit code {})'.format(program.name, process.returncode))
            program.set_times(process.stdout.decode(errors='replace'))

        self.share(run_program, [(runners[index % len(runners)], program) for index, program in enumerate(self.programs)], len(runners))
        for program in self.programs:
            for function in program.left_out:
                if function not in program.times:
                    fail('{} has no function {}'.format(program.name, function))
                del program.times[function]
        self.times = {(program.name, function): seconds for program in self.programs for function, seconds in program.times.items()}

    @staticmethod
    def share(function, items, jobs):
        with concurrent.futures.ThreadPoolExecutor(max(jobs, 1)) as executor:
            return list(executor.map(function, items))

    def get_limit(self, name, functions):
        """The limits of the time in seconds: of the functions together and of each of them"""
        program = self.get_program(name)
        times = {function: program.get_longest(function) for function in functions}
        together = {get_function(function): seconds for function, seconds in times.items()}
        return SLACK_SECONDS + TIME_FACTOR * sum(together.values()), {function: SLACK_SECONDS + TIME_FACTOR * seconds for function, seconds in times.items()}

    def get_program(self, name):
        return next(program for program in self.programs if program.name == name)

    def get_source(self, mutation):
        return next(source for source in self.sources if source.name == mutation.file)

    def save(self, mutation, result, seconds):
        source = self.get_source(mutation)
        record = {'key': mutation.key, 'file': mutation.file, 'line': mutation.line, 'rule': mutation.rule, 'change': source.describe(mutation),
                  'text': source.lines[mutation.line - 1].strip()[:200], **result, 'seconds': round(seconds, 2),
                  'function': source.get_unit(mutation.begin).fingerprint, 'tests': self.tests, **({'alone': True} if self.arguments.alone else {})}
        with self.write_lock:
            with open(self.results_path, 'a', encoding='utf-8') as file:
                file.write(json.dumps(record) + '\n')
            self.counts[record['result']] += 1
            done = sum(self.counts.values())
            if done % 100 == 0:
                print('  {} decided, {:.0f} s, {}'.format(done, time.monotonic() - self.begin, dict(self.counts)), flush=True)

    def execute(self, mutations):
        first_time = get_processor_time(self.arguments.job)
        self.begin = time.monotonic()
        self.counts = collections.Counter()
        if len(self.sources) > 1:
            self.check_headers(Worker(self, 'headers'))
        if self.arguments.alone:
            self.execute_alone(mutations)
            mutations = []
        for source in self.sources:
            selected = [mutation for mutation in mutations if mutation.file == source.name]
            if source.path.endswith('.h') and (os.path.basename(source.path) not in self.used_headers or source.name in self.left_out):
                continue
            if selected and not self.arguments.stop.is_set():
                self.execute_source(source, selected)
        for path in glob.glob(os.path.join(glob.escape(self.directory), '*', '')):
            shutil.rmtree(path, ignore_errors=True)
        done = sum(self.counts.values())
        seconds = time.monotonic() - self.begin
        print('{}: {} mutations in {:.0f} s ({:.2f} s for one), {}, processor time {:.0f} s'.format(
            self.sources[0].name, done, seconds, seconds / max(done, 1), dict(self.counts), get_processor_time(self.arguments.job) - first_time), flush=True)

    def execute_source(self, source, mutations):
        begin = time.monotonic()
        jobs = self.arguments.jobs
        instrumenter = Instrumenter(source)
        ordered = instrumenter.arrange(mutations)

        # The program with the conditions and the one with the recording
        left_out = set()
        levels = collections.Counter()
        worker = Worker(self, 'conditions')
        recorder = Worker(self, 'recording')
        everything = ordered + [mutation for mutation in mutations if mutation.key not in {other.key for other in ordered}]

        source.unit_of_number = {number: source.get_unit(mutation.begin).first for number, mutation in enumerate(everything)}

        builds = [lambda: worker.build_conditions(source, lambda: instrumenter.get_run_text(ordered, left_out), left_out.update),
                  lambda: recorder.build_conditions(source, lambda: Instrumenter.get_record_text(copy.copy(instrumenter), everything, levels), levels.update)]
        self.share(lambda build: build(), builds, min(jobs, 2))
        built = time.monotonic()

        runners = [worker.get_runner(index) for index in range(jobs)]
        self.measure(runners)
        reached, different = self.record(recorder, len(everything))
        recorded = time.monotonic()
        print('{}: {} mutations, {} of them in one program, the tests take {:.0f} s; {:.0f} s for the programs, {:.0f} s for the recording'.format(
            source.name, len(mutations), len(ordered) - len(left_out), sum(self.times.values()), built - begin, recorded - built), flush=True)

        pending = collections.deque()
        others = []
        for number, mutation in enumerate(everything):
            candidate = Candidate(mutation, {item: 0 for item in self.times} if levels[number] >= 3 else different[number])
            candidate.reached = reached.get(number, set())
            if not candidate.functions:
                candidate.reason = 'no difference' if number in reached else 'not reached'
            if number >= len(ordered) or number in left_out:
                # Can it be compiled at all?
                others.append(candidate)
            elif candidate.reason:
                self.save_survivor(candidate)
            else:
                pending.append((candidate, number))
        random.Random(self.arguments.seed).shuffle(pending)

        def work(runner):
            while not self.arguments.stop.is_set():
                try:
                    candidate, number = pending.popleft()
                except IndexError:
                    return
                if not runner.execute_condition(candidate, number):
                    others.append(candidate)
                self.check_time()

        self.share(work, runners, jobs)
        self.execute_others(source, others)

    def save_survivor(self, candidate):
        self.save(candidate.mutation, candidate.get_survivor(), candidate.seconds)

    def check_time(self):
        if time.monotonic() > self.arguments.end:
            self.arguments.stop.set()

    def record(self, recorder, count):
        """Runs each function of the tests alone. Returns {number: {(program, function)}} and {number: {(program, function): how often was the value different}}."""
        reached = collections.defaultdict(set)
        different = collections.defaultdict(dict)
        runners = queue.Queue()
        for index in range(self.arguments.jobs):
            runners.put(recorder.get_runner(index))

        def run_part(item):
            """Returns {number: how often was the value different}, None = nothing is known"""
            runner = runners.get()
            try:
                path = os.path.join(runner.directory, 'record')
                for old in glob.glob(glob.escape(path) + '.*'):
                    os.remove(old)
                runner.environment['PDF4QT_MUTATION_RECORD'] = path
                limit = SLACK_SECONDS + RECORD_FACTOR * self.get_program(item[0]).get_longest(item[1])
                result, _, message = runner.run_functions(item[0], [item[1]], (limit, {item[1]: limit}))
                files = glob.glob(glob.escape(path) + '.*')
                if result != 'passed' or not files:
                    print('{}.{} cannot be recorded: {} {}'.format(item[0], item[1], result, message[:200]), flush=True)
                    return None
                values = {}
                for name in files:
                    with open(name, encoding='ascii') as file:
                        for line in file:
                            number, _, differences = (int(value) for value in line.split())
                            values[number] = max(differences, values.get(number, 0))
                return values
            finally:
                runners.put(runner)

        def run_all(items):
            for item, values in zip(items, self.share(run_part, items, self.arguments.jobs)):
                if values is None and item[1] != get_function(item[1]):
                    united.add((item[0], get_function(item[1])))
                recorded[item] = values

        recorded = {}
        united = set()                  # The rows of these functions do not run alone
        run_all(sorted(((program.name, part) for program in self.programs for function in list(program.times) for part in program.divide(function)),
                       key=lambda item: self.get_program(item[0]).times[item[1]], reverse=True))
        for name, function in united:
            self.get_program(name).unite(function)
            recorded = {item: values for item, values in recorded.items() if (item[0], get_function(item[1])) != (name, function)}
        run_all(sorted(united))
        self.times = {(program.name, function): seconds for program in self.programs for function, seconds in program.times.items()}
        for item, values in recorded.items():
            # Nothing is known about a function: it is run for all of them
            for number, differences in (dict.fromkeys(range(count), 1) if values is None else values).items():
                reached[number].add(item)
                if differences:
                    different[number][item] = differences
        return reached, different

    def execute_others(self, source, candidates):
        """The mutations, which cannot be a condition: a copy of the function, or a program of their own"""
        if not candidates or self.arguments.stop.is_set():
            return
        workers = queue.Queue()
        for index in range(min(self.arguments.jobs, len(candidates))):
            workers.put(Worker(self, 'other{}'.format(index)))

        def check(candidate):
            worker = workers.get()
            try:
                return worker.is_broken(candidate)
            finally:
                workers.put(worker)

        # Most of those, which do not fit into the common program, cannot be compiled at all
        broken = self.share(check, candidates, self.arguments.jobs)
        candidates = [candidate for candidate, is_broken in zip(candidates, broken) if not is_broken]
        for candidate in candidates:
            if candidate.reason:
                self.save_survivor(candidate)
        candidates = [candidate for candidate in candidates if not candidate.reason]
        switched = [candidate for candidate in candidates if source.get_switched(candidate.mutation)]
        # Each program is run by one worker
        count = max((len(switched) + LARGEST_BUILD - 1) // LARGEST_BUILD, min(len(switched), self.arguments.jobs))
        work = collections.deque([switched[index::count] for index in range(count)])
        used = {id(candidate) for candidate in switched}
        work.extend([candidate] for candidate in candidates if id(candidate) not in used)
        print('{}: {} mutations have {} programs of their own'.format(source.name, len(candidates), len(work)), flush=True)

        def run_worker(worker):
            while not self.arguments.stop.is_set():
                try:
                    group = work.popleft()
                except IndexError:
                    return
                if len(group) > 1:
                    worker.execute_switched(group)
                else:
                    worker.execute_alone(group[0])
                self.check_time()

        self.share(run_worker, list(workers.queue), self.arguments.jobs)

    def execute_alone(self, mutations):
        """The old way: a program for each mutation, all the tests. It is slow, but it depends on nothing else."""
        worker = Worker(self, 'original')
        worker.compile_original()
        worker.linked = set()
        worker.users_of_header = []
        for program in self.programs:
            if not worker.link_program(program.name):
                fail('{} cannot be linked:\n{}'.format(program.name, worker.error))
        self.measure([worker.get_runner(index) for index in range(self.arguments.jobs)])
        work = collections.deque(mutation for mutation in mutations if not mutation.file.endswith('.h') or
                                 os.path.basename(mutation.file) in self.used_headers and mutation.file not in self.left_out)

        def run_worker(index):
            worker = Worker(self, 'alone{}'.format(index))
            while not self.arguments.stop.is_set():
                try:
                    mutation = work.popleft()
                except IndexError:
                    return
                worker.execute_alone(self.get_alone(mutation))
                self.check_time()

        self.share(run_worker, range(self.arguments.jobs), self.arguments.jobs)

    def get_alone(self, mutation):
        """All the functions. When the mutation has survived already with the same tests: those that found another value, or that reach it."""
        record = self.arguments.results.get(mutation.key) or {}
        reached = record.get('reached', []) if record.get('result') == 'survived' and record.get('tests') == self.tests else []
        names = {name[:-1] for name in reached if name.endswith('*')} or set(reached)
        candidate = Candidate(mutation, {item: 0 for item in self.times if not names or '.'.join(item) in names})
        candidate.reached = {tuple(name.rstrip('*').split('.')) for name in reached}
        return candidate

    def check_headers(self, worker):
        """Is a changed copy of a header really used by the source?"""
        self.used_headers = set()
        for source in self.sources[1:]:
            header = os.path.basename(source.path)
            path = os.path.join(worker.sources, header)
            worker.write([])
            with open(path, 'w', encoding='utf-8') as file:
                file.write('#error mutation_run\n')
            is_used = worker.compile(self.builds[0], header) is None
            with open(path, 'w', encoding='utf-8', newline='') as file:
                file.write(source.text.replace('\n', source.newline))
            if is_used and worker.compile(self.builds[0], header) is None:
                fail('the source without a change cannot be compiled:\n' + worker.error)
            os.remove(path)
            if is_used:
                self.used_headers.add(header)
            else:
                print('{}: {} is hidden by another header, it is not mutated'.format(self.sources[0].name, header))


def read_results(path):
    """The last result of each mutation"""
    results = {}
    if os.path.isfile(path):
        with open(path, encoding='utf-8') as file:
            for line in file:
                try:
                    record = json.loads(line)
                    results[record['key']] = record
                except ValueError:
                    pass                # A line cut by the end of the run
    return results


def is_old(record, function, tests):
    """Is a result of another function, or a survivor of other tests? A mutation, which was killed, stays so with more tests."""
    return record.get('function') != function or record['result'] in ('survived', 'quick') and record.get('tests') != tests


def needs_run(record, function, tests, is_known, repeated):
    """Has a mutation with this last result (None = no one) to be run? The last argument is the option --repeat."""
    if record is None:
        # One judged before (mutation_known.txt) would take a long time to pass all the tests again: only by --repeat known
        return 'known' in repeated if is_known else not repeated
    if repeated:
        states = {record['result'], 'grouped' if record.get('group') else ''}
        return record['key'] in repeated or 'known' in repeated and is_known and record['result'] == 'survived' or 'quick' in states or bool(states & set(repeated)) and not is_known
    return record['result'] == 'quick' or record.get('function') != function or not is_known and is_old(record, function, tests)


def get_share(items, share, seed):
    """The keys of one of so many of the items (key, name of the function or nothing), at least one of each function"""
    numbers = {key: int(hashlib.sha256('{}:{}'.format(seed, key).encode()).hexdigest()[:12], 16) for key, _ in items}
    chosen = {key for key, number in numbers.items() if number % share == 0}
    functions = collections.defaultdict(list)
    for key, function in items:
        if function:
            functions[function].append(key)
    for keys in functions.values():
        if not chosen.intersection(keys):
            chosen.add(min(keys, key=lambda key: (numbers[key] // share, key)))
    return chosen


def read_known(path):
    known = {}
    if os.path.isfile(path):
        with open(path, encoding='utf-8') as file:
            for line in file:
                match = re.match(r'([\da-f]{12})\s+(.*)', line.rstrip())
                if match:
                    known[match.group(1)] = match.group(2)
    return known


def get_changed_lines(tree, commit, name):
    process = run_process(['git', '-C', tree.source, 'diff', '--unified=0', commit, '--', name], stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, check=True)
    lines = set()
    for match in re.finditer(r'^@@ -\S+ \+(\d+)(?:,(\d+))? @@', process.stdout.decode(errors='replace'), re.MULTILINE):
        lines.update(range(int(match.group(1)), int(match.group(1)) + int(match.group(2) or 1)))
    return lines


def get_function_lines(source, names):
    """Lines of the definitions of the member functions, which begin and end at the first column"""
    lines = set()
    for name in names:
        begins = [index for index, line in enumerate(source.lines) if re.match(r'[A-Za-z].*::{}\('.format(re.escape(name)), line) and not line.rstrip().endswith(';')]
        if not begins:
            fail('no function {} in {}'.format(name, source.name))
        for begin in begins:
            end = next(index for index in range(begin, len(source.lines)) if source.lines[index].rstrip() == '}')
            lines.update(range(begin + 1, end + 2))
    return lines


def print_report(sources, selected, results, known, tests):
    print('{:<58}{:>8}{:>8}{:>8}{:>9}{:>9}{:>9}{:>8}{:>11}{:>8}'.format('source', 'places', 'broken', 'same', 'counted', 'killed', 'timeout', 'known', 'not asked', 'open'))
    survivors = []
    old = 0
    for source in sources:
        records = [(mutation, results.get(mutation.key)) for mutation in selected[source.name]]
        valid = [(mutation, record) for mutation, record in records if record and
                 not needs_run(record, source.get_unit(mutation.begin).fingerprint, tests[source.name], mutation.key in known, ())]
        old += sum(1 for _, record in records if record and record['result'] != 'quick') - len(valid)
        counts = collections.Counter(record['result'] for _, record in valid)
        alive = [(mutation, record) for mutation, record in valid if record['result'] == 'survived']
        judged = sum(mutation.key in known for mutation, _ in alive)
        not_asked = sum(record is None and mutation.key in known for mutation, record in records)
        counted = counts['killed'] + counts['timeout'] + counts['survived']
        print('{:<58}{:>8}{:>8}{:>8}{:>9}{:>9}{:>9}{:>8}{:>11}{:>8}'.format(source.name, len(records), counts['broken'], counts['equivalent'], counted, counts['killed'], counts['timeout'], judged, not_asked, len(alive) - judged))
        survivors += [(source, mutation) for mutation, _ in alive if mutation.key not in known]
    unfinished = sum(1 for source in sources for mutation in selected[source.name] if mutation.key in results and results[mutation.key]['result'] == 'quick')
    if old:
        print('{} results are not counted, because the function is another one now, or they survived other tests; the next run repeats them'.format(old))
    if unfinished:
        print('{} mutations have passed only the quick functions, the next run goes on with them'.format(unfinished))
    def get_reason(mutation):
        return results[mutation.key].get('reason', '')

    for source, mutation in sorted(survivors, key=lambda item: (get_reason(item[1]) != 'not reached', item[1].file, item[1].line, item[1].begin)):
        print('{} {}:{}: {}{}: {}\n             {}'.format(mutation.key, mutation.file, mutation.line, get_reason(mutation) + ', ' if get_reason(mutation) else '', mutation.rule, source.describe(mutation), source.lines[mutation.line - 1].strip()[:170]))


SELF_TEST_SOURCE = """
template<typename Function>
void Grid::visit(const Function& function) const
{
    for (int i = 0; i < m_count; ++i)
    {
        function(i + 1);
    }
}

class Table
{
public:
    explicit Table(int size) : m_size(size)
    {
        m_size += 2;
    }
    template<typename Value>
    explicit Table(const Value& value, int factor)
    {
        m_size = value.size() * factor;
    }
protected:
    virtual void add(int value)
    {
        m_size += value * 3;
    }
    int m_first = 7;
    static constexpr int LIMIT = 16;
};

int Grid::getSize() const
{
    if (m_count > 10)
    {
        return 10;
    }
    return m_count;
}

const char* Grid::getName() const
{
    switch (m_count)
    {
        default:
            return nullptr;
    }
}
"""


SELF_TEST_PROGRAM = """
#include <cmath>
#include <cstdio>
#include <cstring>
#include <functional>
#include <string>
#include <utility>
#include <vector>

struct Point
{
    double x() const { return m_x; }
    double y() const { return m_y; }
    double m_x = 1.5;
    double m_y = -2.0;
};

static int s_calls = 0;

int next()
{
    return ++s_calls;
}

class Base
{
public:
    explicit Base(int value, const std::string& name = std::string()) : m_value(value * 2), m_name(name) { m_value += 1; }
    virtual ~Base() { std::printf("end %d;", m_value); }
    int getValue() const { return m_value; }
protected:
    int m_value = 7;
    int m_limit = 3;
    std::string m_name;
};

template<typename Function>
void visit(const std::vector<int>& items, const Function& function)
{
    for (size_t i = 0; i < items.size(); ++i)
    {
        function(items[i] + 1);
    }
}

const char* getName(int value)
{
    switch (value)
    {
        case 1:
            return "one";
        case 2:
        {
            break;
        }
        default:
            return "more";
    }
    return "two";
}

int getLast(const std::vector<int>* items)
{
    // The other value of the first operand would read a null pointer
    if (items && !items->empty() && items->size() < 3)
    {
        return items->back();
    }
    return -1;
}

// Both functions of the tests reach it; the comparison differs only for the number 5 in the second one
int limit(int value)
{
    return value < 5 ? value : value * 10;
}

void testLimit()
{
    std::printf("%d %d %d", limit(1), limit(4), limit(9));
}

void testEdge()
{
    std::printf("%d", limit(5));
}

int getUnused(int value)
{
    return value > 3 ? value + 1 : value;
}

void testCalls()
{
    // The function has a side effect: it must not be called once more
    if (next() < 2)
    {
        std::printf("first;");
    }
    const int tens = next() * 10;       // The order of two calls in one expression is not specified
    const int third = tens + next();
    const bool isLast = next() > third && third < s_calls;
    std::printf("%d %d %d", third, s_calls, int(isLast));
    for (const int value : { 7, 8 })
    {
        std::printf(";%d", value);
    }
}

void testNumbers()
{
    const Point point;
    const double sum = point.x() + point.y() * 2.0;
    const std::pair<int, double> pair(4, 0.25);
    const auto first = pair.first;
    float zero = 0.0f;
    zero = zero * -1.0f;
    std::printf("%g %d %g %d;", sum, first, pair.second * first, int(std::signbit(zero)));
    double maximum = std::max(sum, 0.5);
    maximum -= 0.25;
    maximum *= first > 3 && sum < 0.0 ? 2.0 : 3.0;
    int values[] = { 3, 1, 2 };
    int count = 0;
    while (count < 3 && values[count] != 2)
    {
        ++count;
    }
    const int divisor = values[0] - 1;
    std::printf("%g %d %d %d", maximum, count, 7 / divisor, 7 % divisor);
}

void testObjects()
{
    Base base(3, "name");
    const std::vector<int> items = { 4, base.getValue(), 6 };
    std::vector<int> others;
    std::vector<int> zeros(3, 0);
    zeros.front() = 1;
    int& zero = zeros[1];
    zero = 2;
    for (const int value : zeros)
    {
        std::printf("%d,", value);
    }
    visit(items, [&others](int item)
    {
        if (item % 2 == 1)
        {
            others.push_back(item);
        }
    });
    const std::function<int(int)> half = [](int value) { return value / 2; };
    std::printf("%d %d %d;", int(others.size()), half(others.back()), getLast(&others));
    std::printf("%d %d %s %s %s;", getLast(nullptr), getLast(&items), getName(1), getName(2), getName(3));
}

int main(int argc, char** argv)
{
    const std::string name = argc > 1 ? argv[1] : "";
    const std::pair<const char*, void (*)()> tests[] = { { "testLimit", testLimit }, { "testEdge", testEdge }, { "testCalls", testCalls }, { "testNumbers", testNumbers }, { "testObjects", testObjects } };
    for (const auto& test : tests)
    {
        if (name == test.first)
        {
            test.second();
        }
    }
    std::fflush(stdout);
    return 0;
}
"""


def test_programs(tree_path, check):
    """Each mutation of a small program as a condition and in a program of its own gives the same output. The recording knows each difference."""
    environment = get_compiler_environment(Tree.read_cache(tree_path))
    tests = ('testLimit', 'testEdge', 'testCalls', 'testNumbers', 'testObjects')
    source = Source('program.cpp', None, SELF_TEST_PROGRAM)
    instrumenter = Instrumenter(source)
    end = source.text.index('int main(')
    mutations = [mutation for mutation in source.get_mutations() if mutation.end <= end]
    ordered = instrumenter.arrange(mutations)
    source.unit_of_number = {number: source.get_unit(mutation.begin).first for number, mutation in enumerate(ordered)}
    check('mutations that are conditions', len(ordered) >= 0.95 * len(mutations), True)

    with tempfile.TemporaryDirectory() as directory:
        def build(name, text):
            with open(os.path.join(directory, name + '.cpp'), 'w', encoding='utf-8', newline='') as file:
                file.write(text)
            process = run_process('cl /nologo /std:c++20 /Zc:__cplusplus /O2 /EHsc /W3 {0}.cpp /Fe{0}.exe /Fo{0}.obj'.format(name), cwd=directory, env=environment, shell=True,
                                     stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, check=False)
            return process.returncode == 0, process.stdout.decode(errors='replace')

        def run(name, test, **variables):
            try:
                process = run_process([os.path.join(directory, name + '.exe'), test], cwd=directory, env={**environment, **variables}, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE,
                                         stderr=subprocess.DEVNULL, timeout=10, check=False)
            except subprocess.TimeoutExpired:
                return 'timeout'
            return process.stdout.decode(errors='replace') if process.returncode == 0 else 'exit code'

        def build_all(name, get_text, leave_out):
            while True:
                text, lines, origins = get_text()
                is_built, error = build(name, text)
                numbers = set() if is_built else get_wrong_numbers(error, name + '.cpp', source, lines, origins)
                if not numbers:
                    check('the program of the ' + name, error if not is_built else '', '')
                    return is_built
                leave_out(numbers)

        is_built, error = build('original', source.text)
        check('the original program', '' if is_built else error, '')
        if not is_built:
            return

        with concurrent.futures.ThreadPoolExecutor(3) as executor:
            alone = [is_built for is_built, _ in executor.map(lambda item: build('alone{}'.format(item[0]), source.apply([item[1]])), enumerate(ordered))]
        left_out = set()
        levels = collections.Counter()
        if not build_all('conditions', lambda: instrumenter.get_run_text(ordered, left_out), left_out.update):
            return
        if not build_all('recording', lambda: copy.copy(instrumenter).get_record_text(ordered, levels), levels.update):
            return
        # The other type of the variable would be the type of both, and it is used in the line after it
        check('left out of the common program, but not wrong', [source.describe(ordered[number]) for number in sorted(left_out) if alone[number]], ['first -> second'])
        check('mutations with less than a comparison', [source.describe(ordered[number]) for number in sorted(levels) if alone[number]], [])

        reached = collections.defaultdict(set)
        different = collections.defaultdict(set)
        original = {}
        check('all are recorded', [source.describe(ordered[number]) for number in levels if levels[number] >= 3 and alone[number]], [])
        for test in tests:
            original[test] = run('original', test)
            check('the conditions, all off: ' + test, run('conditions', test), original[test])
            path = os.path.join(directory, 'record')
            check('the recording: ' + test, run('recording', test, PDF4QT_MUTATION_RECORD=path), original[test])
            for name in glob.glob(glob.escape(path) + '.*'):
                with open(name, encoding='ascii') as file:
                    for line in file:
                        number, _, differences = (int(value) for value in line.split())
                        reached[number].add(test)
                        if differences:
                            different[number].add(test)
                os.remove(name)

        killed = 0
        # An index out of the range reads any value
        compared = [(number, test) for number, mutation in enumerate(ordered) if alone[number] and number not in left_out and
                    (source.get_unit(mutation.begin).name, source.describe(mutation)) != ('visit', '< -> <=') for test in tests]
        with concurrent.futures.ThreadPoolExecutor(3) as executor:
            outputs = list(executor.map(lambda item: (run('alone{}'.format(item[0]), item[1]), run('conditions', item[1], PDF4QT_MUTATION=str(item[0]))), compared))
        for (number, test), (expected, output) in zip(compared, outputs):
            mutation = ordered[number]
            name = '{}: {}: {}'.format(mutation.line, source.describe(mutation), test)
            check(name, output, expected)
            killed += expected != original[test]
            if expected != original[test]:
                # What a test finds, has to be recorded as another value
                check(name + ' is different', test in different[number], True)
        check('differences', killed > 100, True)

        def get_tests(unit, change, values):
            number = next(number for number, mutation in enumerate(ordered) if (source.get_unit(mutation.begin).name, source.describe(mutation)) == (unit, change))
            return sorted(values[number])

        check('only one test is different', get_tests('limit', '< -> <=', different), ['testEdge'])
        check('both tests reach it', get_tests('limit', '< -> <=', reached), ['testEdge', 'testLimit'])
        check('not reached', get_tests('getUnused', '> -> >=', reached), [])
        check('a side effect', get_tests('testCalls', '< -> <=', reached), ['testCalls'])
        check('a null pointer', get_tests('getLast', 'items -> true', different), ['testObjects'])


def self_test(tree):
    """The parts, which need no compiler: which results are repeated, the copies of the functions, the keys (CTest MutationRunSelfTest)"""
    errors = []

    def check(name, value, expected):
        if value != expected:
            errors.append('{}: {!r}, expected {!r}'.format(name, value, expected))

    # A survivor is a result of the tests of its time: with other tests it is asked again. The first column is the last result, the others say, whether
    # it is run again by the usual run and by --repeat survived.
    def get_record(result, function='f', tests='t', **other):
        return {'key': 'k', 'result': result, 'function': function, 'tests': tests, **other}

    old = get_record('survived')
    del old['tests']
    table = [('no result', None, False, True, False), ('killed', get_record('killed'), False, False, False), ('killed by other tests', get_record('killed', tests='u'), False, False, False),
             ('survived', get_record('survived'), False, False, True), ('survived other tests', get_record('survived', tests='u'), False, True, True),
             ('survived without a note about the tests', old, False, True, True), ('judged', get_record('survived'), True, False, False),
             ('judged with other tests', get_record('survived', tests='u'), True, False, False), ('judged in another function', get_record('survived', function='g'), True, True, False),
             ('killed in another function', get_record('killed', function='g'), False, True, False), ('broken', get_record('broken', tests='u'), False, False, False),
             ('quick', get_record('quick'), False, True, True), ('quick and judged', get_record('quick'), True, True, True),
             ('judged without a result', None, True, False, False)]
    for name, record, is_known, usual, repeated in table:
        check(name, needs_run(record, 'f', 't', is_known, []), usual)
        check(name + ', repeated', needs_run(record, 'f', 't', is_known, ['survived']), repeated)
    for name, record, expected in (('survived', get_record('survived'), False), ('survived other tests', get_record('survived', tests='u'), True), ('killed by other tests', get_record('killed', tests='u'), False),
                                   ('killed in another function', get_record('killed', function='g'), True)):
        check('old: ' + name, is_old(record, 'f', 't'), expected)
    check('known, without a result', needs_run(None, 'f', 't', True, ['known']), True)
    check('known', (needs_run(get_record('survived'), 'f', 't', True, ['known']), needs_run(get_record('survived'), 'f', 't', False, ['known'])), (True, False))
    check('a key', needs_run(get_record('survived'), 'f', 't', True, ['k']), True)
    check('grouped', needs_run(get_record('survived', group=3), 'f', 't', False, ['grouped']), True)
    check('not grouped', needs_run(get_record('survived'), 'f', 't', False, ['grouped']), False)

    # A share does not depend on the order, the keys of a larger one contain it, and each function has a mutation
    items = [('{:012x}'.format(37 * index), 'f{}'.format(index // 100) if index < 1000 else 'g{}'.format(index) if index < 1003 else '') for index in range(4000)]
    share = get_share(items, 4, 5)
    check('a share', 850 < len(share) < 1150, True)
    check('the order', get_share(items[::-1], 4, 5), share)
    check('a part of a share', get_share(items, 8, 5) - {key for key, function in items if function.startswith('g')} <= share, True)
    check('another seed', get_share(items, 4, 6) == share, False)
    check('each function', {function for key, function in items if key in share} >= {function for _, function in items if function}, True)

    source = Source('test.cpp', None, SELF_TEST_SOURCE)
    mutations = source.get_mutations()
    by_text = {(source.get_unit(mutation.begin).name, source.describe(mutation)): mutation for mutation in mutations}

    # The end of a copy: what has no value returns, the others must not come to the end
    for name, change, ending in (('visit', 'i < m_count -> false', 'return;'), ('Table', '+= -> -=', 'return;'), ('Table', '* -> /', 'return;'), ('add', '* -> /', 'return;'), ('getSize', 'm_count > 10 -> false', '_Exit')):
        text, places = source.apply_switched([by_text[(name, change)]])
        first, last = places[0]
        check('copy of ' + name, ending in text.split('\n')[last - 3], True)
        check('one copy of ' + name, text.count('isMutationOn(0)'), 1)
    check('value of a member', 'isMutationOn(0) ? (8)' in source.apply_switched([by_text[('m_first', '7 -> 8')]])[0], True)
    check('constant', source.get_switched(by_text[('LIMIT', '16 -> 17')]), None)
    check('the only return', source.get_switched(by_text[('getName', 'return nullptr -> (nothing)')]), None)
    check('a return before another one', source.get_switched(by_text[('getSize', 'return 10 -> (nothing)')]) is not None, True)

    # A list assigned to a member of a pointer is no block, the body of a lambda with its type is one
    lists = Source('list.cpp', None, 'void set(Space* space)\n{\n    space->items = { get(4), get(5) };\n    space->call([](int value) -> int { return value + 6; });\n}\n')
    instrumenter = Instrumenter(lists)
    places = {lists.describe(mutation): instrumenter.get_place(mutation) for mutation in lists.get_mutations() if mutation.rule == 'constant'}
    check('places in a list and in a lambda', [lists.text[slice(*instrumenter.get_offsets(*places[change][:2]))] for change in ('5 -> 6', '6 -> 7')], ['space->items = { get(4), get(5) }', 'value + 6'])

    # A change of one function: only its fingerprint is another one, the keys of the others stay, also when it has the same line as they
    prints = {(unit.name, unit.fingerprint) for unit in (source.get_unit(mutation.begin) for mutation in mutations)}
    for name, before, after, changed_keys in (('getSize', 'm_count > 10', 'm_count > 11 || !m_count', {'getSize'}), ('visit', 'function(i + 1);', 'function(i + 1);\n        m_size += 2;', set())):
        other = Source('test.cpp', None, SELF_TEST_SOURCE.replace(before, after))
        others = other.get_mutations()
        check('changed function', {unit.name for unit in (other.get_unit(mutation.begin) for mutation in others) if (unit.name, unit.fingerprint) not in prints}, {name})
        keys = {(other.get_unit(mutation.begin).name, mutation.key) for mutation in others}
        check('changed keys', {unit.name for unit, key in ((source.get_unit(mutation.begin), mutation.key) for mutation in mutations) if (unit.name, key) not in keys}, changed_keys)
    check('unique keys', len({mutation.key for mutation in mutations}), len(mutations))

    # The rows of a long function are divided, each is in one part
    program = TestProgram('Tests', [])
    texts = ['<TestFunction name="{}">{}<Duration msecs="{}"/></TestFunction>'.format(name, ''.join('<Incident type="pass"><DataTag><![CDATA[{}]]></DataTag></Incident>'.format(row) for row in rows), time)
             for name, rows, time in (('initTestCase', [], 9000), ('longOne', ['a', 'b:c', 'd e'], 3000), ('quickOne', ['a', 'b'], 10), ('longWithoutRows', [], 5000), ('sign', ['\u00e1', 'b'], 5000))]
    program.set_times('\n'.join(texts))
    check('functions', sorted(program.times), ['longOne', 'longWithoutRows', 'quickOne', 'sign'])
    check('parts', [part for function in sorted(program.times) for part in program.divide(function)], ['longOne#0', 'longOne#1', 'longOne#2', 'longWithoutRows', 'quickOne', 'sign'])
    check('arguments', [argument for _, argument in program.get_arguments(['quickOne', 'longOne#1', 'longWithoutRows', 'longOne#0'])], ['quickOne', 'longOne:b:c', 'longWithoutRows', 'longOne:a'])
    check('time of a part', (program.times['longOne#1'], program.get_longest('longOne#1')), (1.0, 3.0))
    program.unite('longOne')
    check('united', (program.times['longOne'], sorted(program.times)), (3.0, ['longOne', 'longWithoutRows', 'quickOne', 'sign']))
    if tree:
        test_programs(tree, check)
    for error in errors:
        print('mutation_run.py: ' + error, file=sys.stderr)
    print('mutation_run.py: self-test {}'.format('failed' if errors else 'passed'))
    return 1 if errors else 0


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('sources', nargs='*')
    parser.add_argument('--tree')
    parser.add_argument('--tests')
    parser.add_argument('--out')
    parser.add_argument('--jobs', type=int, default=8)
    parser.add_argument('--sample', type=int)
    parser.add_argument('--share', type=int)
    parser.add_argument('--seed', type=int, default=1)
    parser.add_argument('--base')
    parser.add_argument('--lines')
    parser.add_argument('--functions')
    parser.add_argument('--rules')
    parser.add_argument('--repeat')
    parser.add_argument('--list', action='store_true')
    parser.add_argument('--report', action='store_true')
    parser.add_argument('--minutes', type=float)
    parser.add_argument('--alone', action='store_true')
    parser.add_argument('--users', type=int, default=LARGEST_USERS)
    parser.add_argument('--self-test', action='store_true')
    arguments = parser.parse_args()
    if arguments.self_test:
        return self_test(arguments.tree or os.environ.get('PDF4QT_MUTATION_RUN_TREE'))
    if not arguments.tree or not arguments.sources:
        parser.error('--tree and a source are needed')
    if os.name != 'nt':
        fail('only a tree of MSVC on Windows is supported')

    tree = Tree(arguments.tree)
    out = os.path.abspath(arguments.out or os.path.join(tree.path, 'mutation'))
    os.makedirs(out, exist_ok=True)
    results = read_results(os.path.join(out, 'results.jsonl'))
    known = read_known(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'mutation_known.txt'))
    rules = arguments.rules.split(',') if arguments.rules else RULES
    if any(rule not in RULES for rule in rules):
        fail('the rules are ' + ', '.join(RULES))
    arguments.results = results
    arguments.stop = threading.Event()
    arguments.end = time.monotonic() + (arguments.minutes * 60.0 if arguments.minutes else 1e9)
    job = None
    all_sources = []
    all_selected = {}
    all_tests = {}
    for name in arguments.sources:
        path = os.path.normpath(os.path.join(tree.source, name))
        stem = os.path.splitext(os.path.basename(path))[0]
        if not os.path.isfile(path) or not path.endswith('.cpp'):
            fail('no source: ' + name)
        tests = arguments.tests or TESTS.get(stem)
        if not tests:
            fail('no tests of {} are known, use --tests'.format(name))
        programs = {}
        for item in tests.split(','):
            program, _, function = item.partition(':')
            programs.setdefault(program, TestProgram(program, []))
            if function:
                programs[program].left_out.append(function)
        built = {program for program in programs if os.path.isfile(os.path.join(tree.binaries, program + '.exe'))}
        if len(built) < len(programs):
            print('{}: not in the tree: {}'.format(name, ', '.join(program for program in programs if program not in built)))
            if arguments.tests or not built:
                fail('build the tests first')
            programs = {program: value for program, value in programs.items() if program in built}
        run = Run(tree, path, list(programs.values()), out, arguments)
        selected = []
        for source in run.sources:
            mutations = [mutation for mutation in source.get_mutations() if mutation.rule in rules]
            if arguments.base:
                lines = get_changed_lines(tree, arguments.base, source.name)
                mutations = [mutation for mutation in mutations if mutation.line in lines]
            if arguments.lines:
                first, last = (int(value) for value in arguments.lines.split('-'))
                mutations = [mutation for mutation in mutations if first <= mutation.line <= last and source is run.sources[0]]
            if arguments.functions:
                names = arguments.functions.split(',')
                left_out = get_function_lines(source, [name[1:] for name in names if name.startswith('-')]) if source is run.sources[0] else ()
                names = [name for name in names if not name.startswith('-')]
                lines = get_function_lines(source, names) if source is run.sources[0] else ()
                mutations = [mutation for mutation in mutations if mutation.line not in left_out and (mutation.line in lines or not names)]
            selected += mutations
        if arguments.share:
            texts = {source.name: source for source in run.sources}
            left = [mutation for mutation in selected if mutation.key not in known]
            chosen = get_share([(mutation.key, texts[mutation.file].get_function_name(mutation.begin)) for mutation in left], arguments.share, arguments.seed)
            print('{}: a share of 1/{} with the seed {}: {} of {} places, {} judged before are left out'.format(name, arguments.share, arguments.seed, len(chosen), len(left), len(selected) - len(left)))
            selected = [mutation for mutation in left if mutation.key in chosen]
        # A part of a random order is a sample, and the tests learn from all places of the source
        random.Random('{}{}'.format(arguments.seed, stem)).shuffle(selected)
        if arguments.sample:
            selected = selected[:arguments.sample]
        all_sources += run.sources
        for source in run.sources:
            all_selected[source.name] = [mutation for mutation in selected if mutation.file == source.name]
            all_tests[source.name] = run.tests
        if arguments.list:
            texts = {source.name: source for source in run.sources}
            for mutation in sorted(selected, key=lambda item: (item.file, item.line, item.begin)):
                print('{} {}:{}: {}: {}'.format(mutation.key, mutation.file, mutation.line, mutation.rule, texts[mutation.file].describe(mutation)))
            continue
        if arguments.report or arguments.stop.is_set():
            continue
        repeated = arguments.repeat.split(',') if arguments.repeat else []
        fingerprints = {mutation.key: run.get_source(mutation).get_unit(mutation.begin).fingerprint for mutation in selected}
        pending = [mutation for mutation in selected if needs_run(results.get(mutation.key), fingerprints[mutation.key], run.tests, mutation.key in known, repeated)]
        if not pending:
            continue
        if job is None:
            job = arguments.job = limit_processes()
        for record in results.values():
            if record.get('test') and record['file'] in all_selected:
                program, function = record['test'].split('.')
                bisect.insort(run.history.kills[record['file']], (record['line'], program, function))
        run.prepare()
        run.execute(pending)
        results = read_results(os.path.join(out, 'results.jsonl'))
    if not arguments.list:
        print_report(all_sources, all_selected, results, known, all_tests)
    return 0


if __name__ == '__main__':
    sys.exit(main())
