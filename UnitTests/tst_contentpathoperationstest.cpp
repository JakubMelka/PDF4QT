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

// Edit Content, stage E3, package P34, the core (zadani_jadro.md 4.13): the operations with paths - the geometry
// (pdfcontentpathoperations.*) and the command (pdfcontentcommands_paths.*). The skeleton of the stage made the
// program and the row of the names; the rows the package writes are listed in the heads of those two headers.

#include <QtTest>

#include "pdfcontentcommands_paths.h"
#include "pdfcontentpathoperations.h"

using namespace pdf;

class ContentPathOperationsTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void operationNames();
    void placeholder();
};

void ContentPathOperationsTest::operationNames()
{
    // pdfcontentpathoperations.h and the contract of the command (pdfcontentcommands_paths.h): the value of the key
    // "operation" of the JSON of the command is one of "unite", "subtract", "intersect", "exclude" - lower case,
    // nothing else is an operation
    using Operations = PDFContentPathOperations;
    using Operation = PDFContentPathOperations::Operation;

    QCOMPARE(Operations::getOperationName(Operation::Unite), QByteArray("unite"));
    QCOMPARE(Operations::getOperationName(Operation::Subtract), QByteArray("subtract"));
    QCOMPARE(Operations::getOperationName(Operation::Intersect), QByteArray("intersect"));
    QCOMPARE(Operations::getOperationName(Operation::Exclude), QByteArray("exclude"));

    QVERIFY(Operations::getOperation("unite") == Operation::Unite);
    QVERIFY(Operations::getOperation("subtract") == Operation::Subtract);
    QVERIFY(Operations::getOperation("intersect") == Operation::Intersect);
    QVERIFY(Operations::getOperation("exclude") == Operation::Exclude);

    for (const char* name : { "", "Unite", "UNITE", "unite ", " unite", "union", "difference", "xor", "divide" })
    {
        QVERIFY2(!Operations::getOperation(name).has_value(), name);
    }
    QVERIFY(!Operations::getOperation(QByteArray()).has_value());
    QVERIFY(!Operations::getOperation(QByteArray("unite\0", 6)).has_value());
}

void ContentPathOperationsTest::placeholder()
{
    QSKIP("The operations with paths and their command come with package P34 of stage E3.");
}

QTEST_MAIN(ContentPathOperationsTest)

#include "tst_contentpathoperationstest.moc"
