// MIT License
//
// Copyright (c) 2018-2026 Jakub Melka and Contributors
//
// Permission is hereby granted, free of charge, to any person obtaining a copy
// of this software and associated documentation files (the "Software"), to deal
// in the Software without restriction, including without limitation the rights
// to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
// copies of the Software, and to permit persons to whom the Software is
// furnished to do so, subject to the following conditions:
//
// The above copyright notice and this permission notice shall be included in all
// copies or substantial portions of the Software.
//
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
// FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
// AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
// LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
// OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
// SOFTWARE.

// Edit Content, stage E4, package P43 (forms, groups, patterns, shading), the GUI: the isolation (the rows of the head
// of pdfappeditcontentisolation.h), the cards Shared content, Shading and Tiling pattern, the group rows of the card
// Transparency, the tool Shading, the service of the patterns (pdfappeditcontentisolation.*,
// pdfappeditcontentcards_groups.*).

#include "pdfappeditcontentcards_groups.h"
#include "pdfappeditcontentisolation.h"

#include <QtTest>

class AppToolContentGroupsTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void placeholder();
};

void AppToolContentGroupsTest::placeholder()
{
    // The package replaces this row by its rows (the skeleton of stage E4: the program, its build and its row in
    // arch/tests.md exist)
    QSKIP("The rows of this program are written by its package.");
}

QTEST_MAIN(AppToolContentGroupsTest)

#include "tst_apptoolcontentgroupstest.moc"
