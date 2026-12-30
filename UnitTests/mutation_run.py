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
    --base COMMIT    only the lines changed since the commit
    --lines A-B      only these lines of the source (one source without its header)
    --functions A,B  only the member functions with these names (one source without its header)
    --rules A,B      only these rules (RULES below)
    --repeat S,S     repeat the mutations with these results: survived, timeout, killed, broken, equivalent, or a key;
                     those of mutation_known.txt only by their key
    --list           print the mutations, run nothing
    --report         print the table and the survivors of the results, run nothing
    --minutes N      end after this time (it is always possible to continue, also after a break by Ctrl+C)
    --users N        a header read by more sources is not mutated, one compilation of them would take minutes (default 40)
    --group N        the most mutations in a group (default 8)
    --self-test      checks the script itself, without a tree
    --alone          no groups: each mutation runs all the tests alone. With --repeat grouped, the survivors found in a group.

The sources are never changed: a worker compiles a changed copy, links the libraries and the tests, which contain the source, again
and runs the tests. The first failure ends them. The functions of a test, which have found the mutations of the near lines, are run
first. A test without an answer for 5 times its usual time has found the mutation too (it gets more, when other programs take the
processor).

The survivors are a small part of the mutations, but they need the most of the time, because all the tests have to pass. So there are two
passes:

1. One program has up to 24 mutations, each of them in its own copy of its function (or a value of a member with a condition), and a
   variable of the environment says, which one is on. Each mutation runs alone against the quick functions of the tests and those known
   to find the near lines. If a copy comes to its end without a return, it says nothing, and a program of its own decides.
2. What is left is put into groups of mutations that have nothing in common (Source.is_related). One program with the whole group runs
   the rest of the tests. When it passes, all of the group survived. When a function of the tests fails, the group is halved with
   this function down to the mutation that fails alone, and the others go to another group.

So "killed" is always said of a mutation alone. Two mutations of a group could hide each other: the worst result is a survivor too much,
which a person looks at. A mutation, which cannot be switched (a constexpr function or constant, the arguments of a function), is
compiled alone, in the second pass with its group.

Every mutation has a line in results.jsonl with a key made of its function and of the text of its line, so a run goes on, where the last
one ended. A result is used again, when nothing has changed in its function. A survivor is asked again also after a change of the
tests (their sources, --tests); those of mutation_known.txt are not. What the function calls is not compared: use a new --out
for a run that decides. The results: killed (with the test), timeout; survived (with the size of the group); equivalent = the same
object code; broken = it cannot be compiled, it is not counted; quick = only the quick functions have passed, the next run goes on.
mutation_known.txt beside this script has the survivors judged by a man: "<key> <reason>".
"""

import argparse
import bisect
import collections
import concurrent.futures
import ctypes
import glob
import hashlib
import json
import os
import queue
import random
import re
import shutil
import subprocess
import sys
import threading
import time

# Tests of the sources; the quick ones and those written for the source are the first ones. A program that is not in the tree is left out.
TESTS = {
    'pdfpathboolean': 'UnitTestsPathBoolean,UnitTestsRasterClip,UnitTestsPainterUtils,UnitTestsRedact,UnitTestsPageDrawing,UnitTestsRasterCoverage',
    'pdfrasterresolver': 'UnitTestsRasterResolver,UnitTestsRasterCoverage,UnitTestsRasterClip',
    'pdfrastercoverage': 'UnitTestsRasterClip,UnitTestsRasterCoverage,UnitTestsRasterDrawList,UnitTestsCompositor,UnitTestsTileRenderer',
    'pdfrastercolors': 'UnitTestsRasterColor,UnitTestsRasterSink,UnitTestsRasterDrawList,UnitTestsTileRenderer,UnitTestsCompositor',
    'pdfrastersink': 'UnitTestsRasterSink,UnitTestsTileRenderer,UnitTestsRasterDrawList,UnitTestsCompositor',
    'pdfrasterdrawlist': 'UnitTestsRasterDrawList,UnitTestsRasterColor,UnitTestsRasterSoftMask:randomPages,UnitTestsRasterPattern:randomPages,UnitTestsRasterImage,UnitTestsTileRenderer,UnitTestsCompositor',
    'pdftilerenderer': 'UnitTestsTileRenderer,UnitTestsRasterColor,UnitTestsRasterSoftMask:randomPages,UnitTestsRasterPattern:randomPages,UnitTestsRasterDrawList,UnitTestsCompositor',
    'pdfrasterscenerecorder': 'UnitTestsRasterScene,UnitTestsDefaultColorSpaces',
    'pdfpagecontentprocessor': 'UnitTestsDefaultColorSpaces,UnitTestsPageDrawing,UnitTestsRasterScene,UnitTestsContentProcessor,UnitTestsTransparencyRenderer',
    'pdfrastersources': 'UnitTestsRasterImage,UnitTestsRasterShading,UnitTestsRasterPattern:randomPages,UnitTestsRasterSoftMask:randomPages',
    'pdfdecodedimage': 'UnitTestsDecodedImage,UnitTestsRasterImage',
    'pdfrasterimage': 'UnitTestsRasterImage,UnitTestsDecodedImage',
    'pdfimage': 'UnitTestsImageOptimizer,UnitTestsDecodedImage,UnitTestsRasterImage,UnitTestsColorsAndShadings,UnitTestsDocumentColorSpaces,UnitTestsPageDrawing',
    'pdfrastersoftmask': 'UnitTestsRasterSoftMask:randomPages,UnitTestsRasterPattern:randomPages',
    'pdfrasterpattern': 'UnitTestsRasterPattern:randomPages,UnitTestsRasterSoftMask:randomPages',
    'pdfrastershading': 'UnitTestsRasterShading,UnitTestsTileRenderer',
    'pdfrastershadingmesh': 'UnitTestsRasterShading,UnitTestsTileRenderer',
    'pdfpattern': 'UnitTestsColorsAndShadings,UnitTestsShadingGradient,UnitTestsRasterShading,UnitTestsPageDrawing',
    'pdffunction': 'UnitTests,UnitTestsContentHelpers,UnitTestsColorsAndShadings,UnitTestsShadingGradient,UnitTestsRasterSoftMask:randomPages',
    'pdfshadinggradient': 'UnitTestsShadingGradient,UnitTestsRasterShading,UnitTestsColorsAndShadings',
    'pdfcolorspaces': 'UnitTestsColor,UnitTestsColorsAndShadings,UnitTestsDocumentColorSpaces,UnitTestsDefaultColorSpaces,UnitTestsRasterColor',
    'pdfgraphicskernel_impl': 'UnitTestsGraphicsKernel',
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

SLACK_SECONDS = 5.0
TIME_FACTOR = 5.0
STARVED_FACTOR = 4.0             # A process, which gets no processor because of others, has so many times more
MEMORY_LIMIT = 6 << 30

QUICK_PART = 0.08               # The part of the time of all tests for the quick functions
LARGEST_GROUP = 8
LARGEST_USERS = 40              # Sources, which include a mutated header
LARGEST_BUILD = 24              # Mutations in one program for the quick functions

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

# Exit code of a program, in which a copy came to its end without a return. The copy does not say anything about the mutation then.
UNDECIDED_CODE = 113

Token = collections.namedtuple('Token', 'kind text begin end')
Mutation = collections.namedtuple('Mutation', 'key file line rule begin end text')
Unit = collections.namedtuple('Unit', 'first scope name words fingerprint')     # A function, or a declaration out of functions


def fail(message):
    print('mutation_run.py: ' + message, file=sys.stderr)
    sys.exit(1)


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
            with open(path, encoding='utf-8', newline='') as file:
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
                    is_block = before in (')', 'else', 'do', 'try', ';', '{', '}', ':', 'const', 'noexcept', 'mutable') or '->' in words[-6:]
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

    def is_related(self, mutation, other):
        """Can one of the mutations change the effect of the other one? They are in the same function, in declarations of the same class or in
        one line, or one function uses the other one."""
        first = self.get_unit(mutation.begin)
        second = self.get_unit(other.begin)
        return (first is second or mutation.line == other.line or first.scope == second.scope and first.scope >= 0 or first.name == second.name or
                first.name in second.words or second.name in first.words)

    def apply(self, mutations):
        text = self.text
        for mutation in sorted(mutations, key=lambda mutation: mutation.begin, reverse=True):
            text = text[:mutation.begin] + mutation.text + text[mutation.end:]
        return text.replace('\n', self.newline)

    def describe(self, mutation):
        original = ' '.join(self.text[mutation.begin:mutation.end].split())
        text = ' '.join(mutation.text.split()) or '(nothing)'
        return '{} -> {}'.format(original if len(original) <= 90 else original[:87] + '...', text if len(text) <= 90 else text[:87] + '...')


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
    process = subprocess.run('cmd /s /c ""{}" >nul && set"'.format(script), stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, check=False)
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
        self.cache = {}
        with open(cache_path, encoding='utf-8', errors='replace') as file:
            for line in file:
                match = re.match(r'([^#/:=][^:=]*):[A-Z]+=(.*)', line.rstrip('\r\n'))
                if match:
                    self.cache[match.group(1)] = match.group(2)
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
            process = subprocess.run([self.cache.get('CMAKE_MAKE_PROGRAM', 'ninja'), '-C', self.path, '-t', 'deps'], stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, check=True)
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
        process = subprocess.run([ninja, '-C', self.path, '-t', 'commands', '-s', output], stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, check=False)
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
            process = subprocess.run([self.cache.get('CMAKE_MAKE_PROGRAM', 'ninja'), '-C', self.path, '-f', name, '-n'] + sorted(programs), stdin=subprocess.DEVNULL,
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
        process = subprocess.run([self.cache.get('CMAKE_MAKE_PROGRAM', 'ninja'), '-C', self.path, '-t', 'deps'] + sorted(objects), stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, check=False)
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
    """A program of tests with the usual time of its functions"""

    def __init__(self, name, left_out):
        self.name = name
        self.left_out = left_out
        self.times = {}                 # function: seconds

    def set_times(self, output):
        for match in re.finditer(r'<TestFunction name="(\w+)">(.*?)</TestFunction>', output, re.DOTALL):
            durations = re.findall(r'<Duration msecs="([\d.]+)"', match.group(2))
            if match.group(1) not in ('initTestCase', 'cleanupTestCase'):
                self.times[match.group(1)] = float(durations[-1]) / 1000.0 if durations else 0.0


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
        return sorted((item for item in weights if item in times), key=lambda item: weights[item] / (0.05 + times[item]), reverse=True)[:6]

    def get_order(self, mutations, programs, functions):
        """[(program, [functions])] in the order of the runs, from the pairs (program, function)"""
        times = {(program.name, function): seconds for program in programs for function, seconds in program.times.items() if (program.name, function) in functions}
        best = self.get_best(mutations, times)
        rest = [item for program in programs for item in sorted((item for item in times if item[0] == program.name and item not in best), key=times.get)]
        order = []
        for program, function in best + rest:
            if order and order[-1][0] == program:
                order[-1][1].append(function)
            else:
                order.append((program, [function]))
        return order


class Candidate:
    """A mutation, which was not found yet"""

    def __init__(self, mutation, is_switched):
        self.mutation = mutation
        self.is_switched = is_switched  # Is it compiled with other ones and switched on?
        self.passed = set()             # (program, function)
        self.is_alone = False           # Is it not in a group any more?
        self.is_new = True              # Have the quick functions not been run yet?
        self.seconds = 0.0


class Pool:
    """Gives the work to the workers: first each mutation alone for the quick functions, then groups of those, which have passed"""

    def __init__(self, run, mutations, candidates):
        self.run = run
        self.candidates = candidates
        self.builds = collections.deque()       # Mutations compiled together, each of them runs alone
        switched = [candidate for candidate in mutations if candidate.is_switched]
        if run.arguments.alone:
            switched = []
        # The mutations of a function belong to different builds, so that it has only a few copies
        for source in run.sources:
            items = sorted((candidate for candidate in switched if candidate.mutation.file == source.name), key=self.get_place)
            count = (len(items) + LARGEST_BUILD - 1) // LARGEST_BUILD
            self.builds.extend(items[index::count] for index in range(count))
        used = {id(candidate) for candidate in switched}
        self.builds.extend([candidate] for candidate in mutations if id(candidate) not in used)
        self.busy = 0
        self.condition = threading.Condition()

    def take(self):
        """A list of candidates; [] = the end"""
        with self.condition:
            while not self.run.arguments.stop.is_set():
                group = self.builds.popleft() if self.builds else self.get_group() if self.candidates else []
                if group or not self.busy:
                    self.busy += 1 if group else 0
                    return group
                self.condition.wait(1.0)
            return []

    def get_group(self):
        """The largest possible group from mutations that have nothing in common. The function with the most of them gives the first one."""
        counts = collections.Counter(self.get_place(candidate) for candidate in self.candidates)
        ordered = sorted(self.candidates, key=lambda candidate: -counts[self.get_place(candidate)])
        group = [ordered[0]]
        source = self.run.get_source(group[0].mutation)
        for candidate in ordered[1:]:
            if len(group) == self.run.arguments.group or group[0].is_alone:
                break
            if (candidate.mutation.file == source.name and candidate.is_switched == group[0].is_switched and not candidate.is_alone and
                    not any(source.is_related(candidate.mutation, other.mutation) for other in group)):
                group.append(candidate)
        self.candidates = [candidate for candidate in self.candidates if candidate not in group]
        return group

    def get_place(self, candidate):
        return candidate.mutation.file, self.run.get_source(candidate.mutation).get_unit(candidate.mutation.begin).first

    def finish(self, candidates):
        """Ends the work given by take; the candidates are still not decided"""
        with self.condition:
            self.candidates += candidates
            self.busy -= 1
            self.condition.notify_all()


class Worker:
    """Compiles the changed copies of one source in its own directory and runs the tests there"""

    def __init__(self, run, index):
        self.run = run
        self.directory = os.path.join(run.directory, 'worker{}'.format(index))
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
        self.write([])
        self.objects = {}
        for build in run.builds:
            data = self.compile(build)
            if data is None:
                fail('the source without a change cannot be compiled:\n' + self.error)
            self.objects[build.object] = data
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

    def compile(self, build, header=None):
        """Returns the content of the object, None = an error"""
        path = self.get_object_path(build)
        if os.path.exists(path):
            os.remove(path)
        source = build.user or os.path.join(self.sources, os.path.basename(self.run.sources[0].path))
        if header:
            # The changed header is read as the first one, its guard hides the original one then
            source += '" "/FI' + os.path.join(self.sources, header)
        command = '{} "/Fo{}" -c "{}"'.format(build.command_for_header if header else build.command, path, source)
        process = subprocess.run(command, cwd=self.run.tree.path, env=self.run.tree.environment, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, check=False)
        self.error = process.stdout.decode(errors='replace')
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
            process = subprocess.run(command, cwd=self.run.tree.path, env=self.run.tree.environment, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, check=False)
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
        """Returns (result, function, message): passed, killed, timeout. The logger of plain texts does not write to a pipe on Windows."""
        command = [os.path.join(self.binaries, name + '.exe'), '-nocrashhandler', '-o', '-,xml'] + functions
        process = subprocess.Popen(command, cwd=self.directory, env=self.environment, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        lines = queue.Queue()

        def read():
            for line in process.stdout:
                lines.put(line)
            lines.put(None)

        reader = threading.Thread(target=read, daemon=True)
        reader.start()
        total, longest = limit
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
                        result = ('timeout', current, '')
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
                current = match.group(1)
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
            if header or data != self.objects[build.object]:
                is_changed = True
        return None if is_changed else 'equivalent'

    def run_tests(self, mutations, functions):
        """Runs the pairs (program, function) up to the first failure. Returns (result, program, function, message, those that have passed)."""
        passed = set()
        for name, names in self.run.history.get_order(mutations, self.run.programs, functions):
            for output in self.run.needed[name] + [output for output in self.changed_programs if os.path.splitext(os.path.basename(output))[0] == name]:
                if output not in self.linked:
                    if not self.link(self.run.targets[output], self.users_of_header):
                        return 'broken', name, '', self.get_error(), passed
                    self.linked.add(output)
            while names:
                limit = self.run.get_limit(name, names)
                result, function, message = self.run_functions(name, names, limit)
                position = names.index(function) if function in names else 0
                if result != 'passed' and (result == 'timeout' or re.search(r'\d ms\b|timer|elapsed', message)):
                    # The machine can be busy: the same function alone again, then the next ones
                    repeated = [function] if function in names else names
                    result, _, message = self.run_functions(name, repeated, tuple(2 * value for value in limit))
                    if result == 'passed':
                        passed.update((name, other) for other in names[:position] + repeated)
                        names = names[position + 1:] if function in names else []
                        continue
                if result != 'passed':
                    passed.update((name, other) for other in names[:position])
                    return result, name, function, message, passed
                passed.update((name, other) for other in names)
                break
        return 'passed', '', '', '', passed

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

    def execute(self, candidates):
        """Decides about the candidates, or returns those, which need more tests"""
        self.time = time.monotonic()
        if len(candidates) == 1:
            undecided = self.execute_alone(candidates[0])
        elif candidates[0].is_new:
            undecided = self.execute_quick(candidates)
        else:
            undecided = self.execute_group(candidates)
        self.spend(undecided)
        return undecided

    def execute_quick(self, candidates):
        """Each candidate alone against the quick functions, all of them in one program"""
        built = self.build_switched(candidates)
        self.spend(candidates)
        undecided = []
        for number, candidate in enumerate(built):
            if self.run.arguments.stop.is_set():
                return []
            self.switch([number])
            undecided += self.decide(candidate, self.run.get_quick(candidate.mutation))
        self.switch([])
        for candidate in candidates:
            if candidate not in built:
                candidate.is_switched = False
                undecided += self.execute_alone(candidate)
        return undecided

    def spend(self, candidates):
        """The time from the last call belongs to the candidates"""
        now = time.monotonic()
        for candidate in candidates:
            candidate.seconds += (now - self.time) / len(candidates)
        self.time = now if candidates else self.time

    def save(self, candidate, result, name='', function='', message='', group=1):
        if result in ('killed', 'timeout'):
            self.run.history.add(candidate.mutation, name, function)
        record = {'result': result}
        if name:
            record['test'] = name + '.' + function
        if message:
            record['message'] = message[:300]
        if group > 1:
            record['group'] = group
        self.run.save(candidate.mutation, record, candidate.seconds)

    def execute_alone(self, candidate):
        result = self.build_mutations([candidate.mutation])
        if result:
            self.spend([candidate])
            self.save(candidate, result, message=self.get_error() if result == 'broken' else '')
            return []
        is_quick = candidate.is_new and not self.run.arguments.alone
        return self.decide(candidate, self.run.get_quick(candidate.mutation) if is_quick else self.run.functions - candidate.passed)

    def decide(self, candidate, functions):
        """Runs the functions with one mutation. Returns [candidate], if other functions have to be run too."""
        result, name, function, message, passed = self.run_tests([candidate.mutation], functions)
        self.spend([candidate])
        candidate.is_new = False
        candidate.passed |= passed
        if result == 'broken':
            self.save(candidate, result, message=message)
        elif result == 'undecided':
            # Only a program of its own can decide
            candidate.is_switched = False
            self.save(candidate, 'quick')
            return [candidate]
        elif result != 'passed':
            self.save(candidate, result, name, function, message)
        elif self.run.functions - candidate.passed:
            self.save(candidate, 'quick')
            return [candidate]
        else:
            self.save(candidate, 'survived')
        return []

    def execute_group(self, candidates):
        if candidates[0].is_switched:
            built = self.build_switched(candidates)
            if len(built) < len(candidates):
                for candidate in candidates:
                    candidate.is_switched = candidate in built
                return candidates
        elif self.build_mutations([candidate.mutation for candidate in candidates]):
            for candidate in candidates:
                candidate.is_alone = True
            return candidates
        functions = set().union(*(self.run.functions - candidate.passed for candidate in candidates))
        self.numbers = {id(candidate): number for number, candidate in enumerate(candidates)}
        if candidates[0].is_switched:
            self.switch(range(len(candidates)))
        result, name, function, _, passed = self.run_tests([candidate.mutation for candidate in candidates], functions)
        for candidate in candidates:
            candidate.passed |= passed
        self.spend(candidates)
        killed = []
        self.fallen = candidates if result == 'undecided' else []
        if result == 'passed':
            for candidate in candidates:
                self.save_survivor(candidate, len(candidates))
            return []
        if result in ('killed', 'timeout') and (name, function) in functions:
            killed = self.find_killed(candidates, name, function)
        for candidate in self.fallen:
            candidate.is_switched = False
        if not killed and not self.fallen:
            # They influence each other, or the failure is not of one function
            for candidate in candidates:
                candidate.is_alone = True
        return [candidate for candidate in candidates if candidate not in killed]

    def save_survivor(self, candidate, group):
        """The programs with the copies do not say, whether the mutation gives the same object code"""
        is_same = candidate.is_switched and not candidate.mutation.file.endswith('.h') and self.build_mutations([candidate.mutation]) == 'equivalent'
        self.spend([candidate])
        self.save(candidate, 'equivalent' if is_same else 'survived', group=group)

    def find_killed(self, candidates, name, function):
        """The mutations, with which the function fails; it fails with all of them together"""
        killed = []
        middle = (len(candidates) + 1) // 2
        has_passed = False
        for half in (candidates[:middle], candidates[middle:]):
            if has_passed and len(half) > 1:
                # It is known that the function fails with the other half
                killed += self.find_killed(half, name, function)
                continue
            mutations = [candidate.mutation for candidate in half]
            result = None
            message = ''
            if half[0].is_switched:
                self.switch(self.numbers[id(candidate)] for candidate in half)
            else:
                result = self.build_mutations(mutations)
            if not result:
                result, _, _, message, _ = self.run_tests(mutations, {(name, function)})
            self.spend(half)
            if result == 'undecided':
                self.fallen = self.fallen + half
            elif result == 'passed':
                has_passed = True
                for candidate in half:
                    candidate.passed.add((name, function))
            elif len(half) > 1:
                killed += self.find_killed(half, name, function) if result in ('killed', 'timeout') else []
            elif result in ('killed', 'timeout'):
                self.save(half[0], result, name, function, message)
                killed += half
        return killed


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
        process = subprocess.run('{0} "/Yc{1}.h"{2} "/Fo{1}.obj" -c "{1}.cpp"'.format(command, base, options), cwd=run.tree.path, env=run.tree.environment, stdin=subprocess.DEVNULL,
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

    def measure(self, workers):
        """The usual time of the tests with as many processes as later. The programs are linked first, as those of the mutations."""
        for worker in workers:
            worker.write([])

        def run_program(item):
            worker, program = item
            for output in self.needed[program.name]:
                if not worker.link(self.targets[output]):
                    fail('{} cannot be linked:\n{}'.format(output, worker.error))
            process = subprocess.run([os.path.join(worker.binaries, program.name + '.exe'), '-o', '-,xml'], cwd=worker.directory, env=worker.environment, stdin=subprocess.DEVNULL,
                                     stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, check=False)
            if process.returncode != 0:
                fail('{} fails without a mutation (exit code {})'.format(program.name, process.returncode))
            program.set_times(process.stdout.decode(errors='replace'))

        with concurrent.futures.ThreadPoolExecutor(len(workers)) as executor:
            for index in range(0, len(self.programs), len(workers)):
                list(executor.map(run_program, zip(workers, self.programs[index:])))
        for program in self.programs:
            for function in program.left_out:
                if function not in program.times:
                    fail('{} has no function {}'.format(program.name, function))
                del program.times[function]

    def get_limit(self, name, functions):
        """The limits of the time in seconds: of the functions together and of one of them"""
        program = next(program for program in self.programs if program.name == name)
        times = [program.times.get(function, 0.0) for function in functions]
        return SLACK_SECONDS + TIME_FACTOR * sum(times), SLACK_SECONDS + TIME_FACTOR * max(times)

    def get_source(self, mutation):
        return next(source for source in self.sources if source.name == mutation.file)

    def get_quick(self, mutation):
        """The quick functions, and those that have found the mutations of the near lines"""
        limit = QUICK_PART * sum(self.times.values())
        functions = set()
        for items in (sorted(self.times, key=self.times.get), self.history.get_best([mutation], self.times)):
            seconds = 0.0
            for item in items:
                seconds += self.times[item]
                if seconds <= limit:
                    functions.add(item)
        return functions

    def save(self, mutation, result, seconds):
        source = self.get_source(mutation)
        record = {'key': mutation.key, 'file': mutation.file, 'line': mutation.line, 'rule': mutation.rule, 'change': source.describe(mutation),
                  'text': source.lines[mutation.line - 1].strip()[:200], **result, 'seconds': round(seconds, 2),
                  'function': source.get_unit(mutation.begin).fingerprint, 'tests': self.tests}
        with self.write_lock:
            with open(self.results_path, 'a', encoding='utf-8') as file:
                file.write(json.dumps(record) + '\n')
            if record['result'] == 'quick':
                return
            self.counts[record['result']] += 1
            done = sum(self.counts.values())
            if done % 100 == 0:
                print('  {} decided, {:.0f} s, {}'.format(done, time.monotonic() - self.begin, dict(self.counts)), flush=True)

    def execute(self, mutations, repeated):
        workers = []
        first_time = get_processor_time(self.arguments.job)
        with concurrent.futures.ThreadPoolExecutor(self.arguments.jobs) as executor:
            workers = list(executor.map(lambda index: Worker(self, index), range(min(self.arguments.jobs, max(len(mutations), 1)))))
        self.check_headers(workers[0])
        mutations = [mutation for mutation in mutations if not mutation.file.endswith('.h') or os.path.basename(mutation.file) in self.used_headers and mutation.file not in self.left_out]
        self.measure(workers)
        self.times = {(program.name, function): seconds for program in self.programs for function, seconds in program.times.items()}
        self.functions = set(self.times)
        print('{}: {} mutations, the tests take {:.0f} s'.format(self.sources[0].name, len(mutations), sum(self.times.values())), flush=True)
        self.begin = time.monotonic()
        begin_time = get_processor_time(self.arguments.job)
        self.counts = collections.Counter()
        mutations = [Candidate(mutation, self.get_source(mutation).get_switched(mutation) is not None) for mutation in mutations]
        candidates = []
        if not self.arguments.alone:
            candidates = [candidate for candidate in mutations if candidate.mutation.key in repeated]
            for candidate in candidates:
                candidate.is_new = False
            mutations = [candidate for candidate in mutations if candidate.mutation.key not in repeated]
        pool = Pool(self, mutations, candidates)

        def work(worker):
            while True:
                group = pool.take()
                if not group:
                    return
                undecided = group
                try:
                    undecided = worker.execute(group)
                finally:
                    pool.finish(undecided)
                if time.monotonic() > self.arguments.end:
                    self.arguments.stop.set()

        with concurrent.futures.ThreadPoolExecutor(len(workers)) as executor:
            for future in [executor.submit(work, worker) for worker in workers]:
                future.result()
        for worker in workers:
            shutil.rmtree(worker.directory, ignore_errors=True)
        done = sum(self.counts.values())
        seconds = time.monotonic() - self.begin
        end_time = get_processor_time(self.arguments.job)
        print('{}: {} mutations in {:.0f} s ({:.2f} s for one), {}, processor time {:.0f} s and {:.0f} s before them'.format(
            self.sources[0].name, done, seconds, seconds / max(done, 1), dict(self.counts), end_time - begin_time, begin_time - first_time), flush=True)

    def check_headers(self, worker):
        """Is a changed copy of a header really used by the source?"""
        self.used_headers = set()
        for source in self.sources[1:]:
            header = os.path.basename(source.path)
            path = os.path.join(worker.sources, header)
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
        return not repeated
    if repeated:
        states = {record['result'], 'grouped' if record.get('group') else ''}
        return record['key'] in repeated or 'quick' in states or bool(states & set(repeated)) and not is_known
    return record['result'] == 'quick' or record.get('function') != function or not is_known and is_old(record, function, tests)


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
    process = subprocess.run(['git', '-C', tree.source, 'diff', '--unified=0', commit, '--', name], stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, check=True)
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
    print('{:<58}{:>8}{:>8}{:>8}{:>9}{:>9}{:>9}{:>8}{:>8}'.format('source', 'places', 'broken', 'same', 'counted', 'killed', 'timeout', 'known', 'open'))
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
        counted = counts['killed'] + counts['timeout'] + counts['survived']
        print('{:<58}{:>8}{:>8}{:>8}{:>9}{:>9}{:>9}{:>8}{:>8}'.format(source.name, len(records), counts['broken'], counts['equivalent'], counted, counts['killed'], counts['timeout'], judged, len(alive) - judged))
        survivors += [(source, mutation) for mutation, _ in alive if mutation.key not in known]
    unfinished = sum(1 for source in sources for mutation in selected[source.name] if mutation.key in results and results[mutation.key]['result'] == 'quick')
    if old:
        print('{} results are not counted, because the function is another one now, or they survived other tests; the next run repeats them'.format(old))
    if unfinished:
        print('{} mutations have passed only the quick functions, the next run goes on with them'.format(unfinished))
    for source, mutation in sorted(survivors, key=lambda item: (item[1].file, item[1].line, item[1].begin)):
        print('{} {}:{}: {}: {}\n             {}'.format(mutation.key, mutation.file, mutation.line, mutation.rule, source.describe(mutation), source.lines[mutation.line - 1].strip()[:170]))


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


def self_test():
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
             ('quick', get_record('quick'), False, True, True), ('quick and judged', get_record('quick'), True, True, True)]
    for name, record, is_known, usual, repeated in table:
        check(name, needs_run(record, 'f', 't', is_known, []), usual)
        check(name + ', repeated', needs_run(record, 'f', 't', is_known, ['survived']), repeated)
    for name, record, expected in (('survived', get_record('survived'), False), ('survived other tests', get_record('survived', tests='u'), True), ('killed by other tests', get_record('killed', tests='u'), False),
                                   ('killed in another function', get_record('killed', function='g'), True)):
        check('old: ' + name, is_old(record, 'f', 't'), expected)
    check('a key', needs_run(get_record('survived'), 'f', 't', True, ['k']), True)
    check('grouped', needs_run(get_record('survived', group=3), 'f', 't', False, ['grouped']), True)
    check('not grouped', needs_run(get_record('survived'), 'f', 't', False, ['grouped']), False)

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

    # A change of one function: only its fingerprint is another one, the keys of the others stay, also when it has the same line as they
    prints = {(unit.name, unit.fingerprint) for unit in (source.get_unit(mutation.begin) for mutation in mutations)}
    for name, before, after, changed_keys in (('getSize', 'm_count > 10', 'm_count > 11 || !m_count', {'getSize'}), ('visit', 'function(i + 1);', 'function(i + 1);\n        m_size += 2;', set())):
        other = Source('test.cpp', None, SELF_TEST_SOURCE.replace(before, after))
        others = other.get_mutations()
        check('changed function', {unit.name for unit in (other.get_unit(mutation.begin) for mutation in others) if (unit.name, unit.fingerprint) not in prints}, {name})
        keys = {(other.get_unit(mutation.begin).name, mutation.key) for mutation in others}
        check('changed keys', {unit.name for unit, key in ((source.get_unit(mutation.begin), mutation.key) for mutation in mutations) if (unit.name, key) not in keys}, changed_keys)
    check('unique keys', len({mutation.key for mutation in mutations}), len(mutations))
    check('the same function', source.is_related(by_text[('add', '* -> /')], by_text[('add', '3 -> 4')]), True)
    check('other functions', source.is_related(by_text[('add', '* -> /')], by_text[('visit', '1 -> 2')]), False)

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
    parser.add_argument('--group', type=int, default=LARGEST_GROUP)
    parser.add_argument('--self-test', action='store_true')
    arguments = parser.parse_args()
    if arguments.self_test:
        return self_test()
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
                lines = get_function_lines(source, arguments.functions.split(',')) if source is run.sources[0] else ()
                mutations = [mutation for mutation in mutations if mutation.line in lines]
            selected += mutations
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
        # They have passed the quick functions already
        grouped = {mutation.key for mutation in pending if mutation.key in results and results[mutation.key]['result'] in ('quick', 'survived') and
                   not is_old(results[mutation.key], fingerprints[mutation.key], run.tests)}
        run.execute(pending, grouped)
        results = read_results(os.path.join(out, 'results.jsonl'))
    if not arguments.list:
        print_report(all_sources, all_selected, results, known, all_tests)
    return 0


if __name__ == '__main__':
    sys.exit(main())
