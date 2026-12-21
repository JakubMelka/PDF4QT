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

#include "pdfocrexportjob.h"
#include "pdfcatalog.h"
#include "pdfdocument.h"
#include "pdffilenametemplate.h"
#include "pdffilerename.h"
#include "pdfocrdocumentstate.h"
#include "pdfocrexport.h"
#include "pdfocrproject.h"
#include "pdfocrreviewedits.h"
#include "pdfocrtask.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryFile>

#include <algorithm>
#include <any>
#include <memory>

namespace pdf
{

/// THE FILES OF ONE EXPORT IN TWO PHASES (R12a-3). The work writes every file of the export under a temporary name
/// beside its target (addTemporary); the targets are not touched. Only when the job takes a Done result, commit
/// renames them onto their targets (in the thread of the job: a cancel, a new revision or the end of the tool before
/// it drops the result, and the holder removes only its temporary files). A target that exists is renamed to a
/// backup first and restored when a later rename fails; the backups are removed when all files are in place. A file
/// the export did not create is never removed. Plain data without a lock: filled by the work, handed to the thread of
/// the job with the result of the work (PDFOCRTaskRunner annotates the hand-off), destroyed wherever the result dies.
class PDFOCRExportWrittenFiles
{
public:
    PDFOCRExportWrittenFiles() = default;
    ~PDFOCRExportWrittenFiles()
    {
        removeTemporaries();
    }

    PDFOCRExportWrittenFiles(const PDFOCRExportWrittenFiles&) = delete;
    PDFOCRExportWrittenFiles& operator=(const PDFOCRExportWrittenFiles&) = delete;

    /// The most backup names tried for one target
    static constexpr int MaximumBackupNames = 1000;

    void addTemporary(const QString& temporaryFileName, const QString& targetFileName) { m_entries.push_back(Entry{ temporaryFileName, targetFileName, QString(), false }); }

    /// The targets (after commit: the files of the export)
    QStringList getFiles() const
    {
        QStringList files;
        for (const Entry& entry : m_entries)
        {
            files << entry.target;
        }
        return files;
    }

    /// Removes the temporary files not renamed onto their targets (bounded by the files of the export)
    void removeTemporaries()
    {
        for (Entry& entry : m_entries)
        {
            if (!entry.isCommitted && !entry.temporary.isEmpty())
            {
                QFile::remove(entry.temporary);
                entry.temporary.clear();
            }
        }
    }

    /// THE COMMIT: every temporary file onto its target (bounded by the files of the export). false: nothing of the
    /// export is left, every replaced file is back (\p errorText names the file; when a file cannot be put back the
    /// text says which files are new or where an old one is kept). true: \p notice names a replaced file that could
    /// not be removed afterwards (empty = none)
    bool commit(QString* errorText, QString* failedFileName, QString* notice);

    /// R12c-5: why \p fileName cannot be a target of the export - a folder, a read-only file (empty = it can)
    static QString getTargetRefusal(const QString& fileName);

private:
    struct Entry
    {
        QString temporary;
        QString target;
        QString backup;         ///< The replaced target, renamed (empty = nothing was replaced)
        bool isCommitted = false;
    };

    /// A name beside \p fileName that is not taken (empty = none found)
    static QString getBackupName(const QString& fileName);

    std::vector<Entry> m_entries;
};

QString PDFOCRExportWrittenFiles::getBackupName(const QString& fileName)
{
    // Bounded by MaximumBackupNames
    for (int i = 1; i <= MaximumBackupNames; ++i)
    {
        const QString candidate = QStringLiteral("%1.%2.old").arg(fileName).arg(i);
        if (!QFileInfo::exists(candidate) && !PDFFileRename::isLink(candidate))
        {
            return candidate;
        }
    }
    return QString();
}

QString PDFOCRExportWrittenFiles::getTargetRefusal(const QString& fileName)
{
    const QFileInfo fileInfo(fileName);
    if (PDFFileRename::isLink(fileName))
    {
        // R13a-2: a symbolic link (also a dangling one) or a junction is never written through nor replaced
        return PDFOCRExportJob::tr("The file cannot be written: %1 is a link (a symbolic link or a junction). Choose another folder or another name.").arg(QDir::toNativeSeparators(fileName));
    }
    if (fileInfo.isDir())
    {
        return PDFOCRExportJob::tr("The file cannot be written: %1 is a folder. Choose another folder or another name.").arg(QDir::toNativeSeparators(fileName));
    }
    if (fileInfo.exists() && !fileInfo.isWritable())
    {
        return PDFOCRExportJob::tr("The file cannot be written: %1 is read-only. Choose another folder or another name.").arg(QDir::toNativeSeparators(fileName));
    }
    return QString();
}

bool PDFOCRExportWrittenFiles::commit(QString* errorText, QString* failedFileName, QString* notice)
{
    // A target that is a folder or a read-only file is never replaced (R12c-5: no permission of a file of the user
    // is changed - QSaveFile refused it the same way): refused before anything is renamed
    for (const Entry& entry : m_entries)
    {
        const QString refusal = getTargetRefusal(entry.target);
        if (!refusal.isEmpty())
        {
            *failedFileName = entry.target;
            *errorText = refusal;
            removeTemporaries();
            return false;
        }
    }

    // R13a-2: every rename is PDFFileRename::rename - one call of the system that never replaces and never copies
    // (QFile::rename falls back to a copy that writes through a link at the target)
    for (Entry& entry : m_entries)
    {
        QString reason;
        if (PDFFileRename::isLink(entry.target))
        {
            // Again right before the rename: a link that appeared after the check above is refused, not followed
            reason = PDFOCRExportJob::tr("it is a link, which is never written through");
        }
        else if (QFileInfo::exists(entry.target))
        {
            entry.backup = getBackupName(entry.target);
            if (entry.backup.isEmpty() || PDFFileRename::rename(entry.target, entry.backup) != PDFFileRename::Result::Renamed)
            {
                entry.backup.clear();
                reason = PDFOCRExportJob::tr("the existing file cannot be replaced");
            }
        }
        if (reason.isEmpty() && PDFFileRename::rename(entry.temporary, entry.target) != PDFFileRename::Result::Renamed)
        {
            reason = PDFOCRExportJob::tr("the file cannot be renamed");
            if (!entry.backup.isEmpty() && PDFFileRename::rename(entry.backup, entry.target) == PDFFileRename::Result::Renamed)
            {
                entry.backup.clear();
            }
        }

        if (!reason.isEmpty())
        {
            // Back to what was there: the files renamed so far are removed and their old files restored
            QStringList notRestored;
            for (Entry& committed : m_entries)
            {
                if (!committed.isCommitted)
                {
                    continue;
                }
                QFile::remove(committed.target);
                if (!committed.backup.isEmpty() && PDFFileRename::rename(committed.backup, committed.target) != PDFFileRename::Result::Renamed)
                {
                    notRestored << QDir::toNativeSeparators(committed.backup);
                }
                committed.isCommitted = false;
            }
            if (!entry.backup.isEmpty())
            {
                notRestored << QDir::toNativeSeparators(entry.backup);
            }
            removeTemporaries();

            *failedFileName = entry.target;
            *errorText = PDFOCRExportJob::tr("The file cannot be written: %1 (%2). Choose another folder or another name.").arg(reason, QDir::toNativeSeparators(entry.target));
            if (!notRestored.isEmpty())
            {
                *errorText += QLatin1Char(' ') + PDFOCRExportJob::tr("The replaced files are kept as: %1").arg(notRestored.join(QStringLiteral(", ")));
            }
            return false;
        }
        entry.isCommitted = true;
        entry.temporary.clear();
    }

    // All files are in place: the replaced ones go; R12c-5: one that cannot be removed is named in \p notice
    QStringList kept;
    for (Entry& entry : m_entries)
    {
        if (!entry.backup.isEmpty())
        {
            if (!QFile::remove(entry.backup))
            {
                kept << QDir::toNativeSeparators(entry.backup);
            }
            entry.backup.clear();
        }
    }
    if (!kept.isEmpty())
    {
        *notice = PDFOCRExportJob::tr("The replaced files are kept as: %1").arg(kept.join(QStringLiteral(", ")));
    }
    return true;
}

/// The data and the rules of the export job
class PDFOCRExportJobHelper
{
public:
    PDFOCRExportJobHelper() = delete;

    /// What the work formats and writes: plain data, copied in the thread of the job (one copy of the results of the
    /// scope); the work never reads the session
    struct Input
    {
        PDFDocumentPointer document;            ///< The held revision: the geometry of the pages of the structured formats
        PDFInteger pageCount = 0;               ///< Of the document (the digits of the page file names)
        std::vector<PDFOCRPageResult> pages;    ///< The neutralized copies of the pages with text, ascending
        PDFOCRExportOptions options;
        QString fileName;
        QString title;                          ///< The title of an hOCR file
    };

    /// What the work returns
    struct Output
    {
        PDFOCRPartOutcome outcome;
        bool isWriteError = false;
        QString failedFileName;
        std::shared_ptr<PDFOCRExportWrittenFiles> files;
    };

    /// The character is dropped from the exported text: a control of C0 (except the white space, which becomes a
    /// space), DEL, a control of C1 and the noncharacters U+FFFE / U+FFFF - XML 1.0 (section 2.2, the production Char)
    /// forbids them in hOCR and ALTO, and in a plain text a control of a terminal or a printer has no place either
    static bool isDroppedCharacter(char32_t character)
    {
        return (character < 0x20 && !isWhiteSpaceControl(character)) || (character >= 0x7F && character <= 0x9F) || character == 0xFFFE || character == 0xFFFF;
    }

    /// Tab, line feed, vertical tab, form feed, carriage return: they become a space (a word is one line of a TSV cell)
    static bool isWhiteSpaceControl(char32_t character)
    {
        return character == U'\t' || character == U'\n' || character == 0x0B || character == 0x0C || character == U'\r';
    }

    /// The text with the dropped characters left out and the white space controls replaced by a space. Linear in the
    /// text. An unpaired surrogate (no character of UTF-16, not writable in UTF-8) becomes U+FFFD (QString::toUcs4).
    static QString neutralizeText(const QString& text)
    {
        // Most texts have nothing to change: no copy then
        bool isChanged = false;
        for (const QChar character : text)
        {
            const char16_t unit = character.unicode();
            if (unit < 0x20 || (unit >= 0x7F && unit <= 0x9F) || unit == 0xFFFE || unit == 0xFFFF || character.isSurrogate())
            {
                isChanged = true;
                break;
            }
        }
        if (!isChanged)
        {
            return text;
        }

        QString result;
        result.reserve(text.size());
        for (const char32_t character : text.toUcs4())
        {
            if (isWhiteSpaceControl(character))
            {
                result += QChar(' ');
            }
            else if (!isDroppedCharacter(character))
            {
                result += QString::fromUcs4(&character, 1);
            }
        }
        return result;
    }

    /// The text has a character the export writes, which is not a space (the exporters leave out a blank word)
    static bool hasExportedText(const QString& text)
    {
        for (const QChar character : text)
        {
            const char16_t unit = character.unicode();
            if (!character.isSpace() && !(unit < 0x20 || (unit >= 0x7F && unit <= 0x9F) || unit == 0xFFFE || unit == 0xFFFF))
            {
                return true;
            }
        }
        return false;
    }

    /// "-3", "+420", "12.5%", "1,234": a number, which a spreadsheet reads as a number, not as a formula
    static bool isPlainNumber(const QString& text)
    {
        qsizetype index = 0;
        if (index < text.size() && (text[index] == QChar('+') || text[index] == QChar('-')))
        {
            ++index;
        }

        bool hasDigit = false;
        bool isAfterSeparator = false;
        for (; index < text.size(); ++index)
        {
            const QChar character = text[index];
            if (character >= QChar('0') && character <= QChar('9'))
            {
                hasDigit = true;
                isAfterSeparator = false;
            }
            else if ((character == QChar('.') || character == QChar(',')) && hasDigit && !isAfterSeparator)
            {
                isAfterSeparator = true;
            }
            else if (character == QChar('%') && index + 1 == text.size() && hasDigit && !isAfterSeparator)
            {
                return true;
            }
            else
            {
                return false;
            }
        }
        return hasDigit && !isAfterSeparator;
    }

    /// The character starts a formula of a spreadsheet: "=", "+", "-", "@" or their full width forms
    static bool isFormulaSign(QChar character)
    {
        switch (character.unicode())
        {
            case u'=':
            case u'+':
            case u'-':
            case u'@':
            case 0xFF1D:
            case 0xFF0B:
            case 0xFF0D:
            case 0xFF20:
                return true;

            default:
                return false;
        }
    }

    /// A cell of the column "text" of a TSV file, which a spreadsheet would read as a formula, gets a leading
    /// apostrophe: the spreadsheet shows it as a text (the rule of OWASP "CSV Injection"). C-9: the cell starts with
    /// a formula sign (isFormulaSign) UNLESS it is a plain number or it holds no character but formula signs (a
    /// dash, "--", "+-": a formula without an operand evaluates nothing). A digit is an operand: "--1" is prefixed.
    static QString neutralizeTsvCell(const QString& text)
    {
        if (text.isEmpty() || !isFormulaSign(text.front()) || isPlainNumber(text))
        {
            return text;
        }

        // Linear in the text
        const bool isOnlySigns = std::all_of(text.cbegin(), text.cend(), &PDFOCRExportJobHelper::isFormulaSign);
        return isOnlySigns ? text : QChar('\'') + text;
    }

    /// The copy of a record the exporter gets: only what the formats write, the texts neutralized (neutralizeText,
    /// the TSV cells by neutralizeTsvCell), only the words an exporter writes (not discarded, not blank, a valid quad
    /// in a structured format), the state Done (an outdated result is exported as it is). \p wordCount gets the words.
    static PDFOCRPageResult createCopy(const PDFOCRPageResult& record, PDFOCRExportOptions::Format format, qint64* wordCount)
    {
        const bool isStructured = format != PDFOCRExportOptions::Format::Text;
        const bool isTsv = format == PDFOCRExportOptions::Format::Tsv;

        PDFOCRPageResult copy;
        copy.pageIndex = record.pageIndex;
        copy.pageLabel = neutralizeText(record.pageLabel);
        copy.state = PDFOCRPageState::Done;
        copy.geometry = record.geometry;
        copy.provenance.engineId = neutralizeText(record.provenance.engineId);
        copy.provenance.engineVersion = neutralizeText(record.provenance.engineVersion);
        copy.nextId = record.nextId;

        // Bounded by the words of the record (PDFOCRValidator)
        *wordCount = 0;
        for (const PDFOCRBlock& block : record.blocks)
        {
            PDFOCRBlock blockCopy;
            blockCopy.id = block.id;
            blockCopy.type = block.type;
            blockCopy.quad = block.quad;
            blockCopy.regionId = block.regionId;

            for (const PDFOCRLine& line : block.lines)
            {
                PDFOCRLine lineCopy;
                lineCopy.id = line.id;
                lineCopy.baseline = line.baseline;
                lineCopy.quad = line.quad;
                lineCopy.direction = line.direction;
                lineCopy.confidence = line.confidence;

                for (const PDFOCRWord& word : line.words)
                {
                    if (word.reviewState == PDFOCRReviewState::Discarded || !hasExportedText(word.text) || (isStructured && !word.quad.isValid()))
                    {
                        continue;
                    }

                    PDFOCRWord wordCopy;
                    wordCopy.id = word.id;
                    wordCopy.text = neutralizeText(word.text);
                    if (isTsv)
                    {
                        wordCopy.text = neutralizeTsvCell(wordCopy.text);
                    }
                    wordCopy.quad = word.quad;
                    wordCopy.language = neutralizeText(word.language);
                    wordCopy.confidence = word.confidence;
                    wordCopy.reviewState = word.reviewState;
                    lineCopy.words.push_back(std::move(wordCopy));
                    ++*wordCount;
                }

                if (!lineCopy.words.empty())
                {
                    blockCopy.lines.push_back(std::move(lineCopy));
                }
            }

            if (!blockCopy.lines.empty())
            {
                copy.blocks.push_back(std::move(blockCopy));
            }
        }

        return copy;
    }

    static PDFOCRTextExporter::Options getTextOptions(const PDFOCRExportOptions& options)
    {
        PDFOCRTextExporter::Options textOptions;
        textOptions.preserveLines = options.preserveLines;
        textOptions.joinHyphenatedWords = options.joinHyphenated;
        textOptions.normalizeNFC = options.normalizeNfc;
        textOptions.onlyReviewed = false;
        switch (options.pageSeparator)
        {
            case PDFOCRExportOptions::PageSeparator::None:
                textOptions.pageSeparator = PDFOCRTextExporter::PageSeparator::None;
                break;
            case PDFOCRExportOptions::PageSeparator::FormFeed:
                textOptions.pageSeparator = PDFOCRTextExporter::PageSeparator::FormFeed;
                break;
            case PDFOCRExportOptions::PageSeparator::Label:
                textOptions.pageSeparator = PDFOCRTextExporter::PageSeparator::Label;
                break;
        }
        return textOptions;
    }

    static PDFOCRStructuredExporter::Options getStructuredOptions(const PDFOCRExportOptions& options, const QString& title)
    {
        PDFOCRStructuredExporter::Options structuredOptions;
        switch (options.format)
        {
            case PDFOCRExportOptions::Format::Text:
            case PDFOCRExportOptions::Format::Hocr:
                structuredOptions.format = PDFOCRStructuredExporter::Format::Hocr;
                break;
            case PDFOCRExportOptions::Format::Alto:
                structuredOptions.format = PDFOCRStructuredExporter::Format::Alto;
                break;
            case PDFOCRExportOptions::Format::Tsv:
                structuredOptions.format = PDFOCRStructuredExporter::Format::Tsv;
                break;
        }
        structuredOptions.dpi = double(options.dpi);
        structuredOptions.onlyReviewed = false;
        structuredOptions.normalizeNFC = options.normalizeNfc;
        structuredOptions.includeConfidence = options.writeConfidence;
        structuredOptions.title = title;
        return structuredOptions;
    }

    /// The reason of a write error under the field File name (frame convert-ocr-export-dialog-write-error)
    static QString getWriteErrorText(const QString& fileName, const QString& reason)
    {
        return PDFOCRExportJob::tr("The file cannot be written: %1 (%2). Choose another folder or another name.").arg(reason, QDir::toNativeSeparators(fileName));
    }

    /// Opens a new temporary file beside \p fileName (R12a-3: the target is not touched until the commit); its name
    /// goes into \p files at once, so it is removed when the export does not end
    static bool openTemporaryFile(QTemporaryFile& file, const QString& fileName, PDFOCRExportWrittenFiles* files, QString* errorText)
    {
        file.setFileTemplate(fileName + QStringLiteral(".XXXXXX.part"));
        file.setAutoRemove(false);
        if (!file.open())
        {
            *errorText = getWriteErrorText(fileName, file.errorString());
            return false;
        }
        files->addTemporary(file.fileName(), fileName);
        return true;
    }

    /// Writes one file of the export under a temporary name beside it (openTemporaryFile)
    static bool writeFile(const QString& fileName, const QByteArray& data, PDFOCRExportWrittenFiles* files, QString* errorText)
    {
        QTemporaryFile file;
        if (!openTemporaryFile(file, fileName, files, errorText))
        {
            return false;
        }
        if (file.write(data) != data.size() || !file.flush())
        {
            *errorText = getWriteErrorText(fileName, file.errorString());
            return false;
        }
        file.close();
        return true;
    }

    /// Ends the work by a write error: the temporary files written so far are removed at once (the runner keeps a
    /// result until its next start)
    static Output failWrite(Output output, const QString& fileName, const QString& errorText)
    {
        output.files->removeTemporaries();
        output.outcome = PDFOCRPartOutcome::failed(errorText);
        output.isWriteError = true;
        output.failedFileName = fileName;
        return output;
    }

    /// THE WORK (a thread of the pool): formats and writes the pages one by one, asks the control once per page.
    /// A canceled work returns nothing: its holder removes what it wrote, an uncommitted QSaveFile leaves no file.
    static std::any work(const std::shared_ptr<const Input>& input, PDFOCRTaskControl* control)
    {
        Output output;
        output.files = std::make_shared<PDFOCRExportWrittenFiles>();
        control->setTotal(qint64(input->pages.size()));

        // R12c-5: a target that is a folder or a read-only file is refused before anything is written (the commit
        // checks again). Bounded by the pages of the export.
        const bool isFilePerPage = input->options.format != PDFOCRExportOptions::Format::Text && input->options.isFilePerPage;
        for (size_t i = 0; i < (isFilePerPage ? input->pages.size() : size_t(1)); ++i)
        {
            const QString target = isFilePerPage ? PDFOCRStructuredExporter::getPageFileName(input->fileName, input->pages[i].pageIndex, input->pageCount) : input->fileName;
            const QString refusal = PDFOCRExportWrittenFiles::getTargetRefusal(target);
            if (!refusal.isEmpty())
            {
                return failWrite(std::move(output), target, refusal);
            }
        }

        if (input->options.format == PDFOCRExportOptions::Format::Text)
        {
            // One file, page by page: the join of PDFOCRTextExporter::exportText (the pages divided by an empty line,
            // a form feed before every page but the first one) - one page in memory at a time
            const PDFOCRTextExporter::Options textOptions = getTextOptions(input->options);
            QTemporaryFile file;
            QString openError;
            if (!openTemporaryFile(file, input->fileName, output.files.get(), &openError))
            {
                return failWrite(std::move(output), input->fileName, openError);
            }

            for (size_t i = 0; i < input->pages.size(); ++i)
            {
                if (control->isOperationCanceled())
                {
                    return std::any();
                }

                QString text = PDFOCRTextExporter::exportText({ &input->pages[i] }, textOptions, nullptr);
                if (i > 0)
                {
                    text.prepend(textOptions.pageSeparator == PDFOCRTextExporter::PageSeparator::FormFeed ? QStringLiteral("\n\n\f") : QStringLiteral("\n\n"));
                }
                const QByteArray data = text.toUtf8();
                if (file.write(data) != data.size())
                {
                    // R12c-5: closed before failWrite removes it (an open file is not removed on Windows), as writeFile
                    // closes its file before it returns
                    const QString errorText = getWriteErrorText(input->fileName, file.errorString());
                    file.close();
                    return failWrite(std::move(output), input->fileName, errorText);
                }
                control->setDone(qint64(i) + 1);
            }

            if (control->isOperationCanceled())
            {
                return std::any();
            }
            if (!file.flush())
            {
                const QString errorText = getWriteErrorText(input->fileName, file.errorString());
                file.close();
                return failWrite(std::move(output), input->fileName, errorText);
            }
            file.close();
        }
        else
        {
            const PDFOCRStructuredExporter::Options options = getStructuredOptions(input->options, input->title);
            if (input->options.isFilePerPage)
            {
                // A file of each page, one page in memory at a time; file N failed = the temporary files 1 to N - 1
                // removed, no target touched
                for (size_t i = 0; i < input->pages.size(); ++i)
                {
                    if (control->isOperationCanceled())
                    {
                        return std::any();
                    }

                    const PDFOCRPageResult& page = input->pages[i];
                    const QString fileName = PDFOCRStructuredExporter::getPageFileName(input->fileName, page.pageIndex, input->pageCount);
                    const QByteArray data = PDFOCRStructuredExporter::exportPages(input->document.data(), { &page }, options, nullptr);
                    QString errorText;
                    if (!writeFile(fileName, data, output.files.get(), &errorText))
                    {
                        return failWrite(std::move(output), fileName, errorText);
                    }
                    control->setDone(qint64(i) + 1);
                }
            }
            else
            {
                // One file: the exporter builds its whole document (the header names every page and language)
                std::vector<const PDFOCRPageResult*> pages;
                pages.reserve(input->pages.size());
                for (const PDFOCRPageResult& page : input->pages)
                {
                    pages.push_back(&page);
                }

                const QByteArray data = PDFOCRStructuredExporter::exportPages(input->document.data(), pages, options, nullptr);
                if (control->isOperationCanceled())
                {
                    return std::any();
                }

                QString errorText;
                if (!writeFile(input->fileName, data, output.files.get(), &errorText))
                {
                    return failWrite(std::move(output), input->fileName, errorText);
                }
                control->setDone(qint64(input->pages.size()));
            }
        }

        if (control->isOperationCanceled())
        {
            return std::any();
        }

        output.outcome = PDFOCRPartOutcome::done();
        return output;
    }

    /// The refusal of an export of a scope without text
    static QString getNoTextText()
    {
        return PDFOCRExportJob::tr("The chosen pages have no recognized text to export.");
    }

    /// The reason of a page of the scope, which is left out because it has no result
    static QString getSkipReason(const PDFOCRDocumentState* state, PDFInteger pageIndex)
    {
        if (state->isPageInWork(pageIndex))
        {
            return PDFOCRExportJob::tr("recognition in progress");
        }

        const PDFOCRPageResult* record = state->getSession()->getPage(pageIndex);
        return record ? PDFOCRTextExporter::getPageStateDescription(*record) : PDFOCRExportJob::tr("not recognized");
    }

    /// The options are in the ranges of their format (a value outside of its range refuses, never clamped)
    static bool areOptionsValid(const PDFOCRExportOptions& options)
    {
        switch (options.format)
        {
            case PDFOCRExportOptions::Format::Text:
                switch (options.pageSeparator)
                {
                    case PDFOCRExportOptions::PageSeparator::None:
                    case PDFOCRExportOptions::PageSeparator::FormFeed:
                    case PDFOCRExportOptions::PageSeparator::Label:
                        return true;
                }
                return false;

            case PDFOCRExportOptions::Format::Hocr:
            case PDFOCRExportOptions::Format::Alto:
            case PDFOCRExportOptions::Format::Tsv:
                return options.dpi == 0 || (options.dpi >= PDFOCRExportOptions::MINIMUM_DPI && options.dpi <= PDFOCRExportOptions::MAXIMUM_DPI);
        }
        return false;
    }

    /// The name of a file can be used: an absolute path chosen by the user, a plain name (no folder, no character no
    /// file system allows, no reserved name of a device, at most MAXIMUM_FILE_NAME_LENGTH)
    static bool isFileNameValid(const QString& fileName)
    {
        const QFileInfo info(fileName);
        const QString name = info.fileName();
        return !fileName.isEmpty() && info.isAbsolute() && !name.isEmpty() && name.size() <= PDFFileNameTemplate::MAXIMUM_FILE_NAME_LENGTH &&
               name == PDFFileNameTemplate::sanitize(name) && !PDFFileNameTemplate::isReservedDeviceName(name);
    }
};

PDFOCRExportJob::PDFOCRExportJob(PDFOCRDocumentState* state, QObject* parent) :
    QObject(parent),
    m_state(state),
    m_runner(new PDFOCRTaskRunner(this))
{
    // The runner is a child; the state lives beside the job (a part of the same tool) - connected with this as the context
    connect(m_runner, &PDFOCRTaskRunner::finished, this, &PDFOCRExportJob::onWorkFinished);
    if (state)
    {
        connect(state, &PDFOCRDocumentState::revisionChanged, this, &PDFOCRExportJob::onRevisionChanged);
        connect(state, &PDFOCRDocumentState::pageChanged, this, &PDFOCRExportJob::onPageChanged);
        connect(state, &PDFOCRDocumentState::pagesChanged, this, &PDFOCRExportJob::onPagesChanged);
    }
}

PDFOCRExportJob::~PDFOCRExportJob()
{
    // The runner (a child, deleted after this body) cancels its work: the result is dropped, its files removed. No
    // signal from the destructor.
    m_runner->cancel();
}

PDFOCRPartOutcome PDFOCRExportJob::start(const PDFOCRExportRequest& request)
{
    using Helper = PDFOCRExportJobHelper;

    PDFOCRDocumentState* state = m_state.data();
    if (!state || !state->getEnvironment())
    {
        return PDFOCRPartOutcome::refused(tr("No document is open in the tool."));
    }

    // THE GATE (the GUI is not the gate): the text leaves the document only with the permission CopyContent
    const PDFOCRPartOutcome guard = PDFOCRReviewEdits(state).getCopyTextGuard();
    if (!guard.isDone())
    {
        return guard;
    }

    if (m_isRunning)
    {
        return PDFOCRPartOutcome::refused(tr("An export is running; the next one can be started when it ends."));
    }
    if (!Helper::areOptionsValid(request.options))
    {
        return PDFOCRPartOutcome::refused(tr("The options of the export are not valid."));
    }
    if (!Helper::isFileNameValid(request.fileName))
    {
        return PDFOCRPartOutcome::refused(tr("The name of the file cannot be used: %1").arg(QFileInfo(request.fileName).fileName()));
    }

    const PDFOCRExportFacts facts = getFacts(request.scope, request.currentPage);
    if (!facts.outcome.isDone())
    {
        return facts.outcome;
    }
    if (!facts.canExport())
    {
        return PDFOCRPartOutcome::refused(Helper::getNoTextText());
    }

    const PDFOCRRevisionEnvironmentPointer& environment = state->getEnvironment();
    const PDFDocument* document = environment->getDocument();
    const bool isFilePerPage = request.options.isFilePerPage && request.options.format != PDFOCRExportOptions::Format::Text;

    std::shared_ptr<Helper::Input> input = std::make_shared<Helper::Input>();
    input->document = environment->getDocumentPointer();
    input->pageCount = document ? PDFInteger(document->getCatalog()->getPageCount()) : state->getPageCount();
    input->options = request.options;
    input->options.isFilePerPage = isFilePerPage;
    input->fileName = QFileInfo(request.fileName).absoluteFilePath();
    const QString documentName = QFileInfo(state->getFacts().fileName).fileName();
    input->title = Helper::neutralizeText(documentName.isEmpty() ? QStringLiteral("document") : documentName);

    // The report of the scope, completed by the work
    PDFOCRExportReport report;
    report.format = request.options.format;
    report.isSourceEncrypted = facts.isSourceEncrypted;
    report.noTextPageList = facts.noTextPages;
    for (const PDFInteger pageIndex : facts.skippedPages)
    {
        report.skippedPages.emplace_back(pageIndex, Helper::getSkipReason(state, pageIndex));
    }

    // ONE copy of the results of the scope (plain data, bounded by the model): the work never reads the session.
    // Linear in the words of the pages with text.
    const PDFOCRSession* session = state->getSession();
    input->pages.reserve(facts.textPages.size());
    for (const PDFInteger pageIndex : facts.textPages)
    {
        const PDFOCRPageResult* record = session->getPage(pageIndex);
        qint64 wordCount = 0;
        PDFOCRPageResult copy = record ? Helper::createCopy(*record, request.options.format, &wordCount) : PDFOCRPageResult();
        if (wordCount == 0)
        {
            // Words without a valid quad in a structured format: nothing to write
            report.noTextPageList.push_back(pageIndex);
            continue;
        }

        if (isFilePerPage && !Helper::isFileNameValid(PDFOCRStructuredExporter::getPageFileName(input->fileName, pageIndex, input->pageCount)))
        {
            return PDFOCRPartOutcome::refused(tr("The name of the file cannot be used: %1").arg(QFileInfo(request.fileName).fileName()));
        }

        report.exportedPageList.push_back(pageIndex);
        report.words += wordCount;
        input->pages.push_back(std::move(copy));
    }

    std::sort(report.noTextPageList.begin(), report.noTextPageList.end());
    report.exportedPages = int(report.exportedPageList.size());
    report.noTextPages = int(report.noTextPageList.size());
    if (input->pages.empty())
    {
        return PDFOCRPartOutcome::refused(Helper::getNoTextText());
    }

    // ONE asynchronous work; the copy is captured by a shared pointer and dies in the worker
    m_runningReport = std::move(report);
    m_isRunning = true;
    std::shared_ptr<const Helper::Input> workInput = std::move(input);
    m_runner->start([workInput](PDFOCRTaskControl* control) { return Helper::work(workInput, control); });
    return PDFOCRPartOutcome::done();
}

void PDFOCRExportJob::cancel()
{
    if (m_isRunning)
    {
        cancelRunning();
    }
}

void PDFOCRExportJob::cancelRunning()
{
    m_runner->cancel();
    m_isRunning = false;

    PDFOCRExportReport report = std::move(m_runningReport);
    m_runningReport = PDFOCRExportReport();
    report.outcome = PDFOCRPartOutcome{ PDFOCRPartStatus::Canceled, tr("The export was canceled; no file was written.") };
    report.exportedPageList.clear();
    report.exportedPages = 0;
    report.words = 0;
    report.files.clear();

    // The last call
    Q_EMIT finished(report);
}

bool PDFOCRExportJob::isRunning() const
{
    return m_isRunning;
}

qint64 PDFOCRExportJob::getDone() const
{
    return m_isRunning ? m_runner->getDone() : 0;
}

qint64 PDFOCRExportJob::getTotal() const
{
    return m_isRunning ? m_runner->getTotal() : 0;
}

void PDFOCRExportJob::onWorkFinished(int generation)
{
    using Helper = PDFOCRExportJobHelper;
    Q_UNUSED(generation);

    if (!m_isRunning)
    {
        return;
    }
    m_isRunning = false;

    PDFOCRExportReport report = std::move(m_runningReport);
    m_runningReport = PDFOCRExportReport();

    const Helper::Output* output = m_runner->getResultOf<Helper::Output>();
    if (!output)
    {
        const QString errorText = m_runner->getErrorText();
        report.outcome = PDFOCRPartOutcome::failed(errorText.isEmpty() ? tr("The export failed.") : errorText);
        report.exportedPageList.clear();
        report.exportedPages = 0;
        report.words = 0;
    }
    else if (!output->outcome.isDone())
    {
        // The work has removed what it wrote
        report.outcome = output->outcome;
        report.isWriteError = output->isWriteError;
        report.failedFileName = output->failedFileName;
        report.exportedPageList.clear();
        report.exportedPages = 0;
        report.words = 0;
    }
    else
    {
        // R12a-3: THE COMMIT POINT - the temporary files are renamed onto their targets now, in the thread of the job
        // (linear in the files of the export); a cancel or a new revision before it dropped the result
        QString errorText;
        QString failedFileName;
        QString notice;
        if (output->files->commit(&errorText, &failedFileName, &notice))
        {
            report.outcome = PDFOCRPartOutcome::done();
            report.files = output->files->getFiles();
            report.notice = notice;
        }
        else
        {
            report.outcome = PDFOCRPartOutcome::failed(errorText);
            report.isWriteError = true;
            report.failedFileName = failedFileName;
            report.exportedPageList.clear();
            report.exportedPages = 0;
            report.words = 0;
        }
    }

    // The last call
    Q_EMIT finished(report);
}

void PDFOCRExportJob::onRevisionChanged()
{
    // A new revision: the counts are of another document, a running export is canceled (its files are removed)
    m_wordCounts.clear();
    if (m_isRunning)
    {
        cancelRunning();
    }
}

void PDFOCRExportJob::onPageChanged(qint64 pageIndex)
{
    m_wordCounts.erase(PDFInteger(pageIndex));
}

void PDFOCRExportJob::onPagesChanged()
{
    m_wordCounts.clear();
}

qint64 PDFOCRExportJob::getWordCount(PDFInteger pageIndex)
{
    auto it = m_wordCounts.find(pageIndex);
    if (it != m_wordCounts.cend())
    {
        return it->second;
    }

    // Once per page until it changes: bounded by the words of the record
    qint64 count = 0;
    const PDFOCRDocumentState* state = m_state.data();
    if (const PDFOCRPageResult* record = state ? state->getSession()->getPage(pageIndex) : nullptr)
    {
        for (const PDFOCRBlock& block : record->blocks)
        {
            for (const PDFOCRLine& line : block.lines)
            {
                for (const PDFOCRWord& word : line.words)
                {
                    if (word.reviewState != PDFOCRReviewState::Discarded && PDFOCRExportJobHelper::hasExportedText(word.text))
                    {
                        ++count;
                    }
                }
            }
        }
    }

    m_wordCounts[pageIndex] = count;
    return count;
}

PDFOCRExportFacts PDFOCRExportJob::getFacts(PDFOCRExportRequest::Scope scope, PDFInteger currentPage)
{
    PDFOCRExportFacts facts;
    facts.scope = scope;

    PDFOCRDocumentState* state = m_state.data();
    if (!state || !state->getEnvironment())
    {
        facts.outcome = PDFOCRPartOutcome::refused(tr("No document is open in the tool."));
        return facts;
    }

    facts.revision = state->getRevision();
    facts.isSourceEncrypted = state->getFacts().isEncrypted;

    // THE GATE: no numbers of a text that cannot leave
    const PDFOCRPartOutcome guard = PDFOCRReviewEdits(state).getCopyTextGuard();
    if (!guard.isDone())
    {
        facts.outcome = guard;
        return facts;
    }

    // The pages of the scope, ascending (bounded by the pages of the document)
    std::vector<PDFInteger> pages;
    switch (scope)
    {
        case PDFOCRExportRequest::Scope::CurrentPage:
            if (currentPage >= 0 && currentPage < state->getPageCount())
            {
                pages.push_back(currentPage);
            }
            break;

        case PDFOCRExportRequest::Scope::CheckedPages:
            pages.assign(state->getCheckedPages().cbegin(), state->getCheckedPages().cend());
            break;

        case PDFOCRExportRequest::Scope::AllResults:
            pages.assign(state->getResultPages().cbegin(), state->getResultPages().cend());
            break;
    }

    // Linear in the pages of the scope; the words of a page are counted once until it changes
    const std::set<PDFInteger>& resultPages = state->getResultPages();
    for (const PDFInteger pageIndex : pages)
    {
        if (state->isPageInWork(pageIndex) || resultPages.count(pageIndex) == 0)
        {
            facts.skippedPages.push_back(pageIndex);
            continue;
        }

        const qint64 words = getWordCount(pageIndex);
        if (words > 0)
        {
            facts.textPages.push_back(pageIndex);
            facts.words += words;
        }
        else
        {
            facts.noTextPages.push_back(pageIndex);
        }
    }

    facts.outcome = PDFOCRPartOutcome::done();
    return facts;
}

QString PDFOCRExportJob::getFileSuffix(PDFOCRExportOptions::Format format)
{
    switch (format)
    {
        case PDFOCRExportOptions::Format::Text:
            break;

        case PDFOCRExportOptions::Format::Hocr:
            return PDFOCRStructuredExporter::getFileSuffix(PDFOCRStructuredExporter::Format::Hocr);

        case PDFOCRExportOptions::Format::Alto:
            return PDFOCRStructuredExporter::getFileSuffix(PDFOCRStructuredExporter::Format::Alto);

        case PDFOCRExportOptions::Format::Tsv:
            return PDFOCRStructuredExporter::getFileSuffix(PDFOCRStructuredExporter::Format::Tsv);
    }
    return QStringLiteral("txt");
}

QString PDFOCRExportJob::getFileNameWithExtension(const QString& fileName, PDFOCRExportOptions::Format format)
{
    const QString suffix = QStringLiteral(".") + getFileSuffix(format);
    if (fileName.isEmpty() || fileName.endsWith(suffix, Qt::CaseInsensitive))
    {
        return fileName;
    }
    return fileName + suffix;
}

QString PDFOCRExportJob::getDefaultFileName(const QString& documentFileName, PDFOCRExportOptions::Format format)
{
    const QString suffix = getFileSuffix(format);

    // The name only: a path in the name of the document never reaches the proposed file
    QString name = QFileInfo(documentFileName).completeBaseName();
    if (name.isEmpty())
    {
        name = QStringLiteral("document");
    }
    return QStringLiteral("%1.%2").arg(name, suffix);
}

}   // namespace pdf

#include "moc_pdfocrexportjob.cpp"
