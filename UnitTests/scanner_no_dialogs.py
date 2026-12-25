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

"""No window of the system, of a driver or of a manufacturer opens while the application scans: the sources of the
library Pdf4QtScanner and of the tool Scan to PDF must not contain a call, which opens one or starts another program.

Usage (only the standard library; run it with python -I):

    python -I UnitTests/scanner_no_dialogs.py [--root <working copy>] [--strict]
    python -I UnitTests/scanner_no_dialogs.py --self-test

Comments are skipped, texts and #include lines are not: "powershell" in a text starts a program too, and the header or
the library of TWAIN is found where it is included or linked. The reasons are in arch/scanner.md.

    FORBIDDEN   the name must not be there; there is no table of exceptions
    MISPLACED   a name allowed only in the file, which implements the documented way without a window (PLACED)
    MISSING     a pattern of SOURCES has no file: the sources moved and the gate would watch nothing

--strict ends with the exit code 1 when anything is found. The probe snippets are in UnitTests/scanner_no_dialogs_probe
(never compiled); the comment EXPECT <group> marks each line, which must be found."""

import argparse
import fnmatch
import os
import re
import sys

# The folder, the names of the files
SOURCES = (
    ('Pdf4QtScanner', '*.h'),
    ('Pdf4QtScanner', '*.cpp'),
    ('Pdf4QtScanner', 'CMakeLists.txt'),
    ('Pdf4QtLibCore/sources', 'pdfscannedpage*'),
    ('Pdf4QtLibCore/sources', 'pdfdocumenttool_scan*'),
    ('Pdf4QtLibApp/sources/tools', 'pdfappscan*'),
    ('Pdf4QtLibApp/sources/tools', 'pdfapptoolgui_scan*'),
)

# The group, the expression, why. The names are looked for without the boundary at their begin: IWiaDevMgr2_GetImageDlg_Proxy
# or IID_IWiaErrorHandler are the same thing
FORBIDDEN = (
    ('WIA-DIALOG', re.compile(r'SelectDeviceDlg|GetImageDlg|DeviceDlg|WIA_DEVICE_DIALOG_|WIA_SELECT_DEVICE_NODEFAULT'), 'a dialog of Windows, or of the manufacturer in its place'),
    ('WIA-DIALOG', re.compile(r'CommonDialog|ShowAcquire|ShowSelect(?:Device|Items)|wiaaut|wiaacmgr|IWiaUIExtension', re.IGNORECASE), 'the scripting library, the wizard or the user interface of a driver'),
    ('WIA-DIALOG', re.compile(r'IWiaErrorHandler'), 'the error windows of a driver'),
    ('TWAIN', re.compile(r'twain|wiadss|DSM_Entry', re.IGNORECASE), 'a TWAIN source shows its own window'),
    ('PROGRAM', re.compile(r'powershell|scanimage|cmd\.exe|/bin/sh', re.IGNORECASE), 'another program'),
    ('PROGRAM', re.compile(r'QProcess(?!Environment)|CreateProcess|ShellExecute|WinExec|QDesktopServices|LaunchUri|LaunchFile'), 'the start of another program'),
    ('PROGRAM', re.compile(r'\b_?w?popen\s*\(|(?<![\w.>])_?w?system\s*\(|\bexec[lv][pe]*\s*\(|\bposix_spawnp?\s*\('), 'the start of another program'),
    ('PROGRAM', re.compile(r'RegisterEventCallbackProgram|LaunchApplicationForDevice'), 'a program started by Windows for an event of the scanner'),
    ('PROGRAM', re.compile(r'\bv?fork\b|\bSYS_(?:exec|v?fork|clone)|\b_?w?spawn[lv][pe]*\s*\('), 'the start of another program'),
    ('WINDOW', re.compile(r'\bnew\s+Q(?:\w*Dialog|Wizard)\b|\bQ(?:\w*Dialog|Wizard)\s+\w+\s*[;({]|\bpublic\s+Q(?:Dialog|Wizard)\b|\bQ(?:File|Input|Color|Font|Print|Progress)Dialog\b|\bQWizard\b|\bQErrorMessage\b'), 'a window of its own'),
    ('WINDOW', re.compile(r'\bOleUI\w+'), 'a window of the system'),
    ('WINDOW', re.compile(r'MessageBox|TaskDialog|DialogBox(?:Indirect)?Param|CreateDialogParam|CreateWindow(?:Ex)?[AW]?\b|IFile(?:Open|Save)?Dialog|Get(?:Open|Save)FileName[AW]?\s*\('), 'a window of the system'),
)

# The name, the only file, why. The transfer refuses the interface; the way with it, which marks each message as handled,
# stands behind a private constant
PLACED = (
    ('IWiaAppErrorHandler', 'Pdf4QtScanner/pdfwiascanner.cpp', 'Windows shows its error windows to an application, which has it'),
)

EXPECTATION = re.compile(r'EXPECT ([A-Z][A-Z-]*)')


def strip_comments(text, is_cmake):
    """The text without comments, their characters become spaces; the literals stay"""
    if is_cmake:
        return re.sub(r'#[^\n]*', lambda match: ' ' * len(match.group(0)), text)

    # A literal is matched first, so that "http://" begins no comment
    token = re.compile(r'R"(?P<mark>[^()\\\s]{0,16})\(.*?\)(?P=mark)"|"(?:\\.|[^"\\\n])*"|(?<![0-9A-Za-z_])\'(?:\\.|[^\'\\\n])*\'|//(?:\\\n|[^\n])*|/\*.*?(?:\*/|\Z)', re.DOTALL)
    return token.sub(lambda match: re.sub(r'[^\n]', ' ', match.group(0)) if match.group(0).startswith('/') else match.group(0), text)


def find(name, text):
    """\\returns the findings (line, group, found text, reason) of the file"""
    code = strip_comments(text.replace('\r\n', '\n'), os.path.basename(name) == 'CMakeLists.txt')
    result = []
    for group, expression, reason in FORBIDDEN:
        for match in expression.finditer(code):
            result.append((code.count('\n', 0, match.start()) + 1, group, match.group(0), reason))
    for word, place, reason in PLACED:
        if name != place:
            for match in re.finditer(word, code):
                result.append((code.count('\n', 0, match.start()) + 1, 'MISPLACED', word, '{}; only {}'.format(reason, place)))
    return sorted(set(result))


def read(path):
    with open(path, encoding='utf-8', errors='replace', newline='') as stream:
        return stream.read()


def scan(root, sources):
    """\\returns the findings (file, line, group, found text, reason), the patterns without a file and the count of the files"""
    findings = []
    missing = []
    files = set()
    for directory, pattern in sources:
        names = []
        for folder, _, entries in os.walk(os.path.join(root, *directory.split('/'))):
            relative = os.path.relpath(folder, root).replace(os.sep, '/')
            names += [relative + '/' + entry for entry in entries if fnmatch.fnmatchcase(entry, pattern)]
        if not names:
            missing.append('{}/{}'.format(directory, pattern))
        files.update(names)
    for name in sorted(files):
        findings += [(name,) + finding for finding in find(name, read(os.path.join(root, *name.split('/'))))]
    return findings, missing, len(files)


def self_test():
    """Each marked line of the probe snippets is found in its group and no other line; a gone folder is reported"""
    directory = os.path.dirname(os.path.abspath(__file__))
    probe = 'scanner_no_dialogs_probe'
    failures = []
    count = 0
    used = set()
    for name in sorted(os.listdir(os.path.join(directory, probe))):
        text = read(os.path.join(directory, probe, name)).replace('\r\n', '\n')
        found = {}
        for line, group, _, reason in find(name, text):
            found.setdefault(line, set()).add(group)
            used.add((group, reason))
        for number, line in enumerate(text.split('\n'), 1):
            expected = set(EXPECTATION.findall(line))
            count += len(expected)
            if found.get(number, set()) != expected:
                failures.append('{}:{} expected {}, found {}'.format(name, number, sorted(expected), sorted(found.get(number, set()))))
    for group, _, reason in FORBIDDEN:
        if (group, reason) not in used:
            failures.append('no snippet for {}: {}'.format(group, reason))

    # The allowed place of a name, and the sources, which moved
    for word, place, _ in PLACED:
        if find(place, 'class A : public {} {{}};'.format(word)):
            failures.append('{} is reported in {}'.format(word, place))
    _, missing, _ = scan(directory, ((probe, '*.cpp'), ('gone', '*.cpp')))
    if missing != ['gone/*.cpp']:
        failures.append('expected the missing gone/*.cpp, found {}'.format(missing))

    for failure in failures:
        print('FAIL: ' + failure)
    print('Self-test: {} marks, {} failures'.format(count, len(failures)))
    return 1 if failures or not count else 0


def main():
    parser = argparse.ArgumentParser(description='No window of the system or of a driver while the application scans')
    parser.add_argument('--root', default=os.path.dirname(os.path.dirname(os.path.abspath(__file__))), help='the working copy')
    parser.add_argument('--strict', action='store_true', help='exit code 1 when anything is found')
    parser.add_argument('--self-test', action='store_true', help='check the detection on the snippets UnitTests/scanner_no_dialogs_probe')
    arguments = parser.parse_args()
    if arguments.self_test:
        return self_test()

    findings, missing, count = scan(arguments.root, SOURCES)
    for name, line, group, text, reason in findings:
        print('{} {}:{} {} - {}'.format('MISPLACED' if group == 'MISPLACED' else 'FORBIDDEN ' + group, name, line, text.strip(), reason))
    for pattern in missing:
        print('MISSING {}: no such file, the gate watches nothing there'.format(pattern))
    print('Summary: {} files, {} findings, {} MISSING'.format(count, len(findings), len(missing)))
    return 1 if arguments.strict and (findings or missing) else 0


if __name__ == '__main__':
    sys.exit(main())
