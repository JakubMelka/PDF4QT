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

#ifndef PDFOCRBATCHPLANNER_H
#define PDFOCRBATCHPLANNER_H

#include "pdfglobal.h"
#include "pdfdocument.h"
#include "pdfocrbatchjob.h"

#include <QCoreApplication>
#include <QHash>
#include <QString>
#include <QStringList>

#include <optional>
#include <vector>

namespace pdf
{

class PDFOperationControl;

/// THE WORKS OF THE BATCH OFF THE THREAD OF THE JOB (stage O6, package BATCHCORE): the scan of a folder, the plan of
/// the outputs and the read of one input. Pure functions of plain data - no QObject, no pointer into the job - each
/// called in a work of a PDFOCRTaskRunner of PDFOCRBatchJob, each asking its control once per entry, per file or per
/// output. PDFOCRBatchJob is the only caller; the rules they keep are those of pdfocrbatchjob.h.
class PDF4QTLIBCORESHARED_EXPORT PDFOCRBatchPlanner
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFOCRBatchPlanner)

public:
    PDFOCRBatchPlanner() = delete;

    /// "Add Folder…" (see PDFOCRBatchJob): the regular files with the suffix ".pdf" (compared without case) of
    /// \p folder and of its subfolders down to \p depth levels (clamped to 0 - PDFOCRBatchJob::MAXIMUM_FOLDER_DEPTH). A
    /// symbolic link, a junction and a shortcut below the folder is never followed nor listed (skippedLinks); at most
    /// PDFOCRBatchJob::MAXIMUM_FOLDER_ENTRIES entries are looked at and at most PDFOCRBatchJob::MAXIMUM_FILES files
    /// returned (isTruncated). The files are absolute cleaned paths sorted without case. Failed: the folder is no
    /// folder; Canceled: \p control said so (nothing is returned).
    static PDFOCRBatchFolderScan scanFolder(const QString& folder, int depth, const PDFOperationControl* control);

    /// Tighter bounds of one scan. A value over the bound of the application (the default of its field) is that bound
    /// and a value below zero is 0, so a caller can only make a scan smaller, never larger.
    struct FolderScanLimits
    {
        int maximumEntries = PDFOCRBatchJob::MAXIMUM_FOLDER_ENTRIES;    ///< Entries looked at in the whole scan (not per folder)
        int maximumFiles = PDFOCRBatchJob::MAXIMUM_FILES;               ///< Files returned
    };

    /// scanFolder with tighter bounds
    static PDFOCRBatchFolderScan scanFolder(const QString& folder, int depth, const FolderScanLimits& limits, const PDFOperationControl* control);

    /// What the plan reads: plain values copied in the thread of the job
    struct PlanInput
    {
        QStringList files;                  ///< The inputs of the list, in its order
        PDFOCRBatchPlan plan;               ///< The fields the job filled (settings, configuration, list generation, a block of the settings or the engine)
    };

    /// THE PLAN (see PDFOCRBatchJob::requestPlan): for each input its outputs (getOutputFileName), which of them exist,
    /// and - when the job found no block before - the blocks InvalidFolder (the chosen folder is no writable folder),
    /// OutputIsInput and OutputsCollide by the path keys (getPathKey; two hash sets, linear in the outputs). A plan
    /// without a block is Done; with a block it is Refused with the sentence of PDFOCRBatchJob::getBlockText and the
    /// first concerned outputs (at most PDFOCRBatchJob::MAXIMUM_LISTED_FILES). nullopt: canceled.
    static std::optional<PDFOCRBatchPlan> createPlan(const PlanInput& input, const PDFOperationControl* control);

    /// What the read of one input found
    struct ReadResult
    {
        /// The document; null = it cannot be used (needsPassword or errorText). Mutable: the job MOVES it out of the
        /// result its runner keeps until the next read, so no document outlives its file
        mutable PDFDocumentPointer document;
        bool needsPassword = false;         ///< The file is protected by a password, which a batch never asks
        QString errorText;                  ///< Why the file cannot be read
        int pageCount = -1;
    };

    /// Reads the whole file (as everywhere in the application) with an empty password; a password is never asked
    static ReadResult readDocument(const QString& fileName);

    /// PDFOCRBatchJob::getPathKey of \p absolute with the keys of its folders kept in \p folderKeys (one cache per call
    /// of addFiles or per plan): a file that is no link and has no "~" in its name (a short name of Windows) has the key
    /// of its canonical folder with its name - the folder is asked once, the file only whether it is a link. A link, a
    /// junction and a name with "~" are asked whole. Empty without a folder that exists.
    static QString getPathKey(const QString& absolute, QHash<QString, QString>* folderKeys);

    /// getPathKey of every name, in their order; the files are asked by several threads (stage O7: 10 000 names of one
    /// call of addFiles are 10 000 questions to the system, a network folder answers each of them slowly)
    static std::vector<QString> getPathKeys(const QStringList& absolute, QHash<QString, QString>* folderKeys);

private:
    /// The key of a path that has to be asked whole (a link, a junction, a name with "~"); null = the key is the one of
    /// its folder with its name (getFolderPathKey)
    static std::optional<QString> getWholePathKey(const QString& absolute);

    /// The key of the folder (kept in \p folderKeys) with the name of the file
    static QString getFolderPathKey(const QString& absolute, QHash<QString, QString>* folderKeys);
};

}   // namespace pdf

#endif // PDFOCRBATCHPLANNER_H
