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

#include "pdfgraphicskernelaccess.h"
#include "pdfgraphicskernel.h"

#include <QCoreApplication>
#include <QProcess>
#include <QtTest>

#include <cstdio>
#include <cstring>

using namespace pdf;

/// The kernels for the core library: the chosen instruction set is in the log
class GraphicsKernelAccessTest : public QObject
{
    Q_OBJECT

public:
    /// Work of the process started by the test: every message is written with its type
    static int runRequest();

private slots:
    void log_data();
    void log();

private:
    static void writeMessage(QtMsgType type, const QMessageLogContext& context, const QString& message);
};

void GraphicsKernelAccessTest::writeMessage(QtMsgType type, const QMessageLogContext& context, const QString& message)
{
    Q_UNUSED(context);
    std::printf("%s|%s\n", type == QtWarningMsg ? "warning" : type == QtInfoMsg ? "info" : "other", qPrintable(message));
}

int GraphicsKernelAccessTest::runRequest()
{
    qInstallMessageHandler(&GraphicsKernelAccessTest::writeMessage);
    const PDFGraphicsKernelTable* first = &PDFGraphicsKernelAccess::get();
    const PDFGraphicsKernelTable* second = &PDFGraphicsKernelAccess::get();
    return first == &PDFGraphicsKernel::get() && first == second ? 0 : 1;
}

void GraphicsKernelAccessTest::log_data()
{
    // The narrowest set of each processor is supported everywhere
    QTest::addColumn<QString>("request");
    QTest::addColumn<QByteArray>("expectedType");
    QTest::addColumn<QByteArrayList>("expectedTexts");
    QTest::newRow("no request") << QString() << QByteArray("info") << QByteArrayList({ "instruction set " });
    QTest::newRow("supported") << QString("scalar") << QByteArray("info") << QByteArrayList({ "instruction set scalar", "PDF4QT_GRAPHICS_KERNEL" });
    QTest::newRow("refused") << QString("avx1024") << QByteArray("warning") << QByteArrayList({ "instruction set ", "\"avx1024\"", "PDF4QT_GRAPHICS_KERNEL" });
}

void GraphicsKernelAccessTest::log()
{
    QFETCH(QString, request);
    QFETCH(QByteArray, expectedType);
    QFETCH(QByteArrayList, expectedTexts);

    // The choice is made once in a process
    QProcess process;
    QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
    environment.remove("PDF4QT_GRAPHICS_KERNEL");
    if (!request.isEmpty())
    {
        environment.insert("PDF4QT_GRAPHICS_KERNEL", request);
    }
    process.setProcessEnvironment(environment);
    process.start(QCoreApplication::applicationFilePath(), { "--request" });
    QVERIFY(process.waitForFinished(60000));
    QCOMPARE(process.exitStatus(), QProcess::NormalExit);
    QCOMPARE(process.exitCode(), 0);

    // One message, although the kernels were taken twice
    const QByteArrayList lines = process.readAllStandardOutput().trimmed().split('\n');
    QCOMPARE(lines.size(), 1);
    QVERIFY2(lines.front().startsWith(expectedType + "|"), lines.front().constData());
    for (const QByteArray& text : expectedTexts)
    {
        QVERIFY2(lines.front().contains(text), lines.front().constData());
    }

    const PDFGraphicsKernelSelection widest = PDFGraphicsKernel::getSelection();
    if (request.isEmpty() && widest.choice == PDFGraphicsKernelChoice::Widest)
    {
        QVERIFY2(lines.front().contains(PDFGraphicsKernel::getName(widest.set)), lines.front().constData());
    }
}

int main(int argc, char* argv[])
{
    if (argc == 2 && std::strcmp(argv[1], "--request") == 0)
    {
        return GraphicsKernelAccessTest::runRequest();
    }

    QCoreApplication application(argc, argv);
    GraphicsKernelAccessTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "tst_graphicskernelaccesstest.moc"
