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

"""Coverage of source files by the tests: lines, branches and MC/DC (arch/checks.md, "Coverage").

Usage (only the standard library; run it with python -I, Windows and Linux):

    python -I UnitTests/coverage_report.py --tree <build dir> [options] <source> ...

    <source>         a path from the root of the repository, or a pattern (Pdf4QtGraphicsKernel/*.cpp); with "file@" before
                     it, the whole file is counted also with --base
    --tree DIR       a build tree of clang with PDF4QT_ENABLE_COVERAGE=ON
    --tests REGEX    the tests to run (the whole name of the program), default RENDERING_TESTS below
    --base COMMIT    count only the lines changed since the commit (the working files are compared), with the branches and
                     the decisions on them
    --jobs N         parallel processes (default 8)
    --no-run         use the profile of the last run, only the report is made again
    --keep NAME      functions of a source compiled more times, which are counted: the kernels of the set NAME (default
                     Scalar); the vectorized sets have the same source, and one set would hide the gaps of another one
    --out DIR        profiles, outputs of the tests and the profile coverage.profdata (default <tree>/coverage_runs)
    --summary        only the table, without the list of the gaps
    --timeout S      timeout of a process in seconds (default 1200)

Every test function is run in its own process with its own LLVM_PROFILE_FILE, the profiles are merged by llvm-profdata, and
llvm-cov exports the counters. A process started by a test writes its own profile; one that ends by abort() writes none.

A line is covered, when a region on it has run; a branch, when its condition has been true, and another one when it has
been false. MC/DC: every condition of a decision with two or more conditions has to change the result by itself. A
condition or a branch with a constant value is not counted. A function compiled more times (a template, the inline function of
a header) is covered, when one of its instances is.

The list of the gaps: "file:line: line", "file:line:column: branch never true|false: <condition>", "file:line: MC/DC of
the condition: <condition>". The exit code is 1, when a test failed or a tool ended with an error; a gap is no error.
"""

import argparse
import collections
import concurrent.futures
import fnmatch
import glob
import json
import os
import re
import shutil
import subprocess
import sys
import time

# The tests of the library Pdf4QtLibCore that draw pages or use the shared classes of the renderer
RENDERING_TESTS = ('UnitTestsGraphicsKernel(Access)?|UnitTestsPageDrawing|UnitTestsPainterUtils|UnitTestsBlendPaintEngine|UnitTestsColorsAndShadings|UnitTestsShadingGradient|UnitTestsRasterReference|'
                   'UnitTestsRaster(Clip|Coverage|DrawList|Resolver|Scene)|UnitTestsTileRenderer|UnitTestsCompositor|UnitTestsDefaultColorSpaces|UnitTestsPathBoolean|'
                   'UnitTestsTransparencyRenderer|UnitTestsContent(Processor|Rendering|Display|Helpers)|UnitTestsOutputPreview|'
                   'UnitTestsInkCoverage|UnitTestsDocumentToolRedact|UnitTestsColorProfiles|UnitTestsImageOptimizer|UnitTestsScannedPages')

KERNEL_SETS = ('Scalar', 'Default', 'Sse2', 'Avx2', 'Avx512', 'Neon')

# Kinds of the regions in the export of llvm-cov
REGION_CODE = 0
REGION_EXPANSION = 1
REGION_SKIPPED = 2
REGION_GAP = 3

IS_WINDOWS = os.name == 'nt'


def fail(message):
    print('coverage_report.py: ' + message, file=sys.stderr)
    sys.exit(1)


def read_cache(tree):
    """Variables of CMakeCache.txt"""
    path = os.path.join(tree, 'CMakeCache.txt')
    if not os.path.isfile(path):
        fail('no build tree: ' + tree)
    cache = {}
    with open(path, encoding='utf-8', errors='replace') as file:
        for line in file:
            match = re.match(r'([^#/:=][^:=]*):[A-Z]+=(.*)', line.rstrip('\r\n'))
            if match:
                cache[match.group(1)] = match.group(2)
    if cache.get('PDF4QT_ENABLE_COVERAGE', 'OFF').upper() not in ('ON', '1', 'TRUE', 'YES'):
        fail('the tree is not configured with PDF4QT_ENABLE_COVERAGE=ON')
    return cache


class Tree:
    """A build tree: its tests, libraries and tools"""

    def __init__(self, path):
        self.path = os.path.abspath(path)
        self.cache = read_cache(self.path)
        self.source = os.path.normpath(self.cache['CMAKE_HOME_DIRECTORY'])
        self.binaries = next((path for path in (os.path.join(self.path, 'usr', 'bin'), os.path.join(self.path, 'bin')) if os.path.isdir(path)), None)
        if not self.binaries:
            fail('the tree has no built program')

        prefixes = [prefix for prefix in self.cache.get('CMAKE_PREFIX_PATH', '').split(';') if prefix]
        qt = self.cache.get('Qt6_DIR')
        if qt:
            prefixes.append(os.path.join(qt, '..', '..', '..'))
        triplet = self.cache.get('VCPKG_TARGET_TRIPLET')
        if triplet and self.cache.get('VCPKG_INSTALLED_DIR'):
            prefixes.append(os.path.join(self.cache['VCPKG_INSTALLED_DIR'], triplet))
        self.path_directories = [self.binaries] + [os.path.normpath(os.path.join(prefix, 'bin')) for prefix in prefixes]

    def get_tool(self, name):
        directory = os.path.dirname(self.cache.get('CMAKE_CXX_COMPILER', ''))
        path = shutil.which(name, path=directory) or shutil.which(name)
        if not path:
            fail('{} is missing beside the compiler and in PATH'.format(name))
        return path

    def get_tests(self, expression):
        suffix = '.exe' if IS_WINDOWS else ''
        names = []
        for path in glob.glob(os.path.join(glob.escape(self.binaries), 'UnitTests*')):
            name = os.path.basename(path)
            if IS_WINDOWS != name.endswith('.exe') or os.path.islink(path):
                continue
            name = name[:len(name) - len(suffix)]
            if re.fullmatch(expression, name):
                names.append(name)
        return sorted(names)

    def get_test_path(self, name):
        return os.path.join(self.binaries, name + ('.exe' if IS_WINDOWS else ''))

    def get_libraries(self):
        """Libraries of PDF4QT, they hold the counted code"""
        if IS_WINDOWS:
            return sorted(glob.glob(os.path.join(glob.escape(self.binaries), 'Pdf4Qt*.dll')))
        paths = []
        for root, _, names in os.walk(self.path):
            paths += [os.path.join(root, name) for name in names if re.fullmatch(r'libPdf4Qt\w+\.so', name)]
        return sorted(paths)

    def get_environment(self):
        environment = dict(os.environ)
        environment['PATH'] = os.pathsep.join(self.path_directories + [environment.get('PATH', '')])
        environment.setdefault('QT_QPA_PLATFORM', 'offscreen')
        environment['PDF4QT_TEST_TIMEOUT_FACTOR'] = '3'
        environment.pop('PDF4QT_GRAPHICS_KERNEL', None)
        return environment


def run_function(tree, name, function, directory, timeout):
    """Runs a function of a test (or the whole test for None). Returns (item, seconds, description of the failure or None)"""
    item = name + ('.' + function if function else '')
    environment = tree.get_environment()
    environment['LLVM_PROFILE_FILE'] = os.path.join(directory, item + '-%p-%m.profraw')
    begin = time.monotonic()
    error = None
    with open(os.path.join(directory, item + '.txt'), 'wb') as output:
        try:
            process = subprocess.run([tree.get_test_path(name)] + ([function] if function else []), stdin=subprocess.DEVNULL, stdout=output, stderr=subprocess.STDOUT,
                                     cwd=directory, env=environment, timeout=timeout, check=False)
            if process.returncode != 0:
                error = 'exit code {}'.format(process.returncode)
        except subprocess.TimeoutExpired:
            error = 'timeout'
    return item, time.monotonic() - begin, error


def get_functions(tree, name, directory):
    """Test functions of a program"""
    environment = tree.get_environment()
    # The profile of the listing is not merged
    environment['LLVM_PROFILE_FILE'] = os.path.join(directory, 'listing', '%p-%m.profraw')
    process = subprocess.run([tree.get_test_path(name), '-functions'], stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                             cwd=directory, env=environment, timeout=300, check=False)
    functions = re.findall(r'^(\w+)\(\)\s*$', process.stdout.decode('utf-8', 'replace'), re.MULTILINE)
    if process.returncode != 0 or not functions:
        fail('{} does not list its functions (exit code {})'.format(name, process.returncode))
    return functions


def run_tests(tree, tests, directory, jobs, timeout):
    """Runs the tests and merges their profiles. Returns the number of the failures."""
    shutil.rmtree(directory, ignore_errors=True)
    os.makedirs(directory)
    begin = time.monotonic()
    failures = 0
    with concurrent.futures.ThreadPoolExecutor(jobs) as executor:
        listings = {name: executor.submit(get_functions, tree, name, directory) for name in tests}
        items = [executor.submit(run_function, tree, name, function, directory, timeout) for name in tests for function in listings[name].result()]
        results = [item.result() for item in items]
    for item, seconds, error in results:
        if error:
            failures += 1
            print('FAILED {}: {}, {}'.format(item, error, os.path.join(directory, item + '.txt')))
    slowest = max(results, key=lambda result: result[1])
    print('{} functions of {} tests in {:.0f} s, {} failed, the slowest one {} {:.0f} s'.format(len(results), len(tests), time.monotonic() - begin, failures, slowest[0], slowest[1]))

    # The command line of Windows is too short for the names
    list_path = os.path.join(directory, 'profiles.txt')
    profiles = glob.glob(os.path.join(glob.escape(directory), '*.profraw'))
    if not profiles:
        fail('no profile has been written')
    with open(list_path, 'w', encoding='utf-8') as file:
        file.write('\n'.join(profiles))
    subprocess.run([tree.get_tool('llvm-profdata'), 'merge', '-sparse', '-f', list_path, '-o', os.path.join(directory, 'coverage.profdata')], check=True)
    for profile in profiles:
        os.remove(profile)
    return failures


class Source:
    """Counters of a source file; the instances of a function are joined"""

    def __init__(self, path, changed_lines):
        self.path = path
        self.changed_lines = changed_lines                      # None = the whole file
        self.regions = collections.defaultdict(int)             # (line, column, end line, end column, kind): count
        self.lines = {}                                         # line: count
        self.branches = collections.defaultdict(lambda: [0, 0]) # (line, column, end line, end column): [true, false]
        self.decisions = {}                                     # the same key: [covered] of the conditions
        with open(path, encoding='utf-8', errors='replace') as file:
            self.text = file.read().split('\n')

    def is_counted(self, first_line, last_line):
        return self.changed_lines is None or any(line in self.changed_lines for line in range(first_line, last_line + 1))

    def get_text(self, key):
        """Source text of a region"""
        begin_line, begin_column, end_line, end_column = key
        # The columns of llvm-cov are bytes, the sources are ASCII
        if begin_line == end_line:
            text = self.text[begin_line - 1][begin_column - 1:end_column - 1]
        else:
            text = ' '.join([self.text[begin_line - 1][begin_column - 1:]] + self.text[begin_line:end_line - 1] + [self.text[end_line - 1][:end_column - 1]])
        text = ' '.join(text.split())
        return text if len(text) <= 120 else text[:117] + '...'

    def add_function(self, function, file_id):
        for region in function['regions']:
            if region[5] == file_id and region[7] <= REGION_GAP:
                self.regions[(*region[:4], region[7])] += region[4]
        for branch in function.get('branches', []):
            if branch[6] == file_id:
                counts = self.branches[tuple(branch[:4])]
                counts[0] += branch[4]
                counts[1] += branch[5]
        for record in function.get('mcdc_records', []):
            if record[6] == file_id:
                conditions = next(value for value in record if isinstance(value, list))
                previous = self.decisions.get(tuple(record[:4]), [False] * len(conditions))
                self.decisions[tuple(record[:4])] = [left or right for left, right in zip(previous, conditions)]

    def create_lines(self):
        """Counts of the lines as llvm-cov show has them: the largest count of the regions, which begin on the line, and of the
        innermost region around its beginning. The regions of all functions are taken together, so the body of a lambda has
        its own count and not the one of the function around it. The lines of the preprocessor and the code left out by it
        have none."""
        regions = sorted([(key[0], key[1], -key[2], -key[3], key[4], count) for key, count in self.regions.items()])
        starts = collections.defaultdict(list)
        for line, column, end_line, end_column, kind, count in regions:
            starts[line].append((column, -end_line, -end_column, kind, count))
        stack = []
        for line in range(1, len(self.text) + 1):
            # The regions are nested: those, which end before the line or at its beginning, are on the top
            while stack and (stack[-1][1], stack[-1][2]) <= (line, 1):
                stack.pop()
            around = stack[-1] if stack else None
            begun = starts.get(line, [])
            counts = [region[4] for region in begun if region[3] in (REGION_CODE, REGION_EXPANSION)]
            is_skipped = not counts and any(region[3] == REGION_SKIPPED for region in begun)
            if around and around[3] != REGION_SKIPPED:
                counts.append(around[4])
            if counts and not is_skipped and not self.text[line - 1].lstrip().startswith('#'):
                self.lines[line] = max(counts)
            for region in begun:
                while stack and (stack[-1][1], stack[-1][2]) <= (line, region[0]):
                    stack.pop()
                if (region[1], region[2]) > (line, region[0]):
                    stack.append(region)

    def finish(self):
        """Computes the lines and leaves only the counted items"""
        self.create_lines()
        # llvm-cov has some decisions also as a branch, the same is said by their conditions
        self.branches = {key: counts for key, counts in self.branches.items() if key not in self.decisions}
        self.lines = {line: count for line, count in self.lines.items() if self.is_counted(line, line)}
        self.branches = {key: counts for key, counts in sorted(self.branches.items()) if self.is_counted(key[0], key[2])}
        self.decisions = {key: conditions for key, conditions in sorted(self.decisions.items()) if self.is_counted(key[0], key[2])}

    def get_conditions(self, decision):
        """Branches of the conditions of a decision in their order"""
        begin = decision[:2]
        end = decision[2:]
        inside = [key for key in self.branches if begin <= key[:2] and key[2:] <= end]
        # Without the branches, which contain other ones (a conditional operator in a condition)
        return [key for key in inside if not any(other != key and key[:2] <= other[:2] and other[2:] <= key[2:] for other in inside)]

    def get_totals(self):
        """[(covered, all)] of the lines, branches and conditions"""
        return [(sum(count > 0 for count in self.lines.values()), len(self.lines)),
                (sum((counts[0] > 0) + (counts[1] > 0) for counts in self.branches.values()), 2 * len(self.branches)),
                (sum(sum(conditions) for conditions in self.decisions.values()), sum(len(conditions) for conditions in self.decisions.values()))]

    def get_gaps(self, name):
        gaps = []
        uncovered = sorted(line for line, count in self.lines.items() if count == 0)
        while uncovered:
            # Lines one after another are one item
            count = 1
            while count < len(uncovered) and uncovered[count] == uncovered[0] + count:
                count += 1
            text = self.get_text((uncovered[0], 1, uncovered[0], len(self.text[uncovered[0] - 1]) + 1))
            gaps.append((uncovered[0], 0, '{}:{}: line{}: {}'.format(name, uncovered[0], 's {} - {}'.format(uncovered[0], uncovered[count - 1]) if count > 1 else '', text)))
            del uncovered[:count]
        for key, counts in self.branches.items():
            missing = ' and '.join(value for value, count in zip(('true', 'false'), counts) if count == 0)
            if missing:
                gaps.append((key[0], key[1], '{}:{}:{}: branch never {}: {}'.format(name, key[0], key[1], missing, self.get_text(key))))
        for key, conditions in self.decisions.items():
            branches = self.get_conditions(key)
            for i, is_covered in enumerate(conditions):
                if not is_covered:
                    text = self.get_text(branches[i]) if len(branches) == len(conditions) else 'number {} of {}'.format(i + 1, self.get_text(key))
                    line = branches[i][0] if len(branches) == len(conditions) else key[0]
                    gaps.append((line, 100000, '{}:{}: MC/DC of the condition: {}'.format(name, line, text)))
        return [gap[2] for gap in sorted(gaps)]


def get_changed_lines(root, base, path):
    """Numbers of the lines of the working file, which are not in the commit"""
    process = subprocess.run(['git', '-C', root, 'diff', '-U0', '--no-color', '--no-ext-diff', base, '--', path], stdout=subprocess.PIPE, check=True)
    lines = set()
    for match in re.finditer(rb'^@@ -\S+ \+(\d+)(?:,(\d+))? @@', process.stdout, re.MULTILINE):
        first = int(match.group(1))
        count = int(match.group(2)) if match.group(2) is not None else 1
        lines.update(range(first, first + count))
    is_known = subprocess.run(['git', '-C', root, 'ls-files', '--error-unmatch', '--', path], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, check=False).returncode == 0
    return lines if is_known else None


def get_sources(tree, patterns, base):
    """{name from the root of the repository: Source}"""
    sources = {}
    for pattern in patterns:
        is_whole = pattern.startswith('file@')
        pattern = (pattern[len('file@'):] if is_whole else pattern).replace('\\', '/')
        paths = sorted(glob.glob(os.path.join(glob.escape(tree.source), pattern)))
        if not paths:
            fail('no source: ' + pattern)
        for path in paths:
            name = os.path.relpath(path, tree.source).replace('\\', '/')
            if os.path.isfile(path) and re.search(r'\.(?:cpp|h)$', name):
                sources[name] = Source(path, None if is_whole or not base else get_changed_lines(tree.source, base, name))
    return sources


def read_counters(tree, profile, sources, kept_set):
    """Fills the sources by the counters exported by llvm-cov"""
    libraries = tree.get_libraries()
    if not libraries:
        fail('the tree has no library')
    command = [tree.get_tool('llvm-cov'), 'export', '-format=text', '-skip-expansions', '-instr-profile', profile, libraries[0]]
    for library in libraries[1:]:
        command += ['-object', library]
    command += ['-sources'] + [source.path for source in sources.values()]
    process = subprocess.run(command, stdout=subprocess.PIPE, check=True)
    by_path = {os.path.normcase(os.path.normpath(source.path)): source for source in sources.values()}
    left_out = re.compile('PDFGraphicsKernel(?:{})(?![A-Za-z0-9])'.format('|'.join(name for name in KERNEL_SETS if name != kept_set)))
    files = {}
    for data in json.loads(process.stdout)['data']:
        for function in data['functions']:
            if left_out.search(function['name']):
                continue
            for file_id, path in enumerate(function['filenames']):
                if path not in files:
                    files[path] = by_path.get(os.path.normcase(os.path.normpath(path)))
                if files[path]:
                    files[path].add_function(function, file_id)
    for source in sources.values():
        source.finish()


def print_report(sources, is_summary):
    def get_cell(value):
        covered, count = value
        return '{:>6.1f} % {:>11}'.format(100.0 * covered / count, '{}/{}'.format(covered, count)) if count else '{:>20}'.format('-')

    width = max([len(name) for name in sources] + [len('all')])
    print('\n{:<{}} {:>20} {:>20} {:>20}'.format('', width, 'lines', 'branches', 'MC/DC'))
    totals = [(0, 0)] * 3
    for name, source in sources.items():
        values = source.get_totals()
        totals = [(total[0] + value[0], total[1] + value[1]) for total, value in zip(totals, values)]
        print('{:<{}} {}'.format(name, width, ' '.join(get_cell(value) for value in values)))
    if len(sources) > 1:
        print('{:<{}} {}'.format('all', width, ' '.join(get_cell(value) for value in totals)))
    if not is_summary:
        for name, source in sources.items():
            gaps = source.get_gaps(name)
            if gaps:
                print('\n' + '\n'.join(gaps))


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--tree', required=True)
    parser.add_argument('--tests', default=RENDERING_TESTS)
    parser.add_argument('--base')
    parser.add_argument('--jobs', type=int, default=8)
    parser.add_argument('--no-run', action='store_true')
    parser.add_argument('--keep', default='Scalar', choices=KERNEL_SETS)
    parser.add_argument('--out')
    parser.add_argument('--summary', action='store_true')
    parser.add_argument('--timeout', type=float, default=1200.0)
    parser.add_argument('sources', nargs='+')
    arguments = parser.parse_args()

    tree = Tree(arguments.tree)
    sources = get_sources(tree, arguments.sources, arguments.base)
    directory = os.path.abspath(arguments.out or os.path.join(tree.path, 'coverage_runs'))
    failures = 0
    if not arguments.no_run:
        tests = tree.get_tests(arguments.tests)
        if not tests:
            fail('no test matches ' + arguments.tests)
        failures = run_tests(tree, tests, directory, max(arguments.jobs, 1), arguments.timeout)
    profile = os.path.join(directory, 'coverage.profdata')
    if not os.path.isfile(profile):
        fail('no profile: ' + profile)
    read_counters(tree, profile, sources, arguments.keep)
    print_report(sources, arguments.summary)
    return 1 if failures else 0


if __name__ == '__main__':
    sys.exit(main())
