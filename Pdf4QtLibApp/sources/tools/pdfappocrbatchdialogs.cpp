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

#include "pdfappocrbatchdialogs.h"
#include "pdfapplocale.h"
#include "pdfappocrresultcard.h"
#include "pdfappplaintext.h"
#include "pdfcomponentpanels.h"
#include "pdfthemeiconengine.h"

#include <QFileInfo>
#include <QVBoxLayout>

#include <algorithm>
#include <limits>

namespace pdf
{

/// Helpers of the texts of the batch
class PDFAppOcrBatchTextsHelper
{
public:
    PDFAppOcrBatchTextsHelper() = delete;

    /// A count of a %Ln text (bounded to int)
    static int toInt(qint64 value)
    {
        return int(std::clamp<qint64>(value, 0, std::numeric_limits<int>::max()));
    }

    static QString files(int count)
    {
        return count == 1 ? PDFAppOcrBatchTexts::tr("%Ln file", nullptr, count) : PDFAppOcrBatchTexts::tr("%Ln files", nullptr, count);
    }

    static QString pages(qint64 value)
    {
        const int count = toInt(value);
        return count == 1 ? PDFAppOcrBatchTexts::tr("%Ln page", nullptr, count) : PDFAppOcrBatchTexts::tr("%Ln pages", nullptr, count);
    }

    /// The output names of the settings in the order of the frames: the PDF, then the exports
    static QStringList getOutputNames(const PDFOCRBatchSettings& settings, bool isShort)
    {
        QStringList names;
        if (settings.writeDocument)
        {
            names << (isShort ? PDFAppOcrBatchTexts::tr("PDF") : PDFAppOcrBatchTexts::tr("PDF with text layer"));
        }
        for (const PDFOCRExportOptions::Format format : settings.getExportFormats())
        {
            switch (format)
            {
                case PDFOCRExportOptions::Format::Text:
                    names << PDFAppOcrBatchTexts::tr("TXT");
                    break;
                case PDFOCRExportOptions::Format::Hocr:
                    names << PDFAppOcrBatchTexts::tr("hOCR");
                    break;
                case PDFOCRExportOptions::Format::Alto:
                    names << PDFAppOcrBatchTexts::tr("ALTO");
                    break;
                case PDFOCRExportOptions::Format::Tsv:
                    names << PDFAppOcrBatchTexts::tr("TSV");
                    break;
            }
        }
        return names;
    }
};

QString PDFAppOcrBatchTexts::getNoneText()
{
    return QStringLiteral("–");
}

QString PDFAppOcrBatchTexts::getFileName(const QString& path)
{
    // Every caller puts the name into a sentence: it is isolated (R13b-11), so a bidirectional control in the name
    // (U+202E) does not reorder the rest of the sentence
    return PDFAppPlainText::isolate(elideName(QFileInfo(path).fileName(), MAXIMUM_NAME_LENGTH));
}

QString PDFAppOcrBatchTexts::elideName(const QString& name, int maximumLength)
{
    const int length = qMax(maximumLength, 5);
    if (name.size() <= length)
    {
        return name;
    }

    // The start and the end stay (the end says the suffix); "…" in the middle. A cut never splits a surrogate pair (a
    // character outside of the BMP): the part shrinks by its half instead
    int left = (length - 1) / 2;
    int right = length - 1 - left;
    if (left > 0 && name.at(left - 1).isHighSurrogate())
    {
        --left;
    }
    if (right > 0 && name.at(name.size() - right).isLowSurrogate())
    {
        --right;
    }
    return name.left(left) + QStringLiteral("…") + name.right(right);
}

QString PDFAppOcrBatchTexts::joinNames(const QStringList& names, int moreCount)
{
    if (names.isEmpty())
    {
        return QString();
    }
    if (moreCount > 0)
    {
        return tr("%1 and %Ln more", nullptr, moreCount).arg(names.join(QStringLiteral(", ")));
    }
    if (names.size() == 1)
    {
        return names.front();
    }
    return tr("%1 and %2").arg(names.mid(0, names.size() - 1).join(QStringLiteral(", ")), names.back());
}

QString PDFAppOcrBatchTexts::getStatusText(const PDFOCRBatchFileRecord& record)
{
    switch (record.status)
    {
        case PDFOCRBatchFileStatus::Waiting:
            return tr("Waiting");

        case PDFOCRBatchFileStatus::Opening:
            return tr("Opening");

        case PDFOCRBatchFileStatus::Recognizing:
        {
            // Frame convert-ocr-batch-running: "Recognizing (3/5)" with 2 pages recognized - the page in work
            if (record.pagesToRecognize <= 0)
            {
                return tr("Recognizing");
            }
            const int page = qBound(1, record.recognizedPages + record.failedPages + 1, record.pagesToRecognize);
            return tr("Recognizing (%1/%2)").arg(PDFAppLocale::formatNumber(page), PDFAppLocale::formatNumber(record.pagesToRecognize));
        }

        case PDFOCRBatchFileStatus::Writing:
            return tr("Writing");

        case PDFOCRBatchFileStatus::Done:
            return tr("Done");

        case PDFOCRBatchFileStatus::Skipped:
            return tr("Skipped");

        case PDFOCRBatchFileStatus::Failed:
            return tr("Failed");

        case PDFOCRBatchFileStatus::Stopped:
            return tr("Stopped");
    }
    return QString();
}

QString PDFAppOcrBatchTexts::formatCount(qint64 value)
{
    return value < 0 ? getNoneText() : PDFAppLocale::formatNumber(value);
}

QString PDFAppOcrBatchTexts::formatSeconds(qint64 milliseconds)
{
    return milliseconds < 0 ? getNoneText() : PDFAppLocale::getUiLocale().toString(double(milliseconds) / 1000.0, 'f', 1);
}

bool PDFAppOcrBatchTexts::hasPageCounts(const PDFOCRBatchFileRecord& record)
{
    switch (record.status)
    {
        case PDFOCRBatchFileStatus::Recognizing:
        case PDFOCRBatchFileStatus::Writing:
        case PDFOCRBatchFileStatus::Done:
            return true;

        case PDFOCRBatchFileStatus::Failed:
        case PDFOCRBatchFileStatus::Stopped:
            return record.pagesToRecognize > 0;

        default:
            break;
    }
    return false;
}

QString PDFAppOcrBatchTexts::getOutputsText(const PDFOCRBatchSettings& settings, bool isShort)
{
    const QStringList names = PDFAppOcrBatchTextsHelper::getOutputNames(settings, isShort);
    if (names.isEmpty())
    {
        return tr("None");
    }
    return names.join(isShort ? QStringLiteral(" · ") : QStringLiteral(", "));
}

QString PDFAppOcrBatchTexts::getEmptyStatus()
{
    return tr("Add the files to recognize");
}

QString PDFAppOcrBatchTexts::getReadyStatus(int fileCount, qint64 pageCount, const PDFOCRBatchSettings& settings)
{
    const QString outputs = getOutputsText(settings, false);
    if (pageCount > 0)
    {
        return tr("%1 · %2 · outputs: %3").arg(PDFAppOcrBatchTextsHelper::files(fileCount), PDFAppOcrBatchTextsHelper::pages(pageCount), outputs);
    }
    return tr("%1 · outputs: %2").arg(PDFAppOcrBatchTextsHelper::files(fileCount), outputs);
}

QString PDFAppOcrBatchTexts::getBlockedStatus(PDFOCRBatchBlock block)
{
    if (block == PDFOCRBatchBlock::NoOutput)
    {
        return tr("The batch cannot be started: nothing to write");
    }
    return tr("The batch cannot be started: %1").arg(PDFOCRBatchJob::getBlockText(block));
}

QString PDFAppOcrBatchTexts::getBlockedTitle()
{
    return tr("The batch cannot be started");
}

QString PDFAppOcrBatchTexts::getBlockedText(PDFOCRBatchBlock block, const QStringList& names)
{
    const QString sentence = PDFOCRBatchJob::getBlockText(block);
    if (names.isEmpty())
    {
        return sentence;
    }

    // The names come from the plan (at most PDFOCRBatchJob::MAXIMUM_LISTED_FILES): the names of the files alone
    QStringList shown;
    for (const QString& name : names.mid(0, PDFOCRBatchJob::MAXIMUM_LISTED_FILES))
    {
        shown << getFileName(name);
    }
    return tr("%1\n%2").arg(sentence, joinNames(shown, 0));
}

QString PDFAppOcrBatchTexts::getStopText(const PDFOCRBatchProgress& progress)
{
    if (progress.isStopping)
    {
        return tr("Stopping…");
    }
    return tr("Stop (%1/%2)").arg(PDFAppLocale::formatNumber(progress.finishedFiles), PDFAppLocale::formatNumber(progress.fileCount));
}

void PDFAppOcrBatchTexts::getFilePage(const PDFOCRBatchProgress& progress, int* page, int* percentage)
{
    *page = 0;
    *percentage = 0;

    const PDFOCRRunProgress& run = progress.file.run;
    if (progress.file.phase != PDFOCRHeadlessProgress::Phase::Recognizing || run.totalPages <= 0)
    {
        return;
    }

    // The page in work (the frame: "Page 3 of 5" with two pages done) and the share of the pages with the active ones
    *page = qBound(1, run.finishedPages + run.failedPages + 1, run.totalPages);
    qint64 done = qint64(qBound(0, run.finishedPages + run.failedPages, run.totalPages)) * 100;
    for (const std::pair<PDFInteger, int>& activePage : run.activePages)
    {
        done += qBound(0, activePage.second, 100);
    }
    *percentage = int(std::clamp<qint64>(done / run.totalPages, 0, 100));
}

QString PDFAppOcrBatchTexts::getProgressTitle(const PDFOCRBatchProgress& progress, const QString& fileName)
{
    if (progress.currentFile < 0 || progress.fileCount <= 0)
    {
        return tr("Batch Recognize Text");
    }
    return tr("File %1 of %2: %3").arg(PDFAppLocale::formatNumber(progress.currentFile + 1), PDFAppLocale::formatNumber(progress.fileCount), fileName);
}

QString PDFAppOcrBatchTexts::getRunningStatus(const PDFOCRBatchProgress& progress, const QString& fileName)
{
    if (progress.isStopping)
    {
        return tr("Stopping the batch: the file in work is ended, nothing of it is written");
    }

    const QString title = getProgressTitle(progress, fileName);
    int page = 0;
    int percentage = 0;
    getFilePage(progress, &page, &percentage);
    if (page > 0)
    {
        return tr("%1 · page %2 of %3").arg(title, PDFAppLocale::formatNumber(page), PDFAppLocale::formatNumber(progress.file.run.totalPages));
    }
    return title;
}

QString PDFAppOcrBatchTexts::getProgressStep(const PDFOCRBatchProgress& progress)
{
    QStringList parts;
    const PDFOCRHeadlessProgress& file = progress.file;
    if (progress.isStopping || file.phase == PDFOCRHeadlessProgress::Phase::Stopping)
    {
        parts << tr("Stopping");
    }
    else
    {
        switch (file.phase)
        {
            case PDFOCRHeadlessProgress::Phase::Idle:
            case PDFOCRHeadlessProgress::Phase::Preparing:
                parts << tr("Opening the file and preparing the recognition");
                break;

            case PDFOCRHeadlessProgress::Phase::Recognizing:
            {
                int page = 0;
                int percentage = 0;
                getFilePage(progress, &page, &percentage);
                if (page > 0)
                {
                    parts << tr("Page %1 of %2").arg(PDFAppLocale::formatNumber(page), PDFAppLocale::formatNumber(file.run.totalPages));
                    parts << tr("recognition %1 %").arg(PDFAppLocale::formatNumber(percentage));
                }
                else
                {
                    parts << tr("Recognizing");
                }
                if (file.run.workerCount > 0)
                {
                    parts << (file.run.workerCount == 1 ? tr("%Ln worker", nullptr, file.run.workerCount) : tr("%Ln workers", nullptr, file.run.workerCount));
                }
                break;
            }

            case PDFOCRHeadlessProgress::Phase::Writing:
                parts << tr("Writing the text layer · page %1 of %2").arg(PDFAppLocale::formatNumber(qMax(file.writtenPages, 0)), PDFAppLocale::formatNumber(qMax(file.pagesToWrite, 0)));
                break;

            case PDFOCRHeadlessProgress::Phase::Saving:
                parts << tr("Saving the files");
                break;

            case PDFOCRHeadlessProgress::Phase::Stopping:
                break;
        }
    }

    if (progress.elapsedMilliseconds > 0)
    {
        parts << tr("%1 elapsed").arg(PDFAppOcrCardTexts::formatDuration(progress.elapsedMilliseconds));
    }
    return parts.join(QStringLiteral(" · "));
}

int PDFAppOcrBatchTexts::getProgressPercentage(const PDFOCRBatchProgress& progress)
{
    if (progress.fileCount <= 0)
    {
        return 0;
    }

    int filePercentage = 0;
    switch (progress.file.phase)
    {
        case PDFOCRHeadlessProgress::Phase::Recognizing:
        {
            int page = 0;
            getFilePage(progress, &page, &filePercentage);
            break;
        }

        case PDFOCRHeadlessProgress::Phase::Writing:
        case PDFOCRHeadlessProgress::Phase::Saving:
            filePercentage = 100;
            break;

        default:
            break;
    }

    const qint64 finished = qBound(0, progress.finishedFiles, progress.fileCount);
    const qint64 current = progress.currentFile >= 0 && finished < progress.fileCount ? filePercentage : 0;
    return int(std::clamp<qint64>((finished * 100 + current) / progress.fileCount, 0, 100));
}

QString PDFAppOcrBatchTexts::getCountsText(const PDFOCRBatchSummary& summary)
{
    const QString counts = tr("%1 succeeded, %2 skipped, %3 failed").arg(PDFAppLocale::formatNumber(summary.succeededFiles),
                                                                         PDFAppLocale::formatNumber(summary.skippedFiles),
                                                                         PDFAppLocale::formatNumber(summary.failedFiles));
    if (summary.stoppedFiles > 0)
    {
        return tr("%1, %2 stopped").arg(counts, PDFAppLocale::formatNumber(summary.stoppedFiles));
    }
    return counts;
}

QString PDFAppOcrBatchTexts::getFinishedStatus(const PDFOCRBatchSummary& summary)
{
    if (summary.outcome.status == PDFOCRPartStatus::Canceled)
    {
        return tr("Stopped: %1").arg(getCountsText(summary));
    }
    return tr("Finished: %1").arg(getCountsText(summary));
}

QString PDFAppOcrBatchTexts::getFinishedTitle(const PDFOCRBatchSummary& summary)
{
    return summary.outcome.status == PDFOCRPartStatus::Canceled ? tr("Stopped") : tr("Finished");
}

QString PDFAppOcrBatchTexts::getFinishedText(const PDFOCRBatchSummary& summary)
{
    const int words = PDFAppOcrBatchTextsHelper::toInt(summary.words);
    const QString wordsText = words == 1 ? tr("%Ln word", nullptr, words) : tr("%Ln words", nullptr, words);
    return tr("%1 · %2 · %3 · %4").arg(getCountsText(summary), PDFAppOcrBatchTextsHelper::pages(summary.pages), wordsText,
                                       PDFAppOcrCardTexts::formatDuration(qMax<qint64>(summary.elapsedMilliseconds, 0)));
}

QString PDFAppOcrBatchTexts::getResultTitle(const PDFOCRBatchSummary& summary)
{
    const int succeeded = summary.succeededFiles;
    QString title = summary.outcome.status == PDFOCRPartStatus::Canceled
                        ? (succeeded == 1 ? tr("Batch stopped: %Ln file succeeded", nullptr, succeeded) : tr("Batch stopped: %Ln files succeeded", nullptr, succeeded))
                        : (succeeded == 1 ? tr("Batch finished: %Ln file succeeded", nullptr, succeeded) : tr("Batch finished: %Ln files succeeded", nullptr, succeeded));
    if (summary.skippedFiles > 0)
    {
        title = tr("%1, %Ln skipped", nullptr, summary.skippedFiles).arg(title);
    }
    if (summary.failedFiles > 0)
    {
        title = tr("%1, %Ln failed", nullptr, summary.failedFiles).arg(title);
    }
    return title;
}

QString PDFAppOcrBatchTexts::getResultText(const PDFOCRBatchSummary& summary, const PDFOCRBatchSettings& settings, const QString& skippedPath, const QString& skippedMessage)
{
    QStringList sentences;

    // Where the outputs went (frame convert-ocr-batch-done: "next to the originals")
    if (summary.succeededFiles > 0)
    {
        const bool hasExports = !settings.getExportFormats().empty();
        const bool isNextToOriginals = settings.folder == PDFOCRBatchSettings::Folder::NextToOriginal;
        const QString folder = PDFAppPlainText::isolate(elideName(settings.getOutputDirectory(), MAXIMUM_NAME_LENGTH));
        if (settings.writeDocument && hasExports)
        {
            sentences << (isNextToOriginals ? tr("The copies with the text layer and the exports were written next to the originals.")
                                            : tr("The copies with the text layer and the exports were written into the folder %1.").arg(folder));
        }
        else if (settings.writeDocument)
        {
            sentences << (isNextToOriginals ? tr("The copies with the text layer were written next to the originals.")
                                            : tr("The copies with the text layer were written into the folder %1.").arg(folder));
        }
        else
        {
            sentences << (isNextToOriginals ? tr("The exports were written next to the originals.") : tr("The exports were written into the folder %1.").arg(folder));
        }
    }
    else
    {
        sentences << tr("No output was written.");
    }

    // The skipped file and its reason (the frame); more of them are told by their rows
    if (summary.skippedFiles == 1 && !skippedPath.isEmpty())
    {
        const QString name = getFileName(skippedPath);
        if (skippedMessage == PDFOCRBatchJob::getOutputsExistText())
        {
            sentences << tr("%1 was skipped because its outputs already exist.").arg(name);
        }
        else if (!skippedMessage.isEmpty())
        {
            // The reason of the job may quote a name: isolated as the name, the sentences after it keep their order
            sentences << tr("%1 was skipped: %2").arg(name, PDFAppPlainText::isolate(elideName(skippedMessage, 2 * MAXIMUM_NAME_LENGTH)));
        }
        else
        {
            sentences << tr("%1 was skipped.").arg(name);
        }
    }
    else if (summary.skippedFiles > 1)
    {
        sentences << tr("%Ln files were skipped – the table says why.", nullptr, summary.skippedFiles);
    }
    if (summary.failedFiles > 0)
    {
        sentences << (summary.failedFiles == 1 ? tr("%Ln file failed – the table says why.", nullptr, summary.failedFiles)
                                               : tr("%Ln files failed – the table says why.", nullptr, summary.failedFiles));
    }
    if (summary.stoppedFiles > 0)
    {
        sentences << (summary.stoppedFiles == 1 ? tr("%Ln file was stopped; nothing of it was written.", nullptr, summary.stoppedFiles)
                                                : tr("%Ln files were stopped; nothing of them was written.", nullptr, summary.stoppedFiles));
    }
    return sentences.join(QLatin1Char(' '));
}

std::vector<std::pair<QString, QString>> PDFAppOcrBatchTexts::getResultFacts(const PDFOCRBatchSummary& summary, int fileCount)
{
    std::vector<std::pair<QString, QString>> facts;
    facts.emplace_back(tr("Files"), tr("%1 of %2 · %3").arg(PDFAppLocale::formatNumber(summary.succeededFiles), PDFAppLocale::formatNumber(fileCount),
                                                            PDFAppOcrBatchTextsHelper::pages(summary.pages)));
    facts.emplace_back(tr("Words"), tr("%1 · %2 to review").arg(PDFAppLocale::formatNumber(qMax<qint64>(summary.words, 0)), PDFAppLocale::formatNumber(qMax<qint64>(summary.reviewWords, 0))));
    facts.emplace_back(tr("Time"), PDFAppOcrCardTexts::formatDuration(qMax<qint64>(summary.elapsedMilliseconds, 0)));
    return facts;
}

PDFThemeIcons::Badge PDFAppOcrBatchTexts::getResultBadge(const PDFOCRBatchSummary& summary)
{
    const bool isStopped = summary.outcome.status == PDFOCRPartStatus::Canceled || summary.stoppedFiles > 0;
    if (summary.failedFiles > 0 && summary.succeededFiles <= 0)
    {
        return PDFThemeIcons::Badge::Critical;
    }
    if (summary.failedFiles > 0 || isStopped)
    {
        return PDFThemeIcons::Badge::Warning;
    }
    return summary.succeededFiles > 0 ? PDFThemeIcons::Badge::Success : PDFThemeIcons::Badge::Information;
}

QString PDFAppOcrBatchTexts::getOpenText(const QString& path)
{
    return tr("Open %1").arg(PDFAppPlainText::isolate(elideName(QFileInfo(path).fileName(), 40)));
}

QString PDFAppOcrBatchTexts::getOverwriteTitle(int fileCount)
{
    return fileCount == 1 ? tr("The outputs of %Ln file already exist", nullptr, fileCount) : tr("The outputs of %Ln files already exist", nullptr, fileCount);
}

QString PDFAppOcrBatchTexts::getOverwriteText(const QStringList& outputs, int moreCount)
{
    QStringList names;
    for (const QString& output : outputs.mid(0, PDFOCRBatchJob::MAXIMUM_LISTED_FILES))
    {
        names << getFileName(output);
    }
    return tr("%1 would be overwritten. Do you want to overwrite them?").arg(joinNames(names, moreCount));
}

QString PDFAppOcrBatchTexts::getCloseTitle()
{
    return tr("The batch is running");
}

QString PDFAppOcrBatchTexts::getCloseText()
{
    return tr("Do you want to stop it and close the tab? Finished files keep their outputs.");
}

QString PDFAppOcrBatchTexts::getAddedText(const PDFOCRBatchAddResult& result)
{
    if (!result.outcome.isDone())
    {
        return result.outcome.reason;
    }

    QStringList parts;
    if (result.added > 0)
    {
        parts << (result.added == 1 ? tr("%Ln file added", nullptr, result.added) : tr("%Ln files added", nullptr, result.added));
    }
    if (result.duplicates > 0)
    {
        parts << tr("%Ln already in the list", nullptr, result.duplicates);
    }
    if (result.notPdf > 0)
    {
        parts << tr("%Ln not PDF", nullptr, result.notPdf);
    }
    if (result.overLimit > 0)
    {
        parts << tr("%1 left out – the list holds at most %2 files").arg(PDFAppLocale::formatNumber(result.overLimit), PDFAppLocale::formatNumber(PDFOCRBatchJob::MAXIMUM_FILES));
    }
    if (parts.isEmpty())
    {
        return tr("No file was added");
    }
    return parts.join(QStringLiteral(" · "));
}

QString PDFAppOcrBatchTexts::getFolderText(const PDFOCRBatchFolderScan& scan, const PDFOCRBatchAddResult& result)
{
    if (!scan.outcome.isDone())
    {
        return scan.outcome.reason.isEmpty() ? tr("The folder cannot be read") : tr("The folder cannot be read: %1").arg(scan.outcome.reason);
    }

    QStringList parts;
    parts << (scan.files.isEmpty() ? tr("No PDF file in the folder") : getAddedText(result));
    if (scan.skippedLinks > 0)
    {
        parts << (scan.skippedLinks == 1 ? tr("%Ln link not followed", nullptr, scan.skippedLinks) : tr("%Ln links not followed", nullptr, scan.skippedLinks));
    }
    if (scan.isTruncated)
    {
        parts << tr("the folder was read only in part");
    }
    return parts.join(QStringLiteral(" · "));
}

// -------------------------------------------------------------------------
// PDFAppOcrBatchResultDialog
// -------------------------------------------------------------------------

PDFAppOcrBatchResultDialog::PDFAppOcrBatchResultDialog(const QString& title, const QString& text, const std::vector<std::pair<QString, QString>>& facts,
                                                       const QString& openText, bool hasFolder, QWidget* parent) :
    BaseClass(PDFThemeIcons::Badge::Success, true, title, text, WIDTH, parent)
{
    setObjectName(QStringLiteral("ocrBatchResultDialog"));

    // The facts of the frame (key-value rows in their card)
    QWidget* factsCard = new QWidget(this);
    QVBoxLayout* factsLayout = new QVBoxLayout(factsCard);
    factsLayout->setContentsMargins(0, 0, 0, 0);
    m_facts = new PDFKeyValueList(factsCard);
    m_facts->setObjectName(QStringLiteral("ocrBatchResultFacts"));
    for (const std::pair<QString, QString>& fact : facts)
    {
        m_facts->addRow(fact.first, fact.second);
    }
    factsLayout->addWidget(m_facts);
    addContent(factsCard);

    // Show in Folder at the leading edge; Close; Open <first output> as the Primary button
    if (hasFolder)
    {
        m_showFolderButton = addActionButton(tr("Show in Folder"), false, true);
        m_showFolderButton->setObjectName(QStringLiteral("ocrBatchShowFolder"));
        m_showFolderButton->setIcon(PDFThemeIcons::getIcon(QStringLiteral("folder-open")));
        connect(m_showFolderButton.data(), &QPushButton::clicked, this, &PDFAppOcrBatchResultDialog::onShowFolderClicked);
    }
    m_closeButton = addActionButton(tr("Close"), openText.isEmpty(), false);
    m_closeButton->setObjectName(QStringLiteral("ocrBatchResultClose"));
    connect(m_closeButton.data(), &QPushButton::clicked, this, &PDFAppOcrBatchResultDialog::onCloseClicked);
    if (!openText.isEmpty())
    {
        m_openButton = addActionButton(openText, true, false);
        m_openButton->setObjectName(QStringLiteral("ocrBatchResultOpen"));
        m_openButton->setIcon(PDFThemeIcons::getIcon(QStringLiteral("external-link")));
        connect(m_openButton.data(), &QPushButton::clicked, this, &PDFAppOcrBatchResultDialog::onOpenClicked);
    }
}

PDFAppOcrBatchResultDialog::~PDFAppOcrBatchResultDialog()
{

}

void PDFAppOcrBatchResultDialog::onShowFolderClicked()
{
    // The answer goes to the owner inside of finished: the last call
    done(CODE_SHOW_FOLDER);
}

void PDFAppOcrBatchResultDialog::onCloseClicked()
{
    done(CODE_CLOSE);
}

void PDFAppOcrBatchResultDialog::onOpenClicked()
{
    done(CODE_OPEN);
}

}   // namespace pdf

#include "moc_pdfappocrbatchdialogs.cpp"
