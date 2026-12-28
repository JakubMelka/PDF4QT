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

#ifndef PDFJPEGERRORMANAGER_H
#define PDFJPEGERRORMANAGER_H

#include <QString>

#include <cstddef>
#include <cstdio>
#include <type_traits>

#include <jpeglib.h>
#include <setjmp.h>

namespace pdf
{

/// Error manager of libjpeg, internal header of the library. libjpeg ends by its function error_exit, which must not return. An
/// exception thrown there would go through the functions of C, which the compilers take for functions without exceptions (/EHsc), so
/// the function returns by longjmp to \p call, and the exception is thrown by the caller of \p call:
///
///     if (!errorManager.call([&]() { jpeg_read_header(&codec, TRUE); }))
///     {
///         throw PDFException(errorManager.getMessage());
///     }
///
/// Every function of libjpeg has to be called by \p call, except of jpeg_destroy_*, which does not fail and can be called also for a
/// zeroed codec. After an error the codec can only be destroyed. The object must not be moved, while a codec uses it.
class PDFJpegErrorManager
{
public:
    explicit PDFJpegErrorManager()
    {
        jpeg_std_error(&m_data.manager);
        m_data.manager.error_exit = &PDFJpegErrorManager::exitByError;
        m_data.manager.output_message = &PDFJpegErrorManager::ignoreMessage;
    }

    PDFJpegErrorManager(const PDFJpegErrorManager&) = delete;
    PDFJpegErrorManager& operator=(const PDFJpegErrorManager&) = delete;

    /// The manager for the codec (jpeg_common_struct::err)
    jpeg_error_mgr* get() { return &m_data.manager; }

    /// Calls the function, which calls libjpeg. After an error of libjpeg the rest of the function is left without the destructors, so
    /// the function (and the callbacks of the codec, while they call libjpeg) must not have an object with a destructor. It must
    /// not throw an exception. The calls cannot be nested.
    /// \returns false, if libjpeg ended by an error
    template<typename Function>
    bool call(const Function& function)
    {
        static_assert(std::is_trivially_destructible_v<Function>);

#if defined(_MSC_VER)
#pragma warning(push)
#pragma warning(disable: 4611) // setjmp in C++: no destructor is left out, see above
#endif
        if (setjmp(m_data.jump) != 0)
        {
            return false;
        }
#if defined(_MSC_VER)
#pragma warning(pop)
#endif

        function();
        return true;
    }

    /// Text of the error
    QString getMessage() const { return QString::fromLatin1(m_data.message); }

private:
#if defined(_MSC_VER)
#pragma warning(push)
#pragma warning(disable: 4324) // padding, jmp_buf is aligned to 16 bytes
#endif
    /// Its first member is the structure known by libjpeg
    struct Data
    {
        jpeg_error_mgr manager = { };
        jmp_buf jump = { };
        char message[JMSG_LENGTH_MAX] = { };
    };
#if defined(_MSC_VER)
#pragma warning(pop)
#endif
    static_assert(std::is_standard_layout_v<Data>);

    static void exitByError(j_common_ptr codec)
    {
        Data* data = reinterpret_cast<Data*>(codec->err);
        data->manager.format_message(codec, data->message);
        longjmp(data->jump, 1);
    }

    static void ignoreMessage(j_common_ptr) { }

    Data m_data;
};

}   // namespace pdf

#endif // PDFJPEGERRORMANAGER_H
