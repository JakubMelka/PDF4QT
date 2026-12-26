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

#ifndef PDFFILERENAME_H
#define PDFFILERENAME_H

#include "pdfglobal.h"

#include <QString>

namespace pdf
{

/// A RENAME OF A FILE THAT NEVER REPLACES AND NEVER COPIES (R13a-2): the commit of the files of a run without a review
/// (PDFOCRBatchCommit) and of an export (PDFOCRExportJob) put a complete temporary file onto its final name with it.
///
/// QFile::rename is NOT used for that: its check of an existing target follows a symbolic link (a dangling link has no
/// file id, so the check passes), and when the native rename fails it falls back to a copy whose last step is a
/// QSaveFile of the target - which resolves a link at the target and commits by a rename that replaces. A dangling link
/// at an output name would make the run write the output where the link points.
///
/// rename never copies and never writes through a link. What each system guarantees:
///   - Windows: ONE call, MoveFileExW without MOVEFILE_REPLACE_EXISTING and without MOVEFILE_COPY_ALLOWED (another
///     volume fails): an existing target is never replaced (R13d-3: this branch is unchanged);
///   - POSIX, in steps, each next one only when the step before was refused for another reason than an existing name
///     (EEXIST is TargetExists at every step):
///       1. the rename without a replace: Linux renameat2 with RENAME_NOREPLACE, macOS renamex_np with RENAME_EXCL
///          (another POSIX system has none) - atomic, never replaces;
///       2. link + unlink, for a kernel or a file system without step 1 (ENOSYS, EINVAL, ENOTSUP, EPERM of a filter of
///          the calls): link refuses an existing name (also a dangling link) atomically; the source is unlinked only
///          after the new name exists - when that unlink fails, the new name is removed again (nothing changed,
///          Failed); when that removal fails too, both names stay on the one file: Renamed (the target has the
///          content of the source), the source name is left over;
///       3. lstat + rename, for a file system with no hard links either (link fails with EPERM, ENOSYS, EOPNOTSUPP,
///          ...): lstat sees a name that exists in any form without following it (TargetExists), then the plain
///          rename (it replaces a link itself, never writes through it).
///     THE RESIDUE: on a file system with neither step 1 nor hard links, a target that appears between the lstat and
///     the rename of step 3 is replaced.
/// A name that exists in any form - a file, a folder, a symbolic link (dangling or not), a junction - is TargetExists
/// and nothing changes. Any other refusal of the system is Failed and nothing changes, but for the left-over source
/// name of step 2 above.
///
/// isLink asks without following: a symbolic link (also dangling) or a junction. The callers refuse such a target
/// before they write and again right before the rename (a link can appear between the two).
///
/// Thread: any (no state). Bounded: at most five calls of the system (step 1, link, two unlinks, or lstat + rename).
class PDF4QTLIBCORESHARED_EXPORT PDFFileRename
{
public:
    PDFFileRename() = delete;

    enum class Result
    {
        Renamed,        ///< \p source has the name \p target now
        TargetExists,   ///< Something of the name \p target exists: nothing was changed
        Failed          ///< The system refused the rename (another volume, the rights, a missing source): nothing was changed
    };

    /// Renames \p source to \p target (see the class); both are absolute names of the same folder or volume
    static Result rename(const QString& source, const QString& target);

    /// \p fileName is a symbolic link (also a dangling one) or a junction, asked without following it
    static bool isLink(const QString& fileName);
};

}   // namespace pdf

#endif // PDFFILERENAME_H
