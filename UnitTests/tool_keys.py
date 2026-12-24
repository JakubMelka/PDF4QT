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

"""The keys of the tools (Pdf4QtLibApp/sources/tools) against the lists of the dialog Keyboard shortcuts: a key in the
code and a key in the list must not drift apart.

Usage (only the standard library; run it with python -I):

    python -I UnitTests/tool_keys.py [--root <working copy>] [--strict] [--all]
    python -I UnitTests/tool_keys.py --self-test

Every token Qt::Key_<name> and QKeySequence::<standard key> of the .cpp files (comments and literals are skipped) is

- LISTED: it stands in a function, which gives keys to the list (LIST_FUNCTIONS: getKeyGroup, getKeyGroups, getPageKeys
  and so on - a handler which asks PDFAppToolKeyGroup::findKey has no key of its own), or in the table of the entries of
  Edit Content (.key = QKeySequence(...), .keys = { D::key(...) }), from which its list is made;
- REVIEWED: its function is in the table REVIEWED with exactly these keys and with the reason, why the list has no row
  of its own for them (a key of a common widget as the arrows in a list, a key listed by another function);
- OPEN: its file is in the table OPEN, the keys of the tool are not in the list yet (the package, which adds them);
- MISSING: none of these. A new key of a tool goes to its getKeyGroup(s), else to REVIEWED with the reason.

STALE is a row of a table without its key, function or file in the code. The exit code is 1 with --strict, when a
MISSING key or a STALE row is found, else 0. --all lists the reviewed keys and the open files too.

To process a tool: put its keys into PDFDocumentToolGUI::getKeyGroups (pdfapptoolkeys.h says how), remove its file from
OPEN and review what is MISSING then.

--self-test scans the snippets UnitTests/tool_keys_probe (never compiled) with the tables PROBE_REVIEWED and PROBE_OPEN
and compares every line marked "// EXPECT LISTED / REVIEWED / OPEN / MISSING"; a line without a mark has no key.
"""

import argparse
import importlib.util
import os
import re
import sys

DIRECTORY = 'Pdf4QtLibApp/sources/tools'

# The functions, whose keys are the list
LIST_FUNCTIONS = {'getKeyGroup', 'getKeyGroups', 'getPageKeys', 'getTypingPageKeys', 'getPageGroup', 'getRegionKeys', 'getArrows', 'getHorizontalArrows', 'getVerticalArrows'}

# The entries of the tables of Edit Content (PDFAppEditContentKeyTable makes the list of them)
LIST_ENTRY = re.compile(r'\.keys?\s*=\s*(?:\{\s*(?:D::key\([^)]*\)[\s,]*)*(?:D::key\([^)]*)?|QKeySequence\([^)]*)$')

KEY = re.compile(r'\bQt::Key_(\w+)|\bQKeySequence::([A-Z][a-zA-Z]+)\b(?!\s*\()')
NO_KEYS = {'NativeText', 'PortableText', 'SequenceFormat', 'SequenceMatch', 'StandardKey', 'NoMatch', 'PartialMatch', 'ExactMatch'}
EXPECTATION = re.compile(r'// EXPECT (\w+)')

ARROWS = 'Left Right Up Down'
TEXT_CURSOR = 'Left Right Up Down Home End PageUp PageDown'

# (file, function): (the keys, the reason)
REVIEWED = {
    # The shell and the table of the keys itself
    ('pdfdocumenttoolshell.cpp', 'PDFDocumentToolShell::enter'): ('Escape Return Enter', 'the actions of the shell: getKeyGroups of the shell lists Ctrl+Enter and Esc'),
    ('pdfdocumenttoolshell.cpp', 'PDFDocumentToolShell::getFixedShortcuts'): ('Escape Return Enter', 'what the window gives up for these actions'),
    ('pdfapptoolkeys.cpp', 'PDFAppToolKeyGroup::findKey'): ('Tab Backtab', 'Shift+Tab comes as Backtab'),

    # The pages Tools and the panels of the document: no tool is open there
    ('pdfappcollectiontoollist.cpp', 'PDFAppCollectionToolList::handleKey'): ('Up Down Home End Delete', 'the page of a collection, no tool'),
    ('pdfappdocumenttoolspanel.cpp', 'PDFAppDocumentToolsPanel::keyPressEvent'): ('Up Down Escape', 'the panel Tools of the toolbar of a document, no tool'),
    ('pdfapptoolcategorycard.cpp', 'PDFAppToolFocusGroup::moveFocus'): ('Up Down Left Right Home End', 'the arrows between the cards of the page Tools'),
    ('pdfapptoolcategorycard.cpp', 'PDFAppToolFocusGroup::findNeighbor'): ('Up Down Right', 'the arrows between the cards of the page Tools'),
    ('pdfapptoolcollectioneditor.cpp', 'PDFAppToolCollectionEditor::eventFilter'): ('Down', 'the dialog of a collection: from its search into its list'),
    ('pdfapptoolspage.cpp', 'PDFAppToolsPage::eventFilter'): ('Escape', 'the search of the page Tools'),
    ('pdfapptooldocumentchooser.cpp', 'PDFAppToolDocumentRow::keyPressEvent'): ('Up Down', 'a list in a dialog'),

    # The shared parts
    ('pdfapptoolbeforeafteroverlay.cpp', 'PDFAppToolBeforeAfterOverlay::keyPressEvent'): ('Left', 'the direction of the key found in getKeyGroup'),
    ('pdfapptoolcropoverlay.cpp', 'PDFAppCropOverlay::keyPressEvent'): (ARROWS, 'the directions of the keys found in getKeyGroup'),
    ('pdfapptoolpagegrid.cpp', 'PDFAppToolPageGridView::keyPressEvent'): ('Select', 'the key Select of a remote control as Space'),
    ('pdfapptoolinputrow.cpp', 'PDFAppToolInputRow::keyPressEvent'): ('Up Space Return Enter Escape',
        'Up: the direction of the key found in getKeyGroup; Space and Enter press the focused row as every button, Esc ends its drag'),

    # Compress
    ('pdfapptoolgui_compress.cpp', 'PDFAppToolGUICompress::eventFilter'): ('Space Return Enter', 'Space and Enter press the focused button Custom... as every button'),

    # Organize Pages, Create & Convert, Add Page Numbers
    ('pdfappmanagecanvas.cpp', 'PDFAppManageCanvas::eventFilter'): ('Escape', 'Esc in the field Search pages clears it as everywhere in the tool (getKeyGroups of Manage Pages)'),
    ('pdfapptoolgui_manage.cpp', 'PDFAppManageToolGUIHelper::getKeys'): ('A C Delete F2 F4 F6 G I L M Minus O Plus R S V X',
        'the table of the keys, from which getKeyGroups makes the list; Delete is a key of the pages (PDFAppToolMergePageView::getKeyGroup)'),
    ('pdfapptoolgui_images.cpp', 'PDFAppImagesToPdfToolGUIHelper::getAddFilesKeys'): ('I', 'the key, which getKeyGroups lists'),
    ('pdfapptoolgui_images.cpp', 'PDFAppImagesToPdfToolGUIHelper::getPasteKeys'): ('Paste', 'the key, which getKeyGroups lists'),
    ('pdfapptoolgui_insert.cpp', 'PDFAppInsertToolGUIHelper::getPdfKeys'): ('I', 'getKeyActions, from which getKeyGroups makes the list'),
    ('pdfapptoolgui_insert.cpp', 'PDFAppInsertToolGUIHelper::getImageKeys'): ('I', 'getKeyActions, from which getKeyGroups makes the list'),
    ('pdfapptoolgui_insert.cpp', 'PDFAppInsertToolGUIHelper::getBlankKeys'): ('I', 'getKeyActions, from which getKeyGroups makes the list'),
    ('pdfapptoolgui_insert.cpp', 'PDFAppInsertToolGUIHelper::getPasteKeys'): ('Paste', 'getKeyActions, from which getKeyGroups makes the list'),
    ('pdfapptoolgui_merge.cpp', 'PDFAppMergeToolGUIHelper::getAddFilesKeys'): ('I', 'the key, which getKeyGroups lists'),
    ('pdfapptoolgui_merge.cpp', 'PDFAppMergeToolGUIHelper::getPasteKeys'): ('Paste', 'the key, which getKeyGroups lists'),
    ('pdfapptoolmergeview.cpp', 'PDFAppToolMergePageView::keyPressEvent'): (ARROWS + ' Home End PageUp PageDown Escape',
        'the directions of the keys found in getKeyGroup; Esc ends the drag of the pages'),
    ('pdfapptoolmergeview.cpp', 'PDFAppToolMergeDetailsView::keyPressEvent'): ('Up Escape', 'Up: the direction of the key found in getKeyGroup; Esc ends the drag of the rows'),
    ('pdfapptoolinsertstrip.cpp', 'PDFAppInsertPositionStrip::keyPressEvent'): ('Up Right PageDown', 'the directions of the keys found in getKeyGroup'),
    ('pdfapptoolgui_split.cpp', 'PDFAppSplitToolGUI::eventFilter'): ('Select', 'the key Select of a remote control as Space'),
    ('pdfapptoolgui_blank.cpp', 'PDFAppBlankToolGUI::eventFilter'): ('Up PageUp', 'the directions of the keys found in getKeyGroup'),
    ('pdfapptoolgui_audiobook.cpp', 'PDFAppToolGUIAudioBook::eventFilter'): ('Up', 'the direction of the key found in getKeyGroup'),
    ('pdfapppagenumberoverlay.cpp', 'PDFAppPageNumberOverlay::keyPressEvent'): (ARROWS, 'the directions of the keys found in getKeyGroup'),
    ('pdfapptoolgui_pagenumbers.cpp', 'PDFAppPageNumberPositionGrid::keyPressEvent'): (ARROWS + ' Space Return Enter', 'the arrows and Space in the menu Position, as in a group of radio buttons'),

    # Protect & Sign, Optimize, Review & Inspect
    ('pdfapptooldrawingpart.cpp', 'PDFAppToolDrawingElementList::eventFilter'): ('Delete', 'the button Remove of a row; Remove the element (getKeyGroups of the drawing part)'),
    ('pdfapptoolgui_redact.cpp', 'PDFAppToolRedactOverlay::keyPressEvent'): ('Escape', 'Esc ends the drag of an area, then it is the One step back of the shell'),
    ('pdfapptoolimagecomparison.cpp', 'PDFAppToolImageComparisonView::keyPressEvent'): (ARROWS, 'the directions of the keys found in getKeyGroup'),
    ('pdfapptoolgui_objectinspector.cpp', 'PDFAppObjectContentsView::keyPressEvent'): ('Copy', 'Copy the selection or everything (getKeyGroups of the tool)'),
    ('pdfapptoolgui_objectinspector.cpp', 'PDFAppObjectContentsView::contextMenuEvent'): ('Copy SelectAll', 'the keys shown in the context menu (getKeyGroups of the tool)'),

    # Recognize Text and Prepare Scanned Pages (their table is PDFAppOcrKeys::getKeyGroup)
    ('pdfappocrcanvas.cpp', 'PDFAppOcrCanvasPart::handleViewKey'): ('Equal Plus', 'the key = is the key + without Shift'),
    ('pdfappocrpagedelegate.cpp', 'PDFAppOcrPageListView::keyPressEvent'): ('Select', 'the key Select of a remote control as Space'),
    ('pdfappocrperspective.cpp', 'PDFAppOcrPerspectiveHelper::getArrowStep'): (ARROWS, 'the directions of the keys found in PDFAppOcrKeys'),
    ('pdfappocrregionmodes.cpp', 'PDFAppOcrRegionModesHelper::getArrowStep'): (ARROWS, 'the directions of the keys found in PDFAppOcrKeys'),
    ('pdfappocrwordsmodes.cpp', 'PDFAppOcrWordsModesHelper::getArrowStep'): (ARROWS, 'the directions of the keys found in PDFAppOcrKeys'),
    ('pdfappocrwordsmodes.cpp', 'PDFAppOcrEditBoxMode::keyPress'): ('Left Right Up', 'the directions of the keys found in PDFAppOcrKeys'),
    ('pdfappocrtablesort.cpp', 'PDFAppOcrTableSort::sortByKey'): (ARROWS,
        'Ctrl+arrows in the table of Prepare Scanned Pages (PDFAppOcrKeys); Alt+arrows in the dialog of the language models'),
    ('pdfappocrreviewfield.cpp', 'PDFAppOcrReviewFieldHelper::isCopyKey'): ('Copy Cut', 'a field of a text: the copy asks the permission of the document'),
    ('pdfappocrreviewpart.cpp', 'PDFAppOcrReviewPart::isRefusedCopyKey'): ('Copy Cut', 'a field of a text: the copy asks the permission of the document'),
    ('pdfappocrreviewpart.cpp', 'PDFAppOcrReviewPartHelper::isPlainEscape'): ('Escape', 'Esc in a field gives its text back'),
    ('pdfappocrwords.cpp', 'PDFAppOcrWordField::keyPressEvent'): ('Copy Cut', 'a field of a text: the copy asks the permission of the document'),
    ('pdfappocrwords.cpp', 'PDFAppOcrWordsHelper::isPlainEscape'): ('Escape', 'Esc closes the field of the word'),
    ('pdfappocrlanguagesmenu.cpp', 'PDFAppOcrLanguagesPanel::eventFilter'): ('Up Down Return Enter Escape',
        'Alt+Up and Alt+Down are in PDFAppOcrKeys; Enter, Esc and Down in the search go to the list and back'),
    ('pdfappocrpagesettings.cpp', 'PDFAppOcrPageLanguagesPanel::eventFilter'): ('Up Down Return Enter Escape',
        'Alt+Up and Alt+Down are in PDFAppOcrKeys; Enter, Esc and Down in the search go to the list and back'),
    ('pdfappocrcompressionpreview.cpp', 'PDFAppOcrCompressionComparison::keyPressEvent'): ('Left Right Home End', 'the dialog of the compression'),
    ('pdfappocrcompressionpreview.cpp', 'PDFAppOcrCompressionPreviewDialog::keyPressEvent'): ('PageUp PageDown Return Enter', 'the dialog of the compression'),
    ('pdfapptoolgui_ocr.cpp', 'PDFAppToolGUIOcr::getKeyText'): ('Space Escape', 'the range of the keys, which write a character'),
    ('pdfapppreparecanvas.cpp', 'PDFAppPreparePageCanvas::keyPressEvent'): (ARROWS + ' BracketLeft BracketRight BraceLeft BraceRight Equal Plus Escape',
        'the directions of the keys in PDFAppOcrKeys, { } and = as [ ] and + of other keyboards; Esc ends a drag'),

    # Edit Content: the canvas
    ('pdfappeditcontentview.cpp', 'PDFAppEditContentViewHelper::isModifierKey'): ('Shift Control Alt Meta', 'a modifier alone'),
    ('pdfappeditcontentview.cpp', 'PDFAppEditContentView::isCanvasKey'): (ARROWS + ' Return Enter Delete Backspace', 'the filter of the keys, which the tools get (getPageGroup, getPageKeys)'),
    ('pdfappeditcontentview.cpp', 'PDFAppEditContentView::event'): ('Tab Backtab', 'Next object, Previous object (getPageGroup)'),
    ('pdfappeditcontentview.cpp', 'PDFAppEditContentView::focusNextPrevChild'): ('Tab Backtab', 'Next object, Previous object (getPageGroup)'),
    ('pdfappeditcontentview.cpp', 'PDFAppEditContentView::keyPressEvent'): ('Escape', 'while a text is typed, every key but Esc goes to it; Esc is in getPageGroup'),
    ('pdfappeditcontentview.cpp', 'PDFAppEditContentView::keyReleaseEvent'): ('Escape', 'while a text is typed, every key but Esc goes to it; Esc is in getPageGroup'),
    ('pdfappeditcontenttools.cpp', 'PDFAppEditContentSelectTool::keyPress'): (ARROWS + ' Delete Backspace Return Enter', 'getPageGroup; Delete and Backspace as the command Delete'),
    ('pdfappeditcontenttools_nodes.cpp', 'PDFAppEditContentNodeTool::keyPress'): (ARROWS + ' Tab Backtab Delete Backspace', 'getPageKeys of the tool'),
    ('pdfappeditcontenttools_shapes.cpp', 'PDFAppEditContentShapeTool::keyPress'): ('Return Enter', 'getPageKeys of the tool'),
    ('pdfappeditcontenttools_shapes.cpp', 'PDFAppEditContentPenTool::keyPress'): ('Return Enter Backspace', 'getPageKeys of the tool'),
    ('pdfappeditcontenttools_image.cpp', 'PDFAppEditContentImageCropTool::keyPress'): ('Return Enter', 'getPageKeys of the tool'),
    ('pdfappeditcontenttools_text.cpp', 'PDFAppEditContentTextTool::keyPress'): ('Return Enter Escape', 'getPageKeys of the tool; Esc is in getPageGroup'),
    ('pdfappeditcontenttools_text.cpp', 'PDFAppEditContentTextEditTool::keyPress'): ('Escape', 'Esc is in getPageGroup'),
    ('pdfappeditcontenttools_shading.cpp', 'PDFAppEditContentShadingTool::keyPress'): (ARROWS + ' Tab Backtab',
        'the handles of a shading are a part of the walk of the objects and of the moving by the arrows (getPageGroup)'),
    ('pdfappeditcontenttextedit.cpp', 'PDFAppEditContentTextEditor::keyPress'): (TEXT_CURSOR + ' Backspace Delete Return Enter Tab Backtab', 'getTypingPageKeys, the rest as in every field'),
    ('pdfappeditcontentkeyboard.cpp', 'PDFAppEditContentKeyboard::getCommandKeyReason'): ('Space Escape', 'the bounds of the keys with a character, no key of its own'),
    ('pdfappeditcontenttextedit.cpp', 'PDFAppEditContentTextEditor::getCommandKey'): ('Copy Cut Paste SelectAll', 'the keys of the commands of the application (the shortcuts of the user)'),
    ('pdfappeditcontentitems.cpp', 'PDFAppEditContentTypingItem::isTypingKey'): (TEXT_CURSOR + ' Backspace Delete Return Enter Tab Backtab Escape', 'typing in a text, as in every field'),
    ('pdfappeditcontentaccessibleobjects.cpp', 'PDFAppEditContentAccessibleObject::keyBindingsForAction'): ('Return F10', 'getPageGroup, for a screen reader'),
    ('pdfappeditcontentaccessibleobjects.cpp', 'PDFAppEditContentAccessibleObjectsData::runAction'): ('Return', 'the action of a screen reader sent as the key'),

    # Edit Content: the rules of its key table
    ('pdfappeditcontentregistry.cpp', 'PDFAppEditContentKeyTable::getReservedCanvasKeys'): (ARROWS + ' Return Enter Delete Backspace Tab Backtab Escape Space', 'the keys no entry may take'),
    ('pdfappeditcontentregistry.cpp', 'PDFAppEditContentKeyTable::getShellKeys'): ('Return Enter Escape', 'the keys no entry may take'),
    ('pdfappeditcontentregistry.cpp', 'PDFAppEditContentKeyTable::check'): ('F1 F35', 'the range of the function keys'),
    ('pdfappeditcontentmenus.cpp', 'PDFAppEditContentMenus::getShownKey'): ('Delete', 'the key shown in a menu without the application (a test)'),

    # Edit Content: its panels, cards and dialogs
    ('pdfappeditcontentcards_appearance.cpp', 'PDFAppEditContentFillAndStrokeCard::eventFilter'): (TEXT_CURSOR, 'the arrows in a row of swatches, a combo box'),
    ('pdfappeditcontentcards_appearance.cpp', 'PDFAppEditContentFillAndStrokeCard::moveSwatchFocus'): ('Left Right Up Down Home End', 'the arrows in a row of swatches'),
    ('pdfappeditcontentcards_groups.cpp', 'PDFAppEditContentSharedContentCard::eventFilter'): (ARROWS, 'the arrows in a group of radio buttons'),
    ('pdfappeditcontentcards_tag.cpp', 'PDFAppEditContentTagCard::eventFilter'): ('Escape', 'Esc in a field gives its text back'),
    ('pdfappeditcontentfind.cpp', 'PDFAppEditContentFindPanel::keyPressEvent'): ('Return Enter Escape', 'Enter in the field of the search, Esc closes its panel'),
    ('pdfappeditcontentpanels_layers.cpp', 'PDFAppEditContentLayersTab::eventFilter'): ('Escape Return Enter', 'the field of the name of a layer'),
    ('pdfappeditcontentpanels_objects.cpp', 'PDFAppEditContentObjectsPanel::eventFilter'): ('Delete Return Enter F2',
        'the tree Objects: Delete and Enter as on the page (getPageGroup, the command Delete), F2 does nothing'),
}

# Files, whose keys are not in the list yet: the package, which adds them (GUI_overhaul/phase2_briefs/
# shortcuts_dialog_brief.md): KT1 - Organize Pages, Create & Convert without OCR, Add Page Numbers; KT2 - Protect & Sign,
# Optimize without Compress, Review & Inspect, the three tools of Recognize Text.
OPEN = {
}

# The tables of the self test
PROBE_REVIEWED = {
    ('probe.cpp', 'PDFProbeList::keyPressEvent'): ('Up Down', 'the arrows of a list'),
    ('probe.cpp', 'PDFProbeInline::keyPress'): ('Return', 'the key is listed by another function'),
}
PROBE_OPEN = {
    'probe_open.cpp': 'KT0',
}


def load_strip_code():
    """strip_code of nested_event_loops.py beside this script (python -I does not search the folder of the script)"""
    path = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'nested_event_loops.py')
    specification = importlib.util.spec_from_file_location('nested_event_loops', path)
    module = importlib.util.module_from_spec(specification)
    specification.loader.exec_module(module)
    return module.strip_code


class Key:
    def __init__(self, file, line, function, name, status, detail=''):
        self.file = file
        self.line = line
        self.function = function
        self.name = name
        self.status = status
        self.detail = detail


def function_of(headers):
    """The function of the open braces: 'PDFClass::name', of an inline function of a class of the .cpp the same; '' outside"""
    name = ''
    for header in reversed(headers):
        owner = re.match(r'(?:class|struct)\s+(?:\w+_EXPORT\s+)?(\w+)', header)
        if owner:
            return owner.group(1) + '::' + name if name else ''
        if name or re.search(r'\]\s*(?:\(|$)', header):
            # A lambda belongs to its function; the body of a function is no header of another one
            continue
        match = re.match(r'(?:[\w:<>,&*\s]*[\s&*])?((?:\w+::)*~?\w+)\s*\(', header)
        if match and match.group(1) not in ('if', 'for', 'while', 'switch', 'catch') and not header.startswith(('else', 'return')) and '=' not in header.split('(')[0]:
            name = match.group(1)
    return name


def headers_at(code, offsets):
    """The headers of the open braces (from the outer one) at each of the offsets (ascending): the text before the brace"""
    result = []
    stack = []
    start = 0
    wanted = iter(offsets)
    offset = next(wanted, None)
    for position, character in enumerate(code):
        while offset is not None and position == offset:
            result.append(list(stack))
            offset = next(wanted, None)
        if offset is None:
            break
        if character == '{':
            stack.append(re.sub(r'^(?:(?:public|protected|private)(?:\s+slots)?\s*:\s*|case\s[^:]*(?:::[^:]*)*:(?!:)\s*|default\s*:\s*)+', '', ' '.join(code[start:position].split())))
            start = position + 1
        elif character == '}':
            if stack:
                stack.pop()
            start = position + 1
        elif character == ';':
            start = position + 1
    return result


def scan(directory, reviewed, open_files):
    """\\returns the keys and the stale rows of the tables"""
    strip_code = load_strip_code()
    keys = []
    used = {}
    seen_files = set()
    for file in sorted(os.listdir(directory)):
        if not file.endswith('.cpp'):
            continue
        with open(os.path.join(directory, file), encoding='utf-8', errors='replace', newline='') as stream:
            code = strip_code(stream.read().replace('\r\n', '\n'))
        matches = [match for match in KEY.finditer(code) if (match.group(1) or match.group(2)) not in NO_KEYS]
        for match, headers in zip(matches, headers_at(code, [match.start() for match in matches])):
            name = match.group(1) or match.group(2)
            line = code.count('\n', 0, match.start()) + 1
            if file in open_files:
                seen_files.add(file)
                keys.append(Key(file, line, '', name, 'OPEN', open_files[file]))
                continue
            function = function_of(headers)
            if function.split('::')[-1] in LIST_FUNCTIONS or LIST_ENTRY.search(code[code.rfind('\n', 0, match.start()) + 1:match.start()]):
                keys.append(Key(file, line, function, name, 'LISTED'))
            elif (file, function) in reviewed and name in reviewed[(file, function)][0].split():
                used.setdefault((file, function), set()).add(name)
                keys.append(Key(file, line, function, name, 'REVIEWED', reviewed[(file, function)][1]))
            else:
                keys.append(Key(file, line, function, name, 'MISSING'))

    stale = ['OPEN {}: no key in the file'.format(file) for file in sorted(open_files) if file not in seen_files]
    for row, (names, _) in sorted(reviewed.items()):
        for name in names.split():
            if name not in used.get(row, set()):
                stale.append('REVIEWED {} {}: no key {}'.format(row[0], row[1], name))
    return keys, stale


def self_test():
    """The marks of the probe snippets against the scan, and the stale rows of tables with a row too many"""
    directory = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'tool_keys_probe')
    failures = []
    keys, stale = scan(directory, PROBE_REVIEWED, PROBE_OPEN)
    failures += ['unexpected stale row: ' + row for row in stale]
    found = {}
    for key in keys:
        found.setdefault((key.file, key.line), set()).add(key.status)
    count = 0
    for file in sorted(os.listdir(directory)):
        with open(os.path.join(directory, file), encoding='utf-8') as stream:
            for number, line in enumerate(stream.read().split('\n'), 1):
                match = EXPECTATION.search(line)
                expected = {match.group(1)} if match else set()
                count += 1 if match else 0
                if found.get((file, number), set()) != expected:
                    failures.append('{}:{} expected {}, found {}'.format(file, number, sorted(expected), sorted(found.get((file, number), set()))))

    more_reviewed = dict(PROBE_REVIEWED)
    more_reviewed[('probe.cpp', 'PDFProbeList::keyPressEvent')] = ('Up Down End', 'a key, which is gone')
    more_reviewed[('probe.cpp', 'PDFProbeList::gone')] = ('Tab', 'a function, which is gone')
    _, stale = scan(directory, more_reviewed, dict(PROBE_OPEN, **{'gone.cpp': 'KT0'}))
    if len(stale) != 3:
        failures.append('expected 3 stale rows, found {}'.format(stale))

    for failure in failures:
        print('FAIL: ' + failure)
    print('Self-test: {} marked lines, {} failures'.format(count, len(failures)))
    return 1 if failures or not count else 0


def main():
    parser = argparse.ArgumentParser(description='The keys of the tools against the lists of the dialog Keyboard shortcuts')
    parser.add_argument('--root', default=os.path.dirname(os.path.dirname(os.path.abspath(__file__))), help='the working copy')
    parser.add_argument('--strict', action='store_true', help='exit code 1 when a MISSING key or a STALE row is found')
    parser.add_argument('--all', action='store_true', help='also the reviewed keys and the open files')
    parser.add_argument('--self-test', action='store_true', help='check the detection on the snippets UnitTests/tool_keys_probe')
    arguments = parser.parse_args()
    if arguments.self_test:
        return self_test()

    keys, stale = scan(os.path.join(arguments.root, *DIRECTORY.split('/')), REVIEWED, OPEN)
    shown = {}
    for key in keys:
        if key.status == 'MISSING' or (arguments.all and key.status in ('REVIEWED', 'OPEN')):
            shown.setdefault((key.status, key.file, key.function, key.detail), []).append(key)
    for (status, file, function, detail), group in sorted(shown.items()):
        print('{} {}:{} {}: {}{}'.format(status, file, group[0].line, function, ' '.join(sorted({key.name for key in group})), ' - ' + detail if detail else ''))
    for row in stale:
        print('STALE ' + row)

    counts = {status: sum(1 for key in keys if key.status == status) for status in ('LISTED', 'REVIEWED', 'OPEN', 'MISSING')}
    print('Summary: {} LISTED, {} REVIEWED, {} OPEN in {} files, {} MISSING, {} STALE'.format(counts['LISTED'], counts['REVIEWED'], counts['OPEN'], len(OPEN), counts['MISSING'], len(stale)))
    return 1 if arguments.strict and (counts['MISSING'] or stale) else 0


if __name__ == '__main__':
    sys.exit(main())
