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

#include "pdfocrbatchplanner.h"
#include "pdfdocumentreader.h"
#include "pdfexecutionpolicy.h"
#include "pdfocrexportjob.h"
#include "pdfutils.h"

#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QHash>
#include <QSet>

#include <algorithm>
#include <deque>
#include <utility>

namespace pdf
{

PDFOCRBatchFolderScan PDFOCRBatchPlanner::scanFolder(const QString& folder, int depth, const PDFOperationControl* control)
{
    return scanFolder(folder, depth, FolderScanLimits(), control);
}

PDFOCRBatchFolderScan PDFOCRBatchPlanner::scanFolder(const QString& folder, int depth, const FolderScanLimits& limits, const PDFOperationControl* control)
{
    // No caller gets past the bounds of the application
    const int maximumEntries = qBound(0, limits.maximumEntries, PDFOCRBatchJob::MAXIMUM_FOLDER_ENTRIES);
    const int maximumFiles = qBound(0, limits.maximumFiles, PDFOCRBatchJob::MAXIMUM_FILES);

    PDFOCRBatchFolderScan scan;
    const QFileInfo root(folder);
    if (folder.isEmpty() || !root.isDir())
    {
        scan.outcome = PDFOCRPartOutcome::failed(tr("The folder %1 cannot be read.").arg(QDir::toNativeSeparators(folder)));
        return scan;
    }

    // The folder the user chose is taken as it is; below it nothing that points elsewhere is followed
    const int maximumDepth = qBound(0, depth, PDFOCRBatchJob::MAXIMUM_FOLDER_DEPTH);
    std::deque<std::pair<QString, int>> folders;
    folders.emplace_back(QDir::cleanPath(root.absoluteFilePath()), 0);
    int entries = 0;
    bool isDone = false;

    // Bounded by maximumEntries entries and maximumFiles files
    while (!folders.empty() && !isDone)
    {
        const auto [path, level] = folders.front();
        folders.pop_front();

        QDirIterator iterator(path, QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System, QDirIterator::NoIteratorFlags);
        while (iterator.hasNext())
        {
            if (PDFOperationControl::isOperationCanceled(control))
            {
                scan = PDFOCRBatchFolderScan();
                scan.outcome = PDFOCRPartOutcome{ PDFOCRPartStatus::Canceled, QString() };
                return scan;
            }

            if (entries >= maximumEntries)
            {
                scan.isTruncated = true;
                isDone = true;
                break;
            }
            ++entries;

            const QFileInfo entry = iterator.nextFileInfo();
            if (entry.isSymLink() || entry.isSymbolicLink() || entry.isJunction() || entry.isShortcut())
            {
                ++scan.skippedLinks;
                continue;
            }

            if (entry.isDir())
            {
                if (level < maximumDepth)
                {
                    folders.emplace_back(QDir::cleanPath(entry.absoluteFilePath()), level + 1);
                }
                continue;
            }

            if (entry.isFile() && entry.suffix().compare(QLatin1String("pdf"), Qt::CaseInsensitive) == 0)
            {
                if (scan.files.size() >= maximumFiles)
                {
                    scan.isTruncated = true;
                    isDone = true;
                    break;
                }
                scan.files << QDir::cleanPath(entry.absoluteFilePath());
            }
        }
    }

    // n log n in the files
    std::sort(scan.files.begin(), scan.files.end(), [](const QString& left, const QString& right)
    {
        const int compared = left.compare(right, Qt::CaseInsensitive);
        return compared != 0 ? compared < 0 : left < right;
    });
    scan.outcome = PDFOCRPartOutcome::done();
    return scan;
}

std::optional<PDFOCRBatchPlan> PDFOCRBatchPlanner::createPlan(const PlanInput& input, const PDFOperationControl* control)
{
    PDFOCRBatchPlan plan = input.plan;
    const PDFOCRBatchSettings& settings = plan.settings;

    // A block found by the job (the settings, the list, the engine and the models) is the answer
    if (plan.block != PDFOCRBatchBlock::None)
    {
        plan.outcome = PDFOCRPartOutcome::refused(PDFOCRBatchJob::getBlockText(plan.block));
        return plan;
    }

    // The chosen folder is a folder that can be written (the batch makes no folder)
    if (settings.folder == PDFOCRBatchSettings::Folder::Chosen)
    {
        const QFileInfo folder(settings.getOutputDirectory());
        if (!folder.isDir() || !folder.isWritable())
        {
            plan.block = PDFOCRBatchBlock::InvalidFolder;
            plan.outcome = PDFOCRPartOutcome::refused(PDFOCRBatchJob::getBlockText(plan.block));
            return plan;
        }
    }

    // THE RULE OF SECURITY_TODO 96: the key of every input in one set, the key of every output looked up in it and in
    // the keys of the outputs before it. Linear in the outputs (at most 5 per input); the disk is asked once per folder
    // and once per path that is a link (getPathKey with the cache of this plan).
    const std::vector<PDFOCRExportOptions::Format> formats = settings.getExportFormats();
    QHash<QString, QString> folderKeys;
    QSet<QString> inputKeys;
    inputKeys.reserve(input.files.size());
    for (const QString& fileName : input.files)
    {
        if (PDFOperationControl::isOperationCanceled(control))
        {
            return std::nullopt;
        }
        inputKeys.insert(getPathKey(fileName, &folderKeys));
    }

    QSet<QString> outputKeys;
    QStringList inputHits;
    QStringList collisionHits;
    plan.files.clear();
    plan.files.reserve(size_t(input.files.size()));
    plan.filesWithExistingOutputs = 0;
    plan.existingOutputNames.clear();

    for (qsizetype i = 0; i < input.files.size(); ++i)
    {
        if (PDFOperationControl::isOperationCanceled(control))
        {
            return std::nullopt;
        }

        const QString& fileName = input.files[i];
        PDFOCRBatchPlanFile file;
        file.fileIndex = int(i);
        if (settings.writeDocument)
        {
            file.documentFileName = PDFOCRBatchJob::getOutputFileName(fileName, settings, QStringLiteral("pdf"));
        }
        for (const PDFOCRExportOptions::Format format : formats)
        {
            file.exportFileNames.emplace_back(format, PDFOCRBatchJob::getOutputFileName(fileName, settings, PDFOCRExportJob::getFileSuffix(format)));
        }

        QStringList outputs;
        if (settings.writeDocument)
        {
            outputs << file.documentFileName;
        }
        for (const auto& [format, outputName] : file.exportFileNames)
        {
            Q_UNUSED(format);
            outputs << outputName;
        }

        for (const QString& output : outputs)
        {
            // An output without a name or a key (no folder that exists) is a folder that cannot be written
            const QString key = output.isEmpty() ? QString() : getPathKey(output, &folderKeys);
            if (key.isEmpty())
            {
                plan.block = PDFOCRBatchBlock::InvalidFolder;
                plan.blockFiles = QStringList({ QDir::toNativeSeparators(output.isEmpty() ? fileName : output) });
                plan.files.clear();
                plan.outcome = PDFOCRPartOutcome::refused(PDFOCRBatchJob::getBlockText(plan.block));
                return plan;
            }

            if (inputKeys.contains(key))
            {
                if (inputHits.size() < PDFOCRBatchJob::MAXIMUM_LISTED_FILES)
                {
                    inputHits << QDir::toNativeSeparators(output);
                }
            }
            else if (outputKeys.contains(key))
            {
                if (collisionHits.size() < PDFOCRBatchJob::MAXIMUM_LISTED_FILES)
                {
                    collisionHits << QDir::toNativeSeparators(output);
                }
            }
            outputKeys.insert(key);

            if (QFileInfo::exists(output))
            {
                file.existingOutputs << output;
            }
        }

        file.areAllOutputsExisting = !outputs.isEmpty() && file.existingOutputs.size() == outputs.size();
        if (!file.existingOutputs.isEmpty())
        {
            ++plan.filesWithExistingOutputs;
            for (const QString& existing : file.existingOutputs)
            {
                if (plan.existingOutputNames.size() < PDFOCRBatchJob::MAXIMUM_LISTED_FILES)
                {
                    plan.existingOutputNames << QFileInfo(existing).fileName();
                }
            }
        }
        plan.files.push_back(std::move(file));
    }

    // An output over an input first (a file of the user would be lost), then two outputs of one name. Whatever the
    // user would answer, the batch is not started; no output is renamed to avoid it.
    if (!inputHits.isEmpty() || !collisionHits.isEmpty())
    {
        plan.block = !inputHits.isEmpty() ? PDFOCRBatchBlock::OutputIsInput : PDFOCRBatchBlock::OutputsCollide;
        plan.blockFiles = !inputHits.isEmpty() ? inputHits : collisionHits;
        plan.outcome = PDFOCRPartOutcome::refused(PDFOCRBatchJob::getBlockText(plan.block));
        return plan;
    }

    plan.outcome = PDFOCRPartOutcome::done();
    return plan;
}

QString PDFOCRBatchPlanner::getPathKey(const QString& absolute, QHash<QString, QString>* folderKeys)
{
    const std::optional<QString> wholeKey = getWholePathKey(absolute);
    return wholeKey ? *wholeKey : getFolderPathKey(absolute, folderKeys);
}

std::vector<QString> PDFOCRBatchPlanner::getPathKeys(const QStringList& absolute, QHash<QString, QString>* folderKeys)
{
    // The questions to the system per file in parallel, each writes the element of its name; the cache of the folders
    // is used by this thread only
    std::vector<std::optional<QString>> wholeKeys(size_t(absolute.size()));
    PDFIntegerRange<size_t> range(0, wholeKeys.size());
    PDFExecutionPolicy::execute(PDFExecutionPolicy::Scope::Unknown, range.begin(), range.end(), [&absolute, &wholeKeys](size_t i)
    {
        wholeKeys[i] = getWholePathKey(absolute[qsizetype(i)]);
    });

    std::vector<QString> keys;
    keys.reserve(wholeKeys.size());
    for (size_t i = 0; i < wholeKeys.size(); ++i)
    {
        keys.push_back(wholeKeys[i] ? std::move(*wholeKeys[i]) : getFolderPathKey(absolute[qsizetype(i)], folderKeys));
    }
    return keys;
}

std::optional<QString> PDFOCRBatchPlanner::getWholePathKey(const QString& absolute)
{
    const QFileInfo info(absolute);
    if (info.isSymLink() || info.isJunction() || info.fileName().contains(QLatin1Char('~')))
    {
        return PDFOCRBatchJob::getPathKey(absolute);
    }
    return std::nullopt;
}

QString PDFOCRBatchPlanner::getFolderPathKey(const QString& absolute, QHash<QString, QString>* folderKeys)
{
    const QFileInfo info(absolute);
    const QString folder = info.absolutePath();
    auto it = folderKeys->find(folder);
    if (it == folderKeys->end())
    {
        it = folderKeys->insert(folder, QFileInfo(folder).isDir() ? PDFOCRBatchJob::getPathKey(folder) : QString());
    }
    if (it->isEmpty() || info.fileName().isEmpty())
    {
        return QString();
    }

    // The form of PDFOCRBatchJob::getPathKey: the canonical folder, its separator, the name in NFC and folded
    const QString name = info.fileName().normalized(QString::NormalizationForm_C).toCaseFolded();
    return it->endsWith(QLatin1Char('/')) ? *it + name : *it + QLatin1Char('/') + name;
}

PDFOCRBatchPlanner::ReadResult PDFOCRBatchPlanner::readDocument(const QString& fileName)
{
    ReadResult result;

    // A batch asks nothing: the empty password is tried by the security handler, a second one is never given
    auto passwordCallback = [](bool* ok) -> QString
    {
        *ok = false;
        return QString();
    };

    PDFDocumentReader reader(nullptr, passwordCallback, true, false);
    PDFDocument document = reader.readFromFile(fileName);
    switch (reader.getReadingResult())
    {
        case PDFDocumentReader::Result::OK:
            result.document = PDFDocumentPointer(new PDFDocument(std::move(document)));
            result.pageCount = int(result.document->getCatalog()->getPageCount());
            break;

        case PDFDocumentReader::Result::Canceled:
            result.needsPassword = true;
            break;

        case PDFDocumentReader::Result::Failed:
            result.errorText = tr("The file cannot be read: %1").arg(reader.getErrorMessage());
            break;
    }
    return result;
}

}   // namespace pdf
