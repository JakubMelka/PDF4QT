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

#ifndef PDFOCRBATCHCOMMIT_H
#define PDFOCRBATCHCOMMIT_H

#include "pdfglobal.h"

#include <QCoreApplication>
#include <QString>
#include <QStringList>

#include <vector>

namespace pdf
{

/// THE FILES OF ONE INPUT OF A RUN WITHOUT A REVIEW IN TWO PHASES (stage O6; the pattern of the files of an export,
/// PDFOCRExportJob): every output (the PDF with the text layer and at most PDFOCRHeadlessRun::MAXIMUM_EXPORTS exports)
/// is written first under a temporary name BESIDE its target (createTemporaryName: a name no file has, in the folder
/// of the target, so the rename stays on one volume); the targets are not touched. commit() renames them onto their
/// targets only when all of them are complete:
///
///   - EVERY RENAME (onto the target, onto the backup and back) is PDFFileRename::rename: one call of the system that
///     refuses an existing name and never copies (R13a-2: never QFile::rename, whose copy fallback writes through a
///     link at the target). A target that is a link - a symbolic link, also a dangling one, or a junction, asked
///     without following it - is refused by getTargetRefusal and again right before the rename: nothing is written
///     through a link and no link is replaced;
///   - a target that exists and may not be replaced (replaceExisting false) is left as it is and named in
///     getKeptFiles; the rename refuses an existing target, so a file that appeared after the plan is not replaced
///     either - it is kept the same way, byte for byte;
///   - a target that may be replaced is renamed to a backup beside it first (<target>.<n>.old, the first free n of
///     MAXIMUM_BACKUP_NAMES), then the temporary file is renamed onto the target;
///   - WHEN A LATER RENAME FAILS AFTER AN EARLIER ONE SUCCEEDED: the targets renamed so far are removed again and their
///     backups renamed back, the temporary files are removed, commit returns false with the reason naming the target
///     that failed - every older output is as it was and no new file is left. A backup that cannot be renamed back is
///     named in the reason (the file is kept under that name, never removed);
///   - after a successful commit the backups are removed (finalize; a backup that cannot be removed is named in the
///     notice), or everything is put back (rollback: the owner was stopped between the commit and its end).
///
/// The destructor removes every temporary file that was not committed: a run that failed, was stopped or whose owner
/// is gone leaves no file of its own and no half file under a final name. A file the run did not create is never
/// removed. Plain data without a lock: one thread at a time (a work fills it and hands it over with its result -
/// PDFOCRTaskRunner annotates that hand-off; the owner commits it in its thread). Bounds: MAXIMUM_FILES entries.
class PDF4QTLIBCORESHARED_EXPORT PDFOCRBatchCommit
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFOCRBatchCommit)

public:
    PDFOCRBatchCommit() = default;
    ~PDFOCRBatchCommit();

    PDFOCRBatchCommit(const PDFOCRBatchCommit&) = delete;
    PDFOCRBatchCommit& operator=(const PDFOCRBatchCommit&) = delete;

    /// The PDF and one file per export format
    static constexpr int MAXIMUM_FILES = 5;

    /// The most backup names tried for one target
    static constexpr int MAXIMUM_BACKUP_NAMES = 1000;

    /// The most temporary names tried for one target
    static constexpr int MAXIMUM_TEMPORARY_NAMES = 100;

    /// A name beside \p target that no file has now ("<target>.tmp<12 hex digits>.part"); the file is not created.
    /// Empty when none was found.
    static QString createTemporaryName(const QString& target);

    /// Why \p fileName cannot be a target: a link (PDFFileRename::isLink: a symbolic link, also a dangling one, or a
    /// junction), a folder, a read-only file, a folder of the target that does not exist or is no folder (the run
    /// makes no folder). Empty = it can be written.
    static QString getTargetRefusal(const QString& fileName);

    /// The refusal of a target that is a link (getTargetRefusal)
    static QString getLinkText(const QString& fileName);

    /// Adds a target with the name of its temporary file (written by the caller after this call, so a file the
    /// caller leaves behind is removed). \returns false above MAXIMUM_FILES (nothing is added).
    bool add(const QString& temporaryFileName, const QString& targetFileName, bool replaceExisting);

    int getCount() const { return int(m_entries.size()); }

    /// R13a-3: the path key of the input of the run (PDFOCRBatchJob::getPathKey; empty = none). commit asks the key of
    /// every target again right before its rename and never writes nor replaces a target of this key - the commit
    /// fails with the reason and nothing new is left.
    void setProtectedKey(const QString& key) { m_protectedKey = key; }

    /// THE COMMIT (see the class). \returns false when a target could not be written (\p errorText says which and
    /// why); nothing new is left then and every replaced file is back. Called once.
    bool commit(QString* errorText);

    /// After a successful commit: the replaced files are removed. \p notice names a replaced file that could not be
    /// removed (it stays beside the target under its backup name); empty = none.
    void finalize(QString* notice);

    /// After a successful commit instead of finalize: the new files are removed and the replaced ones put back
    void rollback();

    /// The targets in place after the commit, in the order they were added (the PDF first)
    QStringList getWrittenFiles() const;

    /// The targets that existed and were not replaced
    QStringList getKeptFiles() const;

    /// Removes the temporary files that were not committed (bounded by the entries)
    void removeTemporaries();

private:
    struct Entry
    {
        QString temporary;
        QString target;
        QString backup;             ///< The replaced target, renamed (empty = nothing was replaced)
        bool replaceExisting = false;
        bool isCommitted = false;
        bool isKept = false;
    };

    /// A name beside \p fileName that is not taken (empty = none found)
    static QString getBackupName(const QString& fileName);

    /// The committed entries back: the new targets removed, their backups renamed back. \returns the backups that could
    /// not be renamed back
    QStringList undoCommitted();

    std::vector<Entry> m_entries;
    QString m_protectedKey;         ///< The path key of the input, never a target (empty = none)
    bool m_isCommitted = false;     ///< commit succeeded; finalize or rollback not called yet
};

}   // namespace pdf

#endif // PDFOCRBATCHCOMMIT_H
