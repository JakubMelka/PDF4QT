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

#include "pdfappocrexportdialog.h"
#include "pdfappcontext.h"
#include "pdfappfiledrop.h"
#include "pdfapplocale.h"
#include "pdfappocrresultcard.h"
#include "pdfappocrworkspace.h"
#include "pdfapppagelayout.h"
#include "pdfapptoolpanelparts.h"
#include "pdfapptoolpathrules.h"
#include "pdfappworkspace.h"
#include "pdfcomponentpanels.h"
#include "pdffluentwidgets.h"
#include "pdfocrdocumentstate.h"
#include "pdfocrexport.h"
#include "pdfocrrepository.h"
#include "pdfocrreviewedits.h"
#include "pdfocrsettings.h"
#include "pdfthemeiconengine.h"
#include "pdfwidgetstyleproperties.h"

#include <QCheckBox>
#include <QDir>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QPushButton>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>
#include <limits>

namespace pdf
{

/// Helpers of the dialogs of the export
class PDFAppOcrExportDialogHelper
{
public:
    PDFAppOcrExportDialogHelper() = delete;

    static constexpr int FIELD_GAP = 6;     ///< Between the label of a field and the field
    static constexpr int BLOCK_GAP = 14;    ///< Between the blocks of the dialog
    static constexpr int LIST_WIDTH = 240;  ///< The lists of frame 101

    /// A count for "%Ln" (bounded to int)
    static int toCount(qint64 count)
    {
        return int(std::clamp<qint64>(count, 0, qint64(std::numeric_limits<int>::max())));
    }

    static QVBoxLayout* createColumn(QWidget* widget, int spacing)
    {
        QVBoxLayout* layout = new QVBoxLayout(widget);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSpacing(spacing);
        return layout;
    }

    static QCheckBox* createCheckBox(const QString& text, const QString& objectName, bool isChecked, QWidget* parent)
    {
        QCheckBox* box = new QCheckBox(text, parent);
        box->setObjectName(objectName);
        box->setChecked(isChecked);
        box->setAccessibleName(text);
        return box;
    }

    /// A disabled control says why (its tooltip and its accessible description)
    static void setReason(QWidget* widget, bool isEnabled, const QString& reason)
    {
        if (!widget)
        {
            return;
        }
        widget->setEnabled(isEnabled);
        const QString text = isEnabled ? QString() : reason;
        widget->setToolTip(text);
        widget->setAccessibleDescription(text);
    }
};

// -------------------------------------------------------------------------
// PDFAppOcrExportTexts
// -------------------------------------------------------------------------

std::vector<PDFOCRExportOptions::Format> PDFAppOcrExportTexts::getFormats()
{
    return { Format::Text, Format::Hocr, Format::Alto, Format::Tsv };
}

QString PDFAppOcrExportTexts::getMenuTitle(Format format)
{
    switch (format)
    {
        case Format::Text:
            return tr("Plain text (TXT)…");
        case Format::Hocr:
            return tr("hOCR (HTML)…");
        case Format::Alto:
            return tr("ALTO XML 4…");
        case Format::Tsv:
            return tr("TSV (Tesseract compatible)…");
    }
    return QString();
}

QString PDFAppOcrExportTexts::getMenuDescription(Format format)
{
    switch (format)
    {
        case Format::Text:
            return tr("Text in reading order, UTF-8");
        case Format::Hocr:
            return tr("Words with their boxes and confidence");
        case Format::Alto:
            return tr("Layout and text for digital libraries");
        case Format::Tsv:
            return tr("Table of words with coordinates and confidence");
    }
    return QString();
}

QString PDFAppOcrExportTexts::getIconName(Format format)
{
    switch (format)
    {
        case Format::Text:
            return QStringLiteral("txt");
        case Format::Hocr:
            return QStringLiteral("hocr");
        case Format::Alto:
            return QStringLiteral("alto");
        case Format::Tsv:
            return QStringLiteral("tsv");
    }
    return QString();
}

QString PDFAppOcrExportTexts::getDialogTitle()
{
    return tr("Export recognized text");
}

QString PDFAppOcrExportTexts::getDialogSubtitle(Format format)
{
    // Frames 96 and 100; ALTO and TSV are not drawn (navrh.md 3.6 point 12): the same form
    switch (format)
    {
        case Format::Text:
            return tr("Plain text (TXT), UTF-8");
        case Format::Hocr:
            return tr("hOCR (HTML), UTF-8 · words with their boxes and confidence");
        case Format::Alto:
            return tr("ALTO XML 4, UTF-8 · layout and text for digital libraries");
        case Format::Tsv:
            return tr("TSV (Tesseract compatible), UTF-8 · table of words with coordinates and confidence");
    }
    return QString();
}

QString PDFAppOcrExportTexts::getExportButtonText(Format format)
{
    switch (format)
    {
        case Format::Text:
            return tr("Export Text");
        case Format::Hocr:
            return tr("Export hOCR");
        case Format::Alto:
            return tr("Export ALTO");
        case Format::Tsv:
            return tr("Export TSV");
    }
    return QString();
}

QString PDFAppOcrExportTexts::getFactsText(const PDFOCRExportFacts& facts)
{
    // Frame 96: "43 pages with text · 13,624 words"
    using Helper = PDFAppOcrExportDialogHelper;
    return tr("%1 · %2").arg(facts.textPages.size() == 1 ? tr("1 page with text") : tr("%Ln pages with text", nullptr, Helper::toCount(qint64(facts.textPages.size()))),
                             facts.words == 1 ? tr("1 word") : tr("%Ln words", nullptr, Helper::toCount(facts.words)));
}

QString PDFAppOcrExportTexts::getLeftOutText(const PDFOCRExportFacts& facts)
{
    // Frame 96: "Pages 4, 5 and 6 (skipped) and 7 and 9 (no text) are left out." - the page lists of the tool
    const QString skipped = formatPages(facts.skippedPages);
    const QString noText = formatPages(facts.noTextPages);
    if (!facts.skippedPages.empty() && !facts.noTextPages.empty())
    {
        return tr("Pages %1 (skipped) and %2 (no text) are left out.").arg(skipped, noText);
    }
    if (!facts.skippedPages.empty())
    {
        return facts.skippedPages.size() == 1 ? tr("Page %1 (skipped) is left out.").arg(skipped) : tr("Pages %1 (skipped) are left out.").arg(skipped);
    }
    if (!facts.noTextPages.empty())
    {
        return facts.noTextPages.size() == 1 ? tr("Page %1 (no text) is left out.").arg(noText) : tr("Pages %1 (no text) are left out.").arg(noText);
    }
    return QString();
}

QString PDFAppOcrExportTexts::getNoTextTitle(Scope scope, PDFInteger currentPage)
{
    switch (scope)
    {
        case Scope::CurrentPage:
            // Frame 98: "Page 7 has no recognized text to export."
            return currentPage >= 0 ? tr("Page %1 has no recognized text to export.").arg(PDFAppLocale::formatNumber(currentPage + 1))
                                    : tr("No page is shown.");
        case Scope::CheckedPages:
            return tr("The checked pages have no recognized text to export.");
        case Scope::AllResults:
            return tr("There is no recognized text to export.");
    }
    return QString();
}

QString PDFAppOcrExportTexts::getNoTextHint(Scope scope)
{
    switch (scope)
    {
        case Scope::CurrentPage:
            // Frame 98
            return tr("Choose Checked pages or All results, or go to a page with a result.");
        case Scope::CheckedPages:
            return tr("Choose Current page or All results, or check pages with a result.");
        case Scope::AllResults:
            return tr("Recognize the pages first.");
    }
    return QString();
}

QString PDFAppOcrExportTexts::getEncryptedTitle()
{
    return tr("The document is encrypted");
}

QString PDFAppOcrExportTexts::getEncryptedText()
{
    return tr("The exported file contains the recognized text in a readable, unencrypted form.");
}

QString PDFAppOcrExportTexts::getNotPermittedToolTip()
{
    // Frame 103 (the table of the tooltips of navrh.md 3.4)
    return tr("Export – not available: the permissions of the document do not allow copying its content");
}

QString PDFAppOcrExportTexts::getNotPermittedStatusText()
{
    // Frame 103: the status is the reason of the one gate
    return PDFOCRReviewEdits::getCopyNotPermittedText();
}

QString PDFAppOcrExportTexts::getNoResultToolTip()
{
    // As the disabled tab Review of frame 1 ("Review – available after the recognition")
    return tr("Export – available after the recognition");
}

std::vector<PDFAppOcrChoice> PDFAppOcrExportTexts::getPageSeparatorChoices()
{
    // Frame 101
    return
    {
        PDFAppOcrChoice{ int(PDFOCRExportOptions::PageSeparator::Label), tr("Page label"), tr("“Page 3” between the pages"), QStringLiteral("label"), QString() },
        PDFAppOcrChoice{ int(PDFOCRExportOptions::PageSeparator::FormFeed), tr("Form feed"), tr("Control character for printing and splitting"), QStringLiteral("pilcrow"), QString() },
        PDFAppOcrChoice{ int(PDFOCRExportOptions::PageSeparator::None), tr("None"), tr("The pages follow each other"), QStringLiteral("ban"), QString() },
    };
}

std::vector<PDFAppOcrChoice> PDFAppOcrExportTexts::getCoordinateChoices()
{
    // Frame 101
    return
    {
        PDFAppOcrChoice{ COORDINATES_RECOGNITION, tr("Recognition DPI"), tr("Pixels of the working image"), QStringLiteral("dpi"), QString() },
        PDFAppOcrChoice{ COORDINATES_CUSTOM, tr("Custom DPI"), tr("72 – 1200 DPI, e.g. 72 for PDF points"), QStringLiteral("sliders"), QString() },
    };
}

QString PDFAppOcrExportTexts::getDoneTitle(const PDFOCRExportReport& report)
{
    // Frame 102: "Text of 43 pages (13,624 words) was exported"
    using Helper = PDFAppOcrExportDialogHelper;
    return (report.exportedPages == 1 ? tr("Text of 1 page (%1) was exported") : tr("Text of %Ln pages (%1) was exported", nullptr, report.exportedPages))
            .arg(report.words == 1 ? tr("1 word") : tr("%Ln words", nullptr, Helper::toCount(report.words)));
}

QString PDFAppOcrExportTexts::getDoneText(const PDFOCRExportReport& report)
{
    if (report.files.size() == 1)
    {
        return QDir::toNativeSeparators(report.files.front());
    }
    if (report.files.isEmpty())
    {
        return QString();
    }
    return tr("%Ln files in %1", nullptr, int(report.files.size())).arg(QDir::toNativeSeparators(QFileInfo(report.files.front()).absolutePath()));
}

QString PDFAppOcrExportTexts::formatPages(const std::vector<PDFInteger>& pages)
{
    return PDFAppOcrCardTexts::formatPages(pages);
}

// -------------------------------------------------------------------------
// PDFAppOcrExportDialog
// -------------------------------------------------------------------------

PDFAppOcrExportDialog::PDFAppOcrExportDialog(PDFAppOcrWorkspace* workspace, PDFOCRExportOptions::Format format, QWidget* parent) :
    BaseClass(PDFThemeIcons::Badge::Information, true, PDFAppOcrExportTexts::getDialogTitle(), PDFAppOcrExportTexts::getDialogSubtitle(format), WIDTH, parent),
    PDFRetirable(this),
    m_workspace(workspace),
    m_format(format)
{
    using Helper = PDFAppOcrExportDialogHelper;

    setObjectName(QStringLiteral("ocrExportDialog"));
    setBadgeIconName(QStringLiteral("export"));

    PDFOCRDocumentState* state = workspace && !workspace->isShutDown() ? workspace->getState() : nullptr;
    m_job = new PDFOCRExportJob(state, this);
    m_job->setObjectName(QStringLiteral("ocrExportJob"));
    m_pollTimer = new QTimer(this);
    m_pollTimer->setInterval(POLL_INTERVAL);

    loadOptions();

    QWidget* content = new QWidget(this);
    content->setObjectName(QStringLiteral("ocrExportContent"));
    QVBoxLayout* layout = Helper::createColumn(content, Helper::BLOCK_GAP);
    layout->addWidget(createScopeBlock());
    layout->addWidget(createOptionsBlock());
    layout->addWidget(createFileBlock());

    // Frame 97: the amber callout above the buttons (shown for an encrypted document)
    m_encryptedCallout = new PDFAppToolCallout(PDFAccentHue::Amber, QStringLiteral("alert-triangle"), PDFAppOcrExportTexts::getEncryptedTitle(),
                                               PDFAppOcrExportTexts::getEncryptedText(), content);
    m_encryptedCallout->setObjectName(QStringLiteral("ocrExportEncrypted"));
    m_encryptedCallout->hide();
    layout->addWidget(m_encryptedCallout);

    m_progressLabel = new PDFLabel(QString(), PDFThemeFonts::Role::Small, PDFThemeColors::TextSecondary, content);
    m_progressLabel->setObjectName(QStringLiteral("ocrExportProgress"));
    m_progressLabel->hide();
    layout->addWidget(m_progressLabel);
    addContent(content);

    // Cancel | Export <format> (Primary, export)
    m_cancelButton = addActionButton(tr("Cancel"), false, false);
    m_cancelButton->setObjectName(QStringLiteral("ocrExportCancel"));
    m_exportButton = addActionButton(PDFAppOcrExportTexts::getExportButtonText(format), true, false);
    m_exportButton->setObjectName(QStringLiteral("ocrExportConfirm"));
    m_exportButton->setIcon(PDFThemeIcons::getIcon(QStringLiteral("export")));
    m_exportButton->setAccessibleName(m_exportButton->text());

    // The buttons, the job and the timer are children: plain connections; the state and the workspace are outside of
    // the subtree. A change of the state reads the facts again from the event loop (once per turn).
    connect(m_cancelButton.data(), &QPushButton::clicked, this, &PDFAppOcrExportDialog::reject);
    connect(m_exportButton.data(), &QPushButton::clicked, this, &PDFAppOcrExportDialog::onExportClicked);
    connect(m_job, &PDFOCRExportJob::finished, this, &PDFAppOcrExportDialog::onExportFinished);
    connect(m_pollTimer, &QTimer::timeout, this, &PDFAppOcrExportDialog::onPollTimeout);
    if (workspace)
    {
        PDFDeferredDeletion::connect(workspace, &PDFAppOcrWorkspace::currentPageChanged, this, &PDFAppOcrExportDialog::onStateChanged);
    }
    if (state)
    {
        PDFDeferredDeletion::connect(state, &PDFOCRDocumentState::revisionChanged, this, &PDFAppOcrExportDialog::onStateChanged);
        PDFDeferredDeletion::connect(state, &PDFOCRDocumentState::pageChanged, this, &PDFAppOcrExportDialog::onStateChanged);
        PDFDeferredDeletion::connect(state, &PDFOCRDocumentState::pagesChanged, this, &PDFAppOcrExportDialog::onStateChanged);
        PDFDeferredDeletion::connect(state, &PDFOCRDocumentState::checkedPagesChanged, this, &PDFAppOcrExportDialog::onStateChanged);
        PDFDeferredDeletion::connect(state, &PDFOCRDocumentState::pagesInWorkChanged, this, &PDFAppOcrExportDialog::onStateChanged);
    }

    refresh();
}

PDFAppOcrExportDialog::~PDFAppOcrExportDialog()
{

}

PDFAppFileDialogRequest* PDFAppOcrExportDialog::getFolderRequest() const { return m_folderRequest.data(); }
PDFSegmentedControl* PDFAppOcrExportDialog::getScopeControl() const { return m_scope.data(); }
PDFLabel* PDFAppOcrExportDialog::getFactsLabel() const { return m_factsLabel.data(); }
PDFLabel* PDFAppOcrExportDialog::getLeftOutLabel() const { return m_leftOutLabel.data(); }
QCheckBox* PDFAppOcrExportDialog::getPreserveLinesBox() const { return m_preserveLines.data(); }
QCheckBox* PDFAppOcrExportDialog::getJoinHyphenatedBox() const { return m_joinHyphenated.data(); }
PDFSpinBox* PDFAppOcrExportDialog::getDpiBox() const { return m_dpi.data(); }
QCheckBox* PDFAppOcrExportDialog::getConfidenceBox() const { return m_confidence.data(); }
QCheckBox* PDFAppOcrExportDialog::getFilePerPageBox() const { return m_filePerPage.data(); }
QCheckBox* PDFAppOcrExportDialog::getNormalizeBox() const { return m_normalize.data(); }
PDFLineEdit* PDFAppOcrExportDialog::getFileNameField() const { return m_fileName.data(); }
PDFLineEdit* PDFAppOcrExportDialog::getFolderField() const { return m_folder.data(); }
QPushButton* PDFAppOcrExportDialog::getBrowseButton() const { return m_browseButton.data(); }
QPushButton* PDFAppOcrExportDialog::getExportButton() const { return m_exportButton.data(); }
QPushButton* PDFAppOcrExportDialog::getCancelButton() const { return m_cancelButton.data(); }
PDFAppToolCallout* PDFAppOcrExportDialog::getEncryptedCallout() const { return m_encryptedCallout.data(); }
PDFAppParagraph* PDFAppOcrExportDialog::getErrorText() const { return m_errorText.data(); }
PDFAppParagraph* PDFAppOcrExportDialog::getFolderErrorText() const { return m_folderErrorText.data(); }
PDFLabel* PDFAppOcrExportDialog::getProgressLabel() const { return m_progressLabel.data(); }

QWidget* PDFAppOcrExportDialog::createScopeBlock()
{
    using Helper = PDFAppOcrExportDialogHelper;

    // "Pages" - Checked pages · Current page · All results, the facts and what is left out (frames 96, 98)
    QWidget* block = new QWidget(this);
    block->setObjectName(QStringLiteral("ocrExportPages"));
    QVBoxLayout* layout = Helper::createColumn(block, Helper::FIELD_GAP);
    layout->addWidget(createFieldLabel(tr("Pages"), block));

    m_scope = new PDFSegmentedControl(block);
    m_scope->setObjectName(QStringLiteral("ocrExportScope"));
    m_scope->setAccessibleName(tr("Pages"));
    m_scope->addSegment(tr("Checked pages"), QString(), QStringLiteral("ocrExportScopeChecked"));
    m_scope->addSegment(tr("Current page"), QString(), QStringLiteral("ocrExportScopeCurrent"));
    m_scope->addSegment(tr("All results"), QString(), QStringLiteral("ocrExportScopeAll"));
    m_scope->setCurrentIndex(0);
    layout->addWidget(m_scope, 0, Qt::AlignLeading);

    m_factsLabel = new PDFLabel(QString(), PDFThemeFonts::Role::Body, PDFThemeColors::TextPrimary, block);
    m_factsLabel->setObjectName(QStringLiteral("ocrExportFacts"));
    m_factsLabel->setWordWrap(true);
    m_factsLabel->setTextFormat(Qt::PlainText);
    layout->addWidget(m_factsLabel);

    m_leftOutLabel = new PDFLabel(QString(), PDFThemeFonts::Role::Small, PDFThemeColors::TextSecondary, block);
    m_leftOutLabel->setObjectName(QStringLiteral("ocrExportLeftOut"));
    m_leftOutLabel->setWordWrap(true);
    m_leftOutLabel->setTextFormat(Qt::PlainText);
    layout->addWidget(m_leftOutLabel);

    // The segmented control is a child: a plain connection
    connect(m_scope.data(), &PDFSegmentedControl::currentIndexChanged, this, &PDFAppOcrExportDialog::onScopeChanged);
    return block;
}

QWidget* PDFAppOcrExportDialog::createOptionsBlock()
{
    using Helper = PDFAppOcrExportDialogHelper;
    using Format = PDFOCRExportOptions::Format;

    QWidget* block = new QWidget(this);
    block->setObjectName(QStringLiteral("ocrExportOptions"));
    QVBoxLayout* layout = Helper::createColumn(block, Helper::FIELD_GAP);
    layout->addWidget(createFieldLabel(tr("Options"), block));

    if (m_format == Format::Text)
    {
        // Frame 96: Preserve lines, Join words hyphenated at the line end, Page separator, Normalize Unicode (NFC)
        m_preserveLines = Helper::createCheckBox(tr("Preserve lines"), QStringLiteral("ocrExportPreserveLines"), m_storedOptions.preserveLines, block);
        layout->addWidget(m_preserveLines);
        m_joinHyphenated = Helper::createCheckBox(tr("Join words hyphenated at the line end"), QStringLiteral("ocrExportJoinHyphenated"), m_storedOptions.joinHyphenated, block);
        layout->addWidget(m_joinHyphenated);

        QWidget* row = new QWidget(block);
        QHBoxLayout* rowLayout = new QHBoxLayout(row);
        rowLayout->setContentsMargins(0, 0, 0, 0);
        PDFLabel* label = new PDFLabel(tr("Page separator"), PDFThemeFonts::Role::Body, PDFThemeColors::TextPrimary, row);
        rowLayout->addWidget(label);
        rowLayout->addStretch(1);
        m_separator = new PDFAppOcrChoiceBox(QStringLiteral("ocrExportSeparator"), Helper::LIST_WIDTH, row);
        m_separator->setAccessibleName(label->text());
        m_separator->setChoices(PDFAppOcrExportTexts::getPageSeparatorChoices());
        m_separator->setValue(int(m_storedOptions.pageSeparator));
        rowLayout->addWidget(m_separator);
        layout->addWidget(row);

        connect(m_preserveLines.data(), &QCheckBox::toggled, this, &PDFAppOcrExportDialog::onOptionChanged);
        connect(m_separator.data(), &PDFAppOcrChoiceBox::valueChosen, this, &PDFAppOcrExportDialog::onOptionChanged);
    }
    else
    {
        // Frame 100: Coordinates (Recognition DPI / Custom DPI with the resolution), Include the confidence of the
        // words, One file per page, Normalize Unicode (NFC)
        QWidget* row = new QWidget(block);
        QHBoxLayout* rowLayout = new QHBoxLayout(row);
        rowLayout->setContentsMargins(0, 0, 0, 0);
        PDFLabel* label = new PDFLabel(tr("Coordinates"), PDFThemeFonts::Role::Body, PDFThemeColors::TextPrimary, row);
        rowLayout->addWidget(label);
        rowLayout->addStretch(1);
        m_coordinates = new PDFAppOcrChoiceBox(QStringLiteral("ocrExportCoordinates"), Helper::LIST_WIDTH, row);
        m_coordinates->setAccessibleName(label->text());
        m_coordinates->setChoices(PDFAppOcrExportTexts::getCoordinateChoices());
        const bool isCustom = m_storedOptions.dpi != 0;
        m_coordinates->setValue(isCustom ? PDFAppOcrExportTexts::COORDINATES_CUSTOM : PDFAppOcrExportTexts::COORDINATES_RECOGNITION);
        rowLayout->addWidget(m_coordinates);
        m_dpi = new PDFSpinBox(row);
        m_dpi->setObjectName(QStringLiteral("ocrExportDpi"));
        m_dpi->setRange(PDFOCRExportOptions::MINIMUM_DPI, PDFOCRExportOptions::MAXIMUM_DPI);
        m_dpi->setValue(isCustom ? m_storedOptions.dpi : int(PDFOCRStructuredExporter::DefaultDpi));
        m_dpi->setAccessibleName(tr("Resolution of the coordinates"));
        rowLayout->addWidget(m_dpi);
        rowLayout->addWidget(new PDFLabel(tr("DPI"), PDFThemeFonts::Role::Body, PDFThemeColors::TextSecondary, row));
        layout->addWidget(row);

        m_confidence = Helper::createCheckBox(tr("Include the confidence of the words"), QStringLiteral("ocrExportConfidence"), m_storedOptions.writeConfidence, block);
        layout->addWidget(m_confidence);
        m_filePerPage = Helper::createCheckBox(tr("One file per page"), QStringLiteral("ocrExportFilePerPage"), m_storedOptions.isFilePerPage, block);
        layout->addWidget(m_filePerPage);

        connect(m_coordinates.data(), &PDFAppOcrChoiceBox::valueChosen, this, &PDFAppOcrExportDialog::onCoordinatesChosen);
        connect(m_filePerPage.data(), &QCheckBox::toggled, this, &PDFAppOcrExportDialog::onOptionChanged);
    }

    m_normalize = Helper::createCheckBox(tr("Normalize Unicode (NFC)"), QStringLiteral("ocrExportNormalize"), m_storedOptions.normalizeNfc, block);
    layout->addWidget(m_normalize);
    return block;
}

QWidget* PDFAppOcrExportDialog::createFileBlock()
{
    using Helper = PDFAppOcrExportDialogHelper;

    QWidget* block = new QWidget(this);
    block->setObjectName(QStringLiteral("ocrExportFile"));
    QVBoxLayout* layout = Helper::createColumn(block, Helper::FIELD_GAP);

    // File name: the name of the document with the suffix of the format; the red error of frame 99 under it
    const PDFAppOcrWorkspace* workspace = m_workspace.data();
    const PDFOCRDocumentState* state = workspace && !workspace->isShutDown() ? workspace->getState() : nullptr;
    const QString documentFileName = state ? state->getFacts().fileName : QString();
    layout->addWidget(createFieldLabel(tr("File name"), block));
    m_fileName = new PDFLineEdit(PDFOCRExportJob::getDefaultFileName(documentFileName, m_format), block);
    m_fileName->setObjectName(QStringLiteral("ocrExportFileName"));
    m_fileName->setAccessibleName(tr("File name"));
    layout->addWidget(m_fileName);
    PDFAppParagraph* errorText = nullptr;
    m_errorRow = createErrorRow(block, &errorText);
    m_errorRow->setObjectName(QStringLiteral("ocrExportFileError"));
    m_errorText = errorText;
    layout->addWidget(m_errorRow);

    // Folder + Browse… (the folder of the document)
    layout->addSpacing(Helper::FIELD_GAP);
    layout->addWidget(createFieldLabel(tr("Folder"), block));
    QWidget* row = new QWidget(block);
    QHBoxLayout* rowLayout = new QHBoxLayout(row);
    rowLayout->setContentsMargins(0, 0, 0, 0);
    rowLayout->setSpacing(8);
    const QString folder = documentFileName.isEmpty() ? QString() : QDir::toNativeSeparators(QFileInfo(documentFileName).absolutePath());
    m_folder = new PDFLineEdit(folder, row);
    m_folder->setObjectName(QStringLiteral("ocrExportFolder"));
    m_folder->setAccessibleName(tr("Folder"));
    rowLayout->addWidget(m_folder, 1);
    m_browseButton = PDFAppPageWidgets::createButton(tr("Browse…"), QStringLiteral("folder-open"), false, row);
    m_browseButton->setObjectName(QStringLiteral("ocrExportBrowse"));
    m_browseButton->setAccessibleName(tr("Browse for the folder"));
    rowLayout->addWidget(m_browseButton);
    layout->addWidget(row);
    PDFAppParagraph* folderErrorText = nullptr;
    m_folderErrorRow = createErrorRow(block, &folderErrorText);
    m_folderErrorRow->setObjectName(QStringLiteral("ocrExportFolderError"));
    m_folderErrorText = folderErrorText;
    layout->addWidget(m_folderErrorRow);

    // The fields and the button are children: plain connections
    connect(m_fileName.data(), &QLineEdit::textEdited, this, &PDFAppOcrExportDialog::onFieldEdited);
    connect(m_folder.data(), &QLineEdit::textEdited, this, &PDFAppOcrExportDialog::onFieldEdited);
    connect(m_browseButton.data(), &QPushButton::clicked, this, &PDFAppOcrExportDialog::onBrowseClicked);
    return block;
}

void PDFAppOcrExportDialog::loadOptions()
{
    // The options the tool remembers (PDFOCRSettings: a stored value is untrusted and bounded there)
    const PDFAppOcrWorkspace* workspace = m_workspace.data();
    PDFAppContext* context = workspace ? workspace->getContext() : nullptr;
    if (context && context->getDatabase())
    {
        PDFOcrRepository repository(context->getDatabase());
        const PDFOCRSettings settings(&repository);
        m_storedOptions = settings.loadExportOptions();
    }
    m_storedOptions.format = m_format;
}

void PDFAppOcrExportDialog::saveOptions()
{
    const PDFAppOcrWorkspace* workspace = m_workspace.data();
    PDFAppContext* context = workspace ? workspace->getContext() : nullptr;
    m_storedOptions = getOptions();
    if (context && context->getDatabase())
    {
        PDFOcrRepository repository(context->getDatabase());
        PDFOCRSettings settings(&repository);
        settings.saveExportOptions(m_storedOptions);
    }
}

PDFOCRExportRequest::Scope PDFAppOcrExportDialog::getScope() const
{
    switch (m_scope ? m_scope->getCurrentIndex() : 0)
    {
        case 1:
            return PDFOCRExportRequest::Scope::CurrentPage;
        case 2:
            return PDFOCRExportRequest::Scope::AllResults;
        default:
            break;
    }
    return PDFOCRExportRequest::Scope::CheckedPages;
}

void PDFAppOcrExportDialog::setScope(PDFOCRExportRequest::Scope scope)
{
    if (!m_scope)
    {
        return;
    }

    switch (scope)
    {
        case PDFOCRExportRequest::Scope::CheckedPages:
            m_scope->setCurrentIndex(0);
            break;
        case PDFOCRExportRequest::Scope::CurrentPage:
            m_scope->setCurrentIndex(1);
            break;
        case PDFOCRExportRequest::Scope::AllResults:
            m_scope->setCurrentIndex(2);
            break;
    }
    refresh();
}

PDFOCRExportOptions PDFAppOcrExportDialog::getOptions() const
{
    // The values of the controls of the format; the values of the other formats as they are stored
    PDFOCRExportOptions options = m_storedOptions;
    options.format = m_format;
    if (m_preserveLines)
    {
        options.preserveLines = m_preserveLines->isChecked();
    }
    if (m_joinHyphenated)
    {
        options.joinHyphenated = m_joinHyphenated->isChecked();
    }
    if (m_separator)
    {
        options.pageSeparator = PDFOCRExportOptions::PageSeparator(m_separator->getValue(int(PDFOCRExportOptions::PageSeparator::Label)));
    }
    if (m_coordinates && m_dpi)
    {
        options.dpi = m_coordinates->getValue(PDFAppOcrExportTexts::COORDINATES_RECOGNITION) == PDFAppOcrExportTexts::COORDINATES_CUSTOM ? m_dpi->value() : 0;
    }
    if (m_confidence)
    {
        options.writeConfidence = m_confidence->isChecked();
    }
    if (m_filePerPage)
    {
        options.isFilePerPage = m_filePerPage->isChecked();
    }
    if (m_normalize)
    {
        options.normalizeNfc = m_normalize->isChecked();
    }
    return options;
}

QString PDFAppOcrExportDialog::getFilePath() const
{
    const QString name = m_fileName ? m_fileName->text() : QString();
    const QString folder = m_folder ? m_folder->text().trimmed() : QString();
    if (name.isEmpty() || folder.isEmpty())
    {
        return QString();
    }

    // R12b-14: the file keeps the suffix of its format ("notes.bat" is written as "notes.bat.txt")
    return PDFOCRExportJob::getFileNameWithExtension(QDir(QDir::fromNativeSeparators(folder)).filePath(name), m_format);
}

QStringList PDFAppOcrExportDialog::getTargetFiles() const
{
    const QString filePath = getFilePath();
    if (filePath.isEmpty())
    {
        return QStringList();
    }

    // "One file per page": the file of each page with text (bounded by the pages of the scope)
    const PDFOCRExportOptions options = getOptions();
    if (options.format == PDFOCRExportOptions::Format::Text || !options.isFilePerPage)
    {
        return { filePath };
    }

    const PDFAppOcrWorkspace* workspace = m_workspace.data();
    const PDFOCRDocumentState* state = workspace && !workspace->isShutDown() ? workspace->getState() : nullptr;
    const PDFInteger pageCount = state ? state->getPageCount() : 0;
    QStringList files;
    for (const PDFInteger pageIndex : m_facts.textPages)
    {
        files << PDFOCRStructuredExporter::getPageFileName(filePath, pageIndex, pageCount);
    }
    return files;
}

QString PDFAppOcrExportDialog::getNameProblem() const
{
    const QString name = m_fileName ? m_fileName->text() : QString();
    return PDFAppToolPathRules::getNameProblemText(PDFAppToolPathRules::checkFileName(name));
}

QString PDFAppOcrExportDialog::getFolderProblem() const
{
    // A folder of this computer, which exists (a path of another computer is never touched: the check is by its text
    // and by the mounts, PDFAppToolPathRules)
    const QString folder = m_folder ? QDir::fromNativeSeparators(m_folder->text().trimmed()) : QString();
    if (folder.isEmpty())
    {
        return tr("Choose the folder of the file.");
    }
    if (!QFileInfo(folder).isAbsolute())
    {
        return tr("Enter the whole path of the folder or choose it by Browse….");
    }
    if (PDFAppToolPathRules::isDeviceOrNetworkPath(folder))
    {
        return tr("The folder must be a folder of this computer. Choose another folder.");
    }
    if (!QFileInfo(folder).isDir())
    {
        return tr("The folder %1 does not exist. Choose another folder.").arg(QDir::toNativeSeparators(folder));
    }
    return QString();
}

QString PDFAppOcrExportDialog::getRefusal() const
{
    if (m_job->isRunning())
    {
        return tr("The export is running.");
    }
    if (!m_facts.outcome.isDone())
    {
        return m_facts.outcome.reason;
    }
    if (!m_facts.canExport())
    {
        const PDFAppOcrWorkspace* workspace = m_workspace.data();
        return PDFAppOcrExportTexts::getNoTextTitle(getScope(), workspace ? workspace->getCurrentPage() : -1);
    }

    const QString nameProblem = getNameProblem();
    if (!nameProblem.isEmpty())
    {
        return nameProblem;
    }
    return getFolderProblem();
}

void PDFAppOcrExportDialog::refresh()
{
    m_isRefreshQueued = false;
    const PDFAppOcrWorkspace* workspace = m_workspace.data();
    if (workspace && !workspace->isShutDown())
    {
        // Linear in the pages of the scope; the words of a page are counted by the job once until it changes
        m_facts = m_job->getFacts(getScope(), workspace->getCurrentPage());
    }
    else
    {
        m_facts = PDFOCRExportFacts();
        m_facts.outcome = PDFOCRPartOutcome::refused(tr("The tool has ended."));
    }
    updateState();
}

void PDFAppOcrExportDialog::queueRefresh()
{
    if (!m_isRefreshQueued && !PDFDeferredDeletion::isRetired(this))
    {
        m_isRefreshQueued = true;
        QMetaObject::invokeMethod(this, &PDFAppOcrExportDialog::onRefreshQueued, Qt::QueuedConnection);
    }
}

void PDFAppOcrExportDialog::onRefreshQueued()
{
    if (!PDFDeferredDeletion::isRetired(this))
    {
        refresh();
    }
}

void PDFAppOcrExportDialog::onStateChanged()
{
    queueRefresh();
}

void PDFAppOcrExportDialog::onScopeChanged(int index)
{
    Q_UNUSED(index);
    if (!PDFDeferredDeletion::isRetired(this))
    {
        refresh();
    }
}

void PDFAppOcrExportDialog::onOptionChanged()
{
    if (!PDFDeferredDeletion::isRetired(this))
    {
        updateState();
    }
}

void PDFAppOcrExportDialog::onCoordinatesChosen(int value)
{
    Q_UNUSED(value);
    onOptionChanged();
}

void PDFAppOcrExportDialog::onFieldEdited()
{
    if (PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    // A changed field ends the error of the last export (frame 99: the user chooses another folder or name)
    m_exportError.clear();
    m_isExportErrorOfField = false;
    updateState();
}

void PDFAppOcrExportDialog::onExportClicked()
{
    if (!PDFDeferredDeletion::isRetired(this))
    {
        requestExport();
    }
}

void PDFAppOcrExportDialog::requestExport()
{
    if (PDFDeferredDeletion::isRetired(this) || m_question || m_job->isRunning() || !getRefusal().isEmpty())
    {
        return;
    }

    // An existing file is replaced only after the question (bounded by the files of the export)
    QStringList existingFiles;
    for (const QString& fileName : getTargetFiles())
    {
        if (QFileInfo::exists(fileName))
        {
            existingFiles << fileName;
        }
    }

    if (existingFiles.isEmpty())
    {
        startExport();
        return;
    }

    // Amber: "Replace" Secondary at the leading edge, "Cancel" Primary (the safe choice)
    const QString folder = QDir::toNativeSeparators(QFileInfo(existingFiles.front()).absolutePath());
    const QString title = existingFiles.size() == 1 ? tr("Replace “%1”?").arg(QFileInfo(existingFiles.front()).fileName())
                                                    : tr("Replace %Ln existing files?", nullptr, int(existingFiles.size()));
    const QString text = existingFiles.size() == 1 ? tr("The file already exists in %1. Replacing it overwrites its content.").arg(folder)
                                                   : tr("Files of this export already exist in %1, for example “%2”. Replacing them overwrites their content.")
                                                         .arg(folder, QFileInfo(existingFiles.front()).fileName());
    PDFAppDocumentChoiceDialog* question = new PDFAppDocumentChoiceDialog(PDFThemeIcons::Badge::Warning, title, text, 520, window());
    question->setObjectName(QStringLiteral("ocrExportReplaceQuestion"));
    question->addChoice(tr("Replace"), PDFAppDocumentChoice::Discard, false, true, QStringLiteral("ocrExportReplace"));
    question->addChoice(tr("Cancel"), PDFAppDocumentChoice::Cancel, true, false, QStringLiteral("ocrExportReplaceCancel"));

    // Parented to the window, the question belongs to the dialog: its end closes the question unanswered
    PDFDeferredDeletion::setOwner(question, this);
    m_question = question;
    PDFAppDocumentChoiceDialog::ask(question, this, &PDFAppOcrExportDialog::onOverwriteAnswered);
}

void PDFAppOcrExportDialog::onOverwriteAnswered(PDFAppDocumentChoice choice)
{
    m_question = nullptr;
    if (choice == PDFAppDocumentChoice::Discard && !PDFDeferredDeletion::isRetired(this) && !m_job->isRunning())
    {
        startExport();
    }
}

void PDFAppOcrExportDialog::startExport()
{
    if (!getRefusal().isEmpty())
    {
        updateState();
        return;
    }

    const PDFAppOcrWorkspace* workspace = m_workspace.data();
    PDFOCRExportRequest request;
    request.scope = getScope();
    request.currentPage = workspace ? workspace->getCurrentPage() : -1;
    request.options = getOptions();
    request.fileName = getFilePath();

    m_exportError.clear();
    m_isExportErrorOfField = false;
    m_isCancelRequested = false;

    // The job is the gate again (the GUI is not): a refusal is shown with its reason
    const PDFOCRPartOutcome outcome = m_job->start(request);
    if (!outcome.isDone())
    {
        m_exportError = outcome.reason;
        updateState();
        return;
    }

    saveOptions();
    m_pollTimer->start();
    updateState();
}

void PDFAppOcrExportDialog::onExportFinished(const PDFOCRExportReport& report)
{
    m_pollTimer->stop();
    if (PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    switch (report.outcome.status)
    {
        case PDFOCRPartStatus::Done:
            // The last call: the requester shows the done dialog
            m_report = report;
            accept();
            return;

        case PDFOCRPartStatus::Canceled:
            // A cancel of the user says nothing; a cancel by a new revision of the document says why
            m_exportError = m_isCancelRequested ? QString() : report.outcome.reason;
            m_isExportErrorOfField = false;
            break;

        case PDFOCRPartStatus::NotBuilt:
        case PDFOCRPartStatus::Refused:
        case PDFOCRPartStatus::Failed:
            // Frame 99: the field File name red with the reason, the dialog stays
            m_exportError = report.outcome.reason;
            m_isExportErrorOfField = report.isWriteError;
            break;
    }

    m_isCancelRequested = false;
    refresh();
}

void PDFAppOcrExportDialog::onPollTimeout()
{
    if (!PDFDeferredDeletion::isRetired(this))
    {
        updateProgress();
    }
}

void PDFAppOcrExportDialog::onBrowseClicked()
{
    if (PDFDeferredDeletion::isRetired(this) || m_folderRequest || m_job->isRunning())
    {
        return;
    }

    // A0: the file dialog answers onFolderChosen (the request is a child of the dialog: gone with it)
    const QString folder = m_folder ? QDir::fromNativeSeparators(m_folder->text().trimmed()) : QString();
    m_folderRequest = PDFAppFileDialogs::requestExistingDirectory(this, folder, tr("Folder of the export"), this, &PDFAppOcrExportDialog::onFolderChosen);
}

void PDFAppOcrExportDialog::onFolderChosen(const QString& folder)
{
    m_folderRequest = nullptr;
    if (folder.isEmpty() || !m_folder || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    m_folder->setText(QDir::toNativeSeparators(folder));
    onFieldEdited();
}

void PDFAppOcrExportDialog::reject()
{
    // Escape and Cancel while the job writes: the job is canceled (its files removed), the dialog stays
    if (m_job->isRunning())
    {
        m_isCancelRequested = true;
        m_job->cancel();
        return;
    }
    BaseClass::reject();
}

void PDFAppOcrExportDialog::retire()
{
    // The export ends with the dialog: no signal of the job reaches it any more, the files are removed by the job
    m_pollTimer->stop();
    disconnect(m_job, nullptr, this, nullptr);
    m_job->cancel();
}

void PDFAppOcrExportDialog::setError(const QString& text, bool isFieldMarked)
{
    if (m_errorText)
    {
        m_errorText->setText(text);
    }
    if (m_errorRow)
    {
        m_errorRow->setVisible(!text.isEmpty());
    }
    if (m_fileName && PDFWidgetStyleProperties::isSet(m_fileName.data(), PDFWidgetStyleProperties::INVALID) != isFieldMarked)
    {
        PDFWidgetStyleProperties::set(m_fileName.data(), PDFWidgetStyleProperties::INVALID, isFieldMarked);
    }
    if (m_fileName)
    {
        m_fileName->setAccessibleDescription(text);
    }
}

void PDFAppOcrExportDialog::updateState()
{
    using Helper = PDFAppOcrExportDialogHelper;

    const bool isRunning = m_job->isRunning();
    const PDFAppOcrWorkspace* workspace = m_workspace.data();

    // The facts (frame 96), the gate, or the page without text (frame 98)
    QString factsText;
    QString leftOutText;
    if (!m_facts.outcome.isDone())
    {
        factsText = m_facts.outcome.reason;
    }
    else if (m_facts.canExport())
    {
        factsText = PDFAppOcrExportTexts::getFactsText(m_facts);
        leftOutText = PDFAppOcrExportTexts::getLeftOutText(m_facts);
    }
    else
    {
        factsText = PDFAppOcrExportTexts::getNoTextTitle(getScope(), workspace ? workspace->getCurrentPage() : -1);
        leftOutText = PDFAppOcrExportTexts::getNoTextHint(getScope());
    }
    m_factsLabel->setText(factsText);
    m_leftOutLabel->setText(leftOutText);
    m_leftOutLabel->setVisible(!leftOutText.isEmpty());

    // Frame 97
    m_encryptedCallout->setVisible(m_facts.isSourceEncrypted);

    // Nothing is changed while the job writes
    const QString runningReason = tr("The export is running.");
    Helper::setReason(m_scope, !isRunning, runningReason);
    Helper::setReason(m_preserveLines, !isRunning, runningReason);
    Helper::setReason(m_separator, !isRunning, runningReason);
    Helper::setReason(m_coordinates, !isRunning, runningReason);
    Helper::setReason(m_confidence, !isRunning, runningReason);
    Helper::setReason(m_filePerPage, !isRunning, runningReason);
    Helper::setReason(m_normalize, !isRunning, runningReason);
    Helper::setReason(m_fileName, !isRunning, runningReason);
    Helper::setReason(m_folder, !isRunning, runningReason);
    Helper::setReason(m_browseButton, !isRunning, runningReason);

    // Join only the line ends that are kept; the resolution only of Custom DPI
    if (m_joinHyphenated)
    {
        const bool isLinePreserved = m_preserveLines && m_preserveLines->isChecked();
        Helper::setReason(m_joinHyphenated, !isRunning && isLinePreserved,
                          isRunning ? runningReason : tr("Available with Preserve lines: only the words at the ends of the kept lines are joined"));
    }
    if (m_dpi && m_coordinates)
    {
        const bool isCustom = m_coordinates->getValue(PDFAppOcrExportTexts::COORDINATES_RECOGNITION) == PDFAppOcrExportTexts::COORDINATES_CUSTOM;
        Helper::setReason(m_dpi, !isRunning && isCustom, isRunning ? runningReason : tr("Available with Custom DPI"));
    }

    // The error under the field File name: the name now, else the last export (frame 99); the folder under Folder
    const QString nameProblem = getNameProblem();
    if (!nameProblem.isEmpty() && m_fileName && !m_fileName->text().isEmpty())
    {
        setError(nameProblem, true);
    }
    else
    {
        setError(m_exportError, m_isExportErrorOfField);
    }

    const QString folderProblem = m_folder && !m_folder->text().trimmed().isEmpty() ? getFolderProblem() : QString();
    m_folderErrorText->setText(folderProblem);
    m_folderErrorRow->setVisible(!folderProblem.isEmpty());
    if (m_folder && PDFWidgetStyleProperties::isSet(m_folder.data(), PDFWidgetStyleProperties::INVALID) != !folderProblem.isEmpty())
    {
        PDFWidgetStyleProperties::set(m_folder.data(), PDFWidgetStyleProperties::INVALID, !folderProblem.isEmpty());
    }

    // Export: the refusal is its tooltip and accessible description
    const QString refusal = getRefusal();
    Helper::setReason(m_exportButton, refusal.isEmpty(), refusal);

    updateProgress();
}

void PDFAppOcrExportDialog::updateProgress()
{
    const bool isRunning = m_job->isRunning();
    m_progressLabel->setVisible(isRunning);
    if (!isRunning)
    {
        return;
    }

    // The polled counters of the job (pages)
    const qint64 total = m_job->getTotal();
    const qint64 done = m_job->getDone();
    m_progressLabel->setText(total > 0 ? tr("Exporting page %1 of %2…").arg(PDFAppLocale::formatNumber(qMin(done + 1, total)), PDFAppLocale::formatNumber(total))
                                       : tr("Exporting…"));
}

// -------------------------------------------------------------------------
// PDFAppOcrExportDoneDialog
// -------------------------------------------------------------------------

PDFAppOcrExportDoneDialog::PDFAppOcrExportDoneDialog(const PDFOCRExportReport& report, QWidget* parent) :
    BaseClass(PDFThemeIcons::Badge::Success, true, PDFAppOcrExportTexts::getDoneTitle(report), PDFAppOcrExportTexts::getDoneText(report), WIDTH, parent),
    m_report(report)
{
    setObjectName(QStringLiteral("ocrExportDoneDialog"));

    // The facts of frame 102 (a list without a page is left out)
    QFrame* box = new QFrame(this);
    box->setObjectName(QStringLiteral("ocrExportDoneFacts"));
    PDFWidgetStyleProperties::set(box, PDFWidgetStyleProperties::NOTE);
    QVBoxLayout* boxLayout = new QVBoxLayout(box);
    boxLayout->setContentsMargins(12, 4, 12, 4);
    m_facts = new PDFKeyValueList(box);
    m_facts->setObjectName(QStringLiteral("ocrExportDoneFactList"));
    m_facts->addRow(PDFAppOcrExportTexts::tr("Exported pages"), PDFAppOcrExportTexts::formatPages(report.exportedPageList));
    std::vector<PDFInteger> skippedPages;
    skippedPages.reserve(report.skippedPages.size());
    for (const std::pair<PDFInteger, QString>& skippedPage : report.skippedPages)
    {
        skippedPages.push_back(skippedPage.first);
    }
    if (!skippedPages.empty())
    {
        m_facts->addRow(PDFAppOcrExportTexts::tr("Skipped pages"), PDFAppOcrExportTexts::formatPages(skippedPages));
    }
    if (!report.noTextPageList.empty())
    {
        m_facts->addRow(PDFAppOcrExportTexts::tr("Pages without text"), PDFAppOcrExportTexts::formatPages(report.noTextPageList));
    }
    boxLayout->addWidget(m_facts);
    addContent(box);

    // R12c-5 (no frame): a replaced file that could not be removed is named (file names: plain text)
    if (!report.notice.isEmpty())
    {
        PDFLabel* notice = new PDFLabel(report.notice, PDFThemeFonts::Role::Small, PDFThemeColors::TextSecondary, this);
        notice->setObjectName(QStringLiteral("ocrExportDoneNotice"));
        notice->setTextFormat(Qt::PlainText);
        notice->setWordWrap(true);
        addContent(notice);
    }

    // "Show in Folder" (leading) | "Close", "Open File" (Primary)
    m_showInFolderButton = addActionButton(tr("Show in Folder"), false, true);
    m_showInFolderButton->setObjectName(QStringLiteral("ocrExportShowInFolder"));
    m_showInFolderButton->setIcon(PDFThemeIcons::getIcon(QStringLiteral("folder-open")));
    m_closeButton = addActionButton(tr("Close"), false, false);
    m_closeButton->setObjectName(QStringLiteral("ocrExportDoneClose"));
    m_openFileButton = addActionButton(tr("Open File"), true, false);
    m_openFileButton->setObjectName(QStringLiteral("ocrExportOpenFile"));
    m_openFileButton->setIcon(PDFThemeIcons::getIcon(QStringLiteral("external-link")));
    if (report.files.size() != 1)
    {
        const QString reason = tr("The export wrote %Ln files: Show in Folder shows them.", nullptr, int(report.files.size()));
        m_openFileButton->setEnabled(false);
        m_openFileButton->setToolTip(reason);
        m_openFileButton->setAccessibleDescription(reason);
    }

    // The buttons are children: plain connections
    connect(m_showInFolderButton.data(), &QPushButton::clicked, this, &PDFAppOcrExportDoneDialog::onShowInFolderClicked);
    connect(m_closeButton.data(), &QPushButton::clicked, this, &PDFAppOcrExportDoneDialog::reject);
    connect(m_openFileButton.data(), &QPushButton::clicked, this, &PDFAppOcrExportDoneDialog::onOpenFileClicked);
}

PDFAppOcrExportDoneDialog::~PDFAppOcrExportDoneDialog()
{

}

PDFKeyValueList* PDFAppOcrExportDoneDialog::getFacts() const { return m_facts.data(); }
QPushButton* PDFAppOcrExportDoneDialog::getShowInFolderButton() const { return m_showInFolderButton.data(); }
QPushButton* PDFAppOcrExportDoneDialog::getCloseButton() const { return m_closeButton.data(); }
QPushButton* PDFAppOcrExportDoneDialog::getOpenFileButton() const { return m_openFileButton.data(); }

void PDFAppOcrExportDoneDialog::onShowInFolderClicked()
{
    done(SHOW_IN_FOLDER);
}

void PDFAppOcrExportDoneDialog::onOpenFileClicked()
{
    done(OPEN_FILE);
}

}   // namespace pdf

#include "moc_pdfappocrexportdialog.cpp"
