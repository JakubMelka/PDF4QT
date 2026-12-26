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

#ifndef PDFSANELIBRARY_H
#define PDFSANELIBRARY_H

#include "pdf4qtscanner_export.h"

#include <sane/sane.h>

#include <QString>

#include <memory>

namespace pdf
{

/// The functions of the library of SANE, which PDFSaneScannerBackend calls. The library is loaded at run time and never
/// linked, so the declarations of its header give the types only. A test fills the table with its own functions.
///
/// Included by pdfsanescanner.cpp and by its test only, so the types of SANE stay out of the other headers.
struct PDF4QTSCANNERSHARED_EXPORT PDFSaneFunctions
{
    decltype(&::sane_init) init = nullptr;
    decltype(&::sane_exit) exit = nullptr;
    decltype(&::sane_get_devices) getDevices = nullptr;
    decltype(&::sane_open) open = nullptr;
    decltype(&::sane_close) close = nullptr;
    decltype(&::sane_get_option_descriptor) getOptionDescriptor = nullptr;
    decltype(&::sane_control_option) controlOption = nullptr;
    decltype(&::sane_get_parameters) getParameters = nullptr;
    decltype(&::sane_start) start = nullptr;
    decltype(&::sane_read) read = nullptr;
    decltype(&::sane_cancel) cancel = nullptr;

    /// The library of the system (the name with the version of its interface: the package of the developers is not needed)
    static constexpr const char* LIBRARY_NAME = "libsane.so.1";

    /// Loads the library and finds all functions; it calls none of them. The library stays in the process: its drivers
    /// may have threads.
    /// \param libraryName Name or path of the library
    /// \returns nullptr, when the library or one of its functions is missing
    static std::shared_ptr<const PDFSaneFunctions> load(const QString& libraryName);
};

}   // namespace pdf

#endif // PDFSANELIBRARY_H
