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

// No test looks for a real scanner: the search of the system goes past Qt, so testnetworkguard.cpp does not see it. The
// creation of the backend of the system ends the test program (PDFScannerBackendFactory::create); a test, which opens
// Scan to PDF, gives its context a fake scanner (testscannerbackend.h - the fixtures of the application give an empty
// one). The end of UnitTests/CMakeLists.txt adds this source to every test with the application, so a new test cannot
// forget it.

#include "pdfscannerbackend.h"

#include <QCoreApplication>

static void installTestScannerGuard()
{
    pdf::PDFScannerBackendFactory::setRealBackendRefused(true);
}

Q_COREAPP_STARTUP_FUNCTION(installTestScannerGuard)
