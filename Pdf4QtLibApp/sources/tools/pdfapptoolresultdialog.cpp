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

#include "pdfapptoolresultdialog.h"
#include "pdfappcontext.h"
#include "pdfappdocument.h"
#include "pdfappdocumentregistry.h"
#include "pdfappdocumenttab.h"
#include "pdfappfiledrop.h"
#include "pdfapplocale.h"
#include "pdfappmainwindow.h"
#include "pdfappocrengine.h"
#include "pdfapppagelayout.h"
#include "pdfapptoolpanelparts.h"
#include "pdfapptoolpathrules.h"
#include "pdfapptoolpresentation.h"
#include "pdfappworkspace.h"
#include "pdfdocumenttextexporter.h"
#include "pdfdocumenttool_split.h"
#include "pdfdocumenttoolrunner.h"
#include "pdfdocumenttoolusage.h"

#include "pdfcomponentbadges.h"
#include "pdfcomponentbuttons.h"
#include "pdfcomponentpanels.h"
#include "pdfcomponentrows.h"
#include "pdfdeferreddeletion.h"
#include "pdfdocumenttoolcatalog.h"
#include "pdfdocumenttoolsearch.h"
#include "pdfdocumenttoolsuggestions.h"
#include "pdffluentwidgets.h"
#include "pdfform.h"
#include "pdfscannerbackend.h"
#include "pdfstylepainter.h"
#include "pdfstylepainterguard.h"
#include "pdfthemefonts.h"
#include "pdfthemeiconengine.h"
#include "pdfthememanager.h"
#include "pdfwidgetstyleproperties.h"

#include <algorithm>
#include <limits>
#include <map>
#include <set>

#include <QButtonGroup>
#include <QCheckBox>
#include <QClipboard>
#include <QDir>
#include <QEvent>
#include <QFileInfo>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QRadioButton>
#include <QScrollArea>
#include <QStandardPaths>
#include <QStringDecoder>
#include <QUrl>
#include <QVBoxLayout>

namespace pdf
{

/// Panel of the facts (312:7382): bg/subtle, the radius 10, paddings 4 / 12
class PDFAppToolResultFactsPanel : public QWidget
{
public:
    explicit PDFAppToolResultFactsPanel(QWidget* parent) :
        QWidget(parent)
    {

    }

protected:
    virtual void paintEvent(QPaintEvent* event) override
    {
        Q_UNUSED(event);
        QPainter painter(this);
        PDFStylePainter::fill(&painter, QRectF(rect()), PDFStylePainter::Radii(RADIUS), PDFThemeColors::BgSubtle);
    }

private:
    static constexpr qreal RADIUS = 10.0;
};

/// Search of Another tool… of Then continue with (no frame of the design, built from the
/// parts of the catalog): every tool of the catalog (owner answer B of 2026-11-01)
class PDFAppToolChooserDialog : public PDFMessageBox
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppToolChooserDialog)

public:
    explicit PDFAppToolChooserDialog(QWidget* parent) :
        PDFMessageBox(PDFThemeIcons::Badge::Neutral, tr("Another tool"), tr("Choose the tool, which starts on the result."), QDialogButtonBox::NoButton, parent)
    {
        setObjectName(QStringLiteral("toolChooserDialog"));
        setBadgeVisible(false);
        setCardWidth(WIDTH);

        m_searchField = new PDFLineEdit(this);
        m_searchField->setObjectName(QStringLiteral("toolChooserSearch"));
        m_searchField->setPlaceholderText(tr("Search tools…"));
        m_searchField->setMaxLength(MAXIMUM_SEARCH_LENGTH);
        addContent(m_searchField);

        QScrollArea* scrollArea = new QScrollArea(this);
        scrollArea->setFrameShape(QFrame::NoFrame);
        scrollArea->setWidgetResizable(true);
        scrollArea->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        scrollArea->setFixedHeight(LIST_HEIGHT);
        m_list = new QWidget(scrollArea);
        m_listLayout = new QVBoxLayout(m_list);
        m_listLayout->setContentsMargins(0, 0, 0, 0);
        m_listLayout->setSpacing(2);
        m_listLayout->addStretch(1);
        scrollArea->setWidget(m_list);
        addContent(scrollArea);

        QPushButton* cancelButton = addActionButton(tr("Cancel"), ActionPosition::Trailing, false);
        cancelButton->setObjectName(QStringLiteral("toolChooserCancel"));
        m_cancelButton = cancelButton;
        connect(cancelButton, &QPushButton::clicked, this, &QDialog::reject);
        connect(m_searchField, &QLineEdit::textChanged, this, &PDFAppToolChooserDialog::updateRows);
        updateRows();
        m_searchField->setFocus();
    }

    /// The chosen tool (empty = none)
    const QString& getChosenToolId() const { return m_chosenToolId; }

protected:
    virtual void changeEvent(QEvent* event) override
    {
        // The texts and the names of the tools; the typed search stays
        if (event->type() == QEvent::LanguageChange && m_searchField)
        {
            setTitle(tr("Another tool"));
            setText(tr("Choose the tool, which starts on the result."));
            m_searchField->setPlaceholderText(tr("Search tools…"));
            if (m_cancelButton)
            {
                m_cancelButton->setText(tr("Cancel"));
            }
            updateRows();
        }
        PDFMessageBox::changeEvent(event);
    }

private:
    void updateRows()
    {
        while (m_listLayout->count() > 1)
        {
            QLayoutItem* item = m_listLayout->takeAt(0);
            if (QWidget* widget = item->widget())
            {
                // Retired (step A: a rebuilt row), deleted later
                PDFDeferredDeletion::retire(widget);
            }
            delete item;
        }

        std::vector<const PDFDocumentToolCatalogEntry*> tools;
        const QString text = m_searchField->text().trimmed();
        if (text.isEmpty())
        {
            for (const PDFDocumentToolCategoryInfo& category : PDFDocumentToolCatalog::getCategories())
            {
                for (const PDFDocumentToolCatalogEntry* tool : PDFDocumentToolCatalog::getTools(category.getCategory()))
                {
                    tools.push_back(tool);
                }
            }
        }
        else
        {
            for (const PDFDocumentToolSearchMatch& match : PDFDocumentToolSearch::search(text))
            {
                tools.push_back(match.tool);
            }
        }

        int index = 0;
        for (const PDFDocumentToolCatalogEntry* tool : tools)
        {
            if (!text.isEmpty() && index >= PDFAppToolResultDialog::MAXIMUM_CHOOSER_ROWS)
            {
                break;
            }

            PDFToolRow* row = PDFAppToolPresentation::createToolRow(*tool, false, m_list);
            row->setStarVisible(false);
            connect(row, &PDFToolRow::clicked, this, &PDFAppToolChooserDialog::onRowClicked);
            m_listLayout->insertWidget(index++, row);
        }
    }

    void onRowClicked()
    {
        if (const QObject* row = sender())
        {
            m_chosenToolId = PDFAppToolPresentation::getToolId(row);
            accept();
        }
    }

    static constexpr int WIDTH = 440;
    static constexpr int LIST_HEIGHT = 288;
    static constexpr int MAXIMUM_SEARCH_LENGTH = 256;

    QPointer<PDFLineEdit> m_searchField;
    QPointer<QPushButton> m_cancelButton;
    QPointer<QWidget> m_list;
    QPointer<QVBoxLayout> m_listLayout;
    QString m_chosenToolId;
};

/// Helpers of the result dialog
class PDFAppToolResultDialogHelper
{
public:
    PDFAppToolResultDialogHelper() = delete;

    static constexpr int HEAD_BADGE = 36;
    static constexpr int HEAD_ICON = 20;
    static constexpr int HEAD_GAP = 12;
    static constexpr int HEAD_TEXT_GAP = 2;
    static constexpr int SECTION_GAP = 14;      ///< Gap of the dialog (312:7374)
    static constexpr int OPTION_GAP = 6;        ///< Gap of the options (312:7392)
    static constexpr int CALLOUT_RADIUS = 8;
    static constexpr int CALLOUT_PADDING_H = 13;///< Padding 12 + the border (316:7764)
    static constexpr int CALLOUT_PADDING_V = 11;///< Padding 10 + the border
    static constexpr int CALLOUT_GAP = 8;
    static constexpr int FIELD_HEIGHT = 34;     ///< File name of a copy (312:7410)
    static constexpr int PATH_HEIGHT = 36;      ///< Path of an export (339:10301)
    static constexpr int PATH_GAP = 6;          ///< Gap of the path and Browse… (355:9882)
    static constexpr int FIELD_LABEL_GAP = 4;   ///< The label "File name" and its field of the file only (434:9645)

    /// A callout of the dialog: an icon 16, a title Semi Bold 12 and a text
    static PDFTintedCard* createCallout(PDFAccentHue hue, const QString& iconName, PDFLabel** titleLabel, PDFAppParagraph** textLabel, int textPixelSize, QWidget* parent)
    {
        PDFTintedCard* card = new PDFTintedCard(hue, parent);
        card->setRadius(CALLOUT_RADIUS);

        QVBoxLayout* layout = new QVBoxLayout(card);
        layout->setContentsMargins(CALLOUT_PADDING_H, CALLOUT_PADDING_V, CALLOUT_PADDING_H, CALLOUT_PADDING_V);
        layout->setSpacing(CALLOUT_GAP);

        QHBoxLayout* headLayout = new QHBoxLayout();
        headLayout->setContentsMargins(0, 0, 0, 0);
        headLayout->setSpacing(CALLOUT_GAP);

        PDFIconBadge* icon = new PDFIconBadge(iconName, 16, 16, card);
        icon->setColors(std::nullopt, PDFAccentHueColors::getColor(hue, PDFAccentHueColors::Role::Icon));
        headLayout->addWidget(icon, 0, Qt::AlignVCenter);

        *titleLabel = PDFAppPageWidgets::createLabel(QString(), PDFThemeFonts::Role::SmallSemiBold, PDFThemeColors::TextPrimary, card);
        headLayout->addWidget(*titleLabel, 1);
        layout->addLayout(headLayout);

        *textLabel = PDFAppPageWidgets::createText(QString(), PDFThemeFonts::getFont(QFont::Normal, textPixelSize), 16, PDFThemeColors::TextSecondary, card);

        // A reason of the system may quote a long path: it never widens the card
        (*textLabel)->setMinimumWidth(1);
        layout->addWidget(*textLabel);
        return card;
    }

    /// Most rows of the lists Rendering issues and Failed (a run of 10 000 pages, which all fail,
    /// never makes 10 000 widgets; the count is in the tag and in the facts)
    static constexpr int MAXIMUM_PROBLEM_ROWS = 50;

    /// An export of images of step 4 of phase 2 (PDF to Images, Extract Images): its facts are its
    /// own (339:6505, 341:8462), the problems of its pages and files are lists (K4.11)
    static bool isImageExport(const PDFDocumentToolOutputTraits& tool)
    {
        const QString toolId = tool.entry ? tool.entry->getId() : QString();
        return toolId == QLatin1String("convert.pdf-to-images") || toolId == QLatin1String("convert.extract-images");
    }

    /// The name of a folder of the texts ("Exports" of "C:\…\Exports")
    static QString getFolderName(const QString& folder)
    {
        const QString name = QFileInfo(QDir::cleanPath(folder)).fileName();
        return name.isEmpty() ? QDir::toNativeSeparators(folder) : name;
    }

    /// The rows of a list of the written files: the pages with problems (339:6505 Rendering issues,
    /// a row per page with its messages) or the files, which failed (339:7293, a row per file with
    /// its reason). Made again in the language of now; the old rows go (no signal of them runs): retired, out of the
    /// layout at once, deleted later (step A: a rebuilt row replaces shown content)
    static void fillProblemRows(QWidget* container, const PDFDocumentToolResult& result, bool isFailedList)
    {
        QVBoxLayout* layout = container ? qobject_cast<QVBoxLayout*>(container->layout()) : nullptr;
        if (!layout)
        {
            return;
        }
        for (PDFTileRow* row : container->findChildren<PDFTileRow*>(QString(), Qt::FindDirectChildrenOnly))
        {
            layout->removeWidget(row);
            PDFDeferredDeletion::retire(row);
        }

        int rowCount = 0;
        if (isFailedList)
        {
            // 339:7293: the name of the file, its reason, the error icon
            for (const PDFDocumentToolFileProblem& problem : result.failedFiles)
            {
                if (rowCount++ == MAXIMUM_PROBLEM_ROWS)
                {
                    const int moreCount = int(result.failedFiles.size()) - MAXIMUM_PROBLEM_ROWS;
                    addProblemRow(layout, moreCount == 1 ? PDFAppToolResultDialog::tr("1 more file") : PDFAppToolResultDialog::tr("%Ln more files", nullptr, moreCount), QString(), QStringLiteral("image"), QString(), PDFThemeColors::AccentRedIcon);
                    break;
                }
                addProblemRow(layout, problem.fileName, problem.reason, QStringLiteral("image"), QStringLiteral("alert-circle"), PDFThemeColors::AccentRedIcon);
            }
            return;
        }

        // 339:6505: "Page 17", the messages of the page, the warning icon
        std::map<PDFInteger, QStringList> messagesOfPage;
        for (const PDFDocumentToolPageProblem& problem : result.renderingIssues)
        {
            QStringList& messages = messagesOfPage[problem.pageIndex];
            if (!messages.contains(problem.message))
            {
                messages << problem.message;
            }
        }
        for (const auto& [pageIndex, messages] : messagesOfPage)
        {
            if (rowCount++ == MAXIMUM_PROBLEM_ROWS)
            {
                const int moreCount = int(messagesOfPage.size()) - MAXIMUM_PROBLEM_ROWS;
                addProblemRow(layout, moreCount == 1 ? PDFAppToolResultDialog::tr("1 more page") : PDFAppToolResultDialog::tr("%Ln more pages", nullptr, moreCount), QString(), QStringLiteral("file"), QString(), PDFThemeColors::AccentAmberIcon);
                break;
            }
            addProblemRow(layout, PDFAppToolResultDialog::tr("Page %1").arg(PDFAppLocale::formatNumber(qint64(pageIndex + 1))), messages.join(QStringLiteral(" · ")), QStringLiteral("file"), QStringLiteral("alert-triangle"), PDFThemeColors::AccentAmberIcon);
        }
    }

    /// A row of a list of fillProblemRows: not clickable, the icon of its state at its end
    static void addProblemRow(QVBoxLayout* layout, const QString& title, const QString& description, const QString& iconName, const QString& endIcon, PDFThemeColors::Color endColor)
    {
        PDFTileRow* row = new PDFTileRow(title, description, iconName, PDFTileRow::Kind::Result, layout->parentWidget());
        row->setClickable(false);
        if (!endIcon.isEmpty())
        {
            row->setEndIcon(endIcon, endColor);
        }
        layout->addWidget(row);
    }

    /// The pages with problems of the result (339:6505 "2 pages")
    static int getIssuePageCount(const PDFDocumentToolResult& result)
    {
        std::set<PDFInteger> pages;
        for (const PDFDocumentToolPageProblem& problem : result.renderingIssues)
        {
            pages.insert(problem.pageIndex);
        }
        return int(pages.size());
    }

    /// A button of the dialog
    static QPushButton* createButton(const QString& text, const QString& iconName, QWidget* parent)
    {
        QPushButton* button = new QPushButton(text, parent);
        if (!iconName.isEmpty())
        {
            button->setIcon(PDFThemeIcons::getIcon(iconName));
        }
        return button;
    }

    /// Name of a file with the extension of a PDF
    static QString withPdfExtension(const QString& fileName)
    {
        return QFileInfo(fileName).suffix().compare(QLatin1String("pdf"), Qt::CaseInsensitive) == 0 ? fileName : fileName + QStringLiteral(".pdf");
    }
};

// ---------------------------------------------------------------- folder

PDFAppToolPathLabel::PDFAppToolPathLabel(QWidget* parent) :
    BaseClass(QString(), PDFThemeFonts::Role::Small, PDFThemeColors::TextSecondary, parent)
{
    setTextFormat(Qt::PlainText);
    setMinimumWidth(1);
    setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);

    // A path is data: the ellipsis at its end also in a right-to-left interface
    setDataText(true);
}

PDFAppToolPathLabel::~PDFAppToolPathLabel() = default;

void PDFAppToolPathLabel::setPath(const QString& path)
{
    m_path = path;
    setToolTip(path);
    setAccessibleName(path);
    updateText();
}

void PDFAppToolPathLabel::resizeEvent(QResizeEvent* event)
{
    BaseClass::resizeEvent(event);
    updateText();
}

void PDFAppToolPathLabel::updateText()
{
    setText(PDFComponentPainter::elidedTextOfKind(m_path, font(), width(), PDFComponentPainter::TextKind::Path));
}

// ---------------------------------------------------------------- option

PDFAppToolResultOption::PDFAppToolResultOption(QWidget* parent) :
    BaseClass(parent)
{
    QVBoxLayout* layout = new QVBoxLayout(this);
    layout->setContentsMargins(PADDING_H, PADDING_V, PADDING_H, PADDING_V);
    layout->setSpacing(4);

    QHBoxLayout* topLayout = new QHBoxLayout();
    topLayout->setContentsMargins(0, 0, 0, 0);
    topLayout->setSpacing(DETAIL_SPACING);

    m_radioButton = new QRadioButton(this);
    topLayout->addWidget(m_radioButton, 0, Qt::AlignVCenter);
    connect(m_radioButton, &QRadioButton::toggled, this, &PDFAppToolResultOption::onRadioToggled);

    m_tag = new PDFTag(this);
    m_tag->setClickable(false);
    m_tag->setVisible(false);
    topLayout->addWidget(m_tag, 0, Qt::AlignVCenter);
    topLayout->addStretch(1);
    layout->addLayout(topLayout);

    QHBoxLayout* detailLayout = new QHBoxLayout();
    detailLayout->setContentsMargins(0, 0, 0, 0);
    detailLayout->setSpacing(0);
    detailLayout->addSpacing(DETAIL_INDENT);

    QVBoxLayout* columnLayout = new QVBoxLayout();
    columnLayout->setContentsMargins(0, 0, 0, 0);
    columnLayout->setSpacing(DETAIL_SPACING);

    m_description = PDFAppPageWidgets::createText(QString(), PDFThemeFonts::getFont(QFont::Normal, 12), DESCRIPTION_LINE, PDFThemeColors::TextSecondary, this);
    m_description->setObjectName(QStringLiteral("toolResultOptionDescription"));

    // The name of a file in the text may be long: it never widens the card
    m_description->setMinimumWidth(1);
    columnLayout->addWidget(m_description);

    m_controls = new QWidget(this);
    m_controlsLayout = new QVBoxLayout(m_controls);
    m_controlsLayout->setContentsMargins(0, 0, 0, 0);
    m_controlsLayout->setSpacing(DETAIL_SPACING);
    m_controls->setVisible(false);
    columnLayout->addWidget(m_controls);
    detailLayout->addLayout(columnLayout, 1);
    layout->addLayout(detailLayout);
}

PDFAppToolResultOption::~PDFAppToolResultOption() = default;

void PDFAppToolResultOption::setTexts(const QString& title, const QString& description)
{
    m_radioButton->setText(title);
    m_radioButton->setAccessibleDescription(description);
    m_description->setText(description);
}

QString PDFAppToolResultOption::getDescription() const
{
    return m_description->text();
}

void PDFAppToolResultOption::setTagText(const QString& text)
{
    m_tag->setText(text);
    m_tag->setVisible(!text.isEmpty());
}

bool PDFAppToolResultOption::isSelected() const
{
    return m_radioButton->isChecked();
}

void PDFAppToolResultOption::onRadioToggled(bool checked)
{
    if (m_controlsLayout->count() > 0)
    {
        m_controls->setVisible(checked);
    }
    update();
    Q_EMIT selectionChanged();
}

void PDFAppToolResultOption::paintEvent(QPaintEvent* event)
{
    Q_UNUSED(event);

    QPainter painter(this);
    const QRectF cardRect(rect());
    const PDFStylePainter::Radii radii(RADIUS);
    PDFStylePainter::fill(&painter, cardRect, radii, PDFThemeColors::BgSurface);
    if (isSelected())
    {
        // bg/accent 13 % over bg/surface (312:7400)
        QColor accent = PDFStylePainter::color(PDFThemeColors::BgAccent);
        accent.setAlphaF(0.13f);
        PDFStylePainter::fill(&painter, cardRect, radii, accent);
    }
    PDFStylePainter::strokeInside(&painter, cardRect, radii, isSelected() ? PDFThemeColors::BorderFocus : PDFThemeColors::BorderDefault);
}

void PDFAppToolResultOption::mousePressEvent(QMouseEvent* event)
{
    if (event->button() == Qt::LeftButton && !isSelected() && m_radioButton->isEnabled())
    {
        m_radioButton->setChecked(true);
        m_radioButton->setFocus(Qt::MouseFocusReason);
        event->accept();
        return;
    }
    BaseClass::mousePressEvent(event);
}

// ---------------------------------------------------------------- rules

void PDFAppToolResultInput::takeWarnings()
{
    warnings.clear();
    for (const PDFDocumentToolStep& step : result.steps)
    {
        if (step.state == PDFDocumentToolStep::State::Warning && !step.text.isEmpty() && !warnings.contains(step.text))
        {
            warnings << step.text;
        }
    }
}

PDFAppToolResultDialog::ResultKind PDFAppToolResultDialog::getResultKind(const PDFDocumentToolResult& result)
{
    for (const PDFDocumentToolOutputDocument& output : result.documents)
    {
        if (output.kind == PDFDocumentToolOutputDocument::Kind::Changed)
        {
            return ResultKind::ChangeDocument;
        }
    }
    if (!result.documents.empty())
    {
        return ResultKind::NewDocument;
    }
    if (!result.outputs.empty())
    {
        return ResultKind::Files;
    }

    // R3: the files written by the tool itself (also a stopped run, which has written some)
    return result.writtenFiles.isEmpty() && result.notWrittenFiles.isEmpty() ? ResultKind::Analysis : ResultKind::WrittenFiles;
}

PDFAppToolResultDialog::ResultKind PDFAppToolResultDialog::getResultKind(const PDFDocumentToolOutputTraits& tool, const PDFDocumentToolResult& result)
{
    // Tools.md 9.3 point 11: a tool, which writes only a new file (Sign, Timestamp, Redact), has the
    // name, the folder and the opening of the copy instead of the choices of a new document
    const ResultKind kind = getResultKind(result);
    if (kind == ResultKind::NewDocument && tool.entry && tool.entry->isFileOnlyResult())
    {
        return ResultKind::FileOnly;
    }

    // The export of an analysis (step 7 of phase 2, R7-13): the controls of the file only, no choices
    return isAnalysisExport(tool, result) ? ResultKind::FileOnly : kind;
}

bool PDFAppToolResultDialog::isAnalysisExport(const PDFDocumentToolOutputTraits& tool, const PDFDocumentToolResult& result)
{
    return tool.resultKind == PDFDocumentToolResultKind::Analysis && result.documents.empty() && result.outputs.size() == 1 &&
           result.writtenFiles.isEmpty() && result.notWrittenFiles.isEmpty();
}

std::vector<PDFAppToolResultDialog::Choice> PDFAppToolResultDialog::getChoices(const PDFDocumentToolOutputTraits& tool, ResultKind kind, const DocumentState& state)
{
    switch (kind)
    {
        case ResultKind::ChangeDocument:
        {
            // O31: a tool, which rewrites the file, cannot keep a signature; only a copy
            // says so honestly. Without a file nothing is signed by this rule (F5). A certified
            // document changed by a page tool is only a copy, also without a file (Q12, R10).
            const bool isCopyOnly = state.isCertificationRemoved || state.isCopyOnlyByTool || PDFAppToolResultWriter::isCopyOnly(tool, state.isSigned, state.hasFile, state.isOnlyCopyWritable);
            std::vector<Choice> choices;
            if (!isCopyOnly && !state.isLocked)
            {
                choices.push_back(Choice::Keep);
            }
            choices.push_back(Choice::Copy);
            if (!isCopyOnly && !state.isLocked && state.hasFile)
            {
                choices.push_back(Choice::Overwrite);
            }
            return choices;
        }

        case ResultKind::NewDocument:
            return { Choice::NewTab, Choice::File };

        case ResultKind::FileOnly:
            // One choice without an option card: the controls of the file (createFileOnlyControls)
            return { Choice::File };

        case ResultKind::Files:
            return state.isTextOutput ? std::vector<Choice>({ Choice::File, Choice::Clipboard }) : std::vector<Choice>({ Choice::File });

        case ResultKind::Analysis:
        case ResultKind::WrittenFiles:
            break;
    }
    return { };
}

PDFAppToolResultDialog::Choice PDFAppToolResultDialog::getPreselectedChoice(const PDFDocumentToolOutputTraits& tool, const std::vector<Choice>& choices)
{
    Choice preselected = choices.empty() ? Choice::Keep : choices.front();
    switch (tool.preselectedResult)
    {
        case PDFDocumentToolPreselectedResult::Keep:
            preselected = Choice::Keep;
            break;
        case PDFDocumentToolPreselectedResult::Copy:
            preselected = Choice::Copy;
            break;
        case PDFDocumentToolPreselectedResult::NewTab:
            preselected = Choice::NewTab;
            break;
        case PDFDocumentToolPreselectedResult::File:
            preselected = Choice::File;
            break;
        case PDFDocumentToolPreselectedResult::None:
            break;
    }

    return std::find(choices.cbegin(), choices.cend(), preselected) != choices.cend() ? preselected : (choices.empty() ? Choice::Keep : choices.front());
}

// ---------------------------------------------------------------- dialog

PDFAppToolResultDialog::PDFAppToolResultDialog(PDFAppContext* context, PDFAppDocumentTab* tab, PDFDocumentToolRunner* runner, PDFAppToolResultInput input, QWidget* parent) :
    BaseClass(PDFThemeIcons::Badge::Success, QString(), QString(), QDialogButtonBox::NoButton, parent),
    m_context(context),
    m_tab(tab),
    m_runner(runner),
    m_input(std::move(input))
{
    setObjectName(QStringLiteral("toolResultDialog"));

    // The values of the output of the run decide the choices (RB3 a of step 3b); a dialog without
    // the runner of its tool takes the row of the catalog
    m_outputTraits = PDFDocumentToolOutputTraits(m_input.tool);
    if (m_runner && m_runner->getTool() && m_runner->getTool()->getInfo() == m_input.tool)
    {
        m_outputTraits = m_runner->getOutputTraits();
    }
    setCardWidth(CARD_WIDTH);

    m_kind = getResultKind(m_outputTraits, m_input.result);
    m_isExport = m_kind == ResultKind::FileOnly && isAnalysisExport(m_outputTraits, m_input.result);
    m_isPartial = !m_input.result.leftOutInputs.empty() && m_kind != ResultKind::Analysis && m_kind != ResultKind::WrittenFiles;
    m_isStoppedRun = m_kind == ResultKind::WrittenFiles && m_input.result.status == PDFDocumentToolResultStatus::Stopped;
    m_isOpenCheckedByUser = m_input.isFileOpenChecked;
    if (m_runner)
    {
        m_snapshot = m_runner->getResultSnapshot();

        // F5: a changed document of a display version cannot be kept nor written, nor can an
        // incremental update of its file be (Sign, Timestamp - R6-27: its pages are not the pages
        // of the file). The shell does not run such a tool; a dialog opened anyway says so, it
        // never does nothing
        const bool isUpdateOfInput = m_kind == ResultKind::FileOnly && m_outputTraits.entry && m_outputTraits.entry->isIncrementalUpdateOfInput();
        if (m_snapshot.isPagedXFA && (m_kind == ResultKind::ChangeDocument || isUpdateOfInput))
        {
            m_isDisplayVersion = true;
            m_kind = ResultKind::Analysis;
        }
        connect(m_runner, &QObject::destroyed, this, &PDFAppToolResultDialog::onRunnerGone);
        PDFDeferredDeletion::connect(m_runner.data(), &PDFDocumentToolRunner::documentLost, this, &PDFAppToolResultDialog::onRunnerGone);

        // Step A (lesson 1): retire of the shell cuts the signals of the runner at once and deletes it later; the
        // dialog learns the end of the runner from its notifier, not from a signal of its destruction
        PDFLifetimeNotifier* notifier = PDFDeferredDeletion::isRetired(m_runner.data()) ? nullptr : PDFDeferredDeletion::getNotifier(m_runner.data());
        if (notifier)
        {
            PDFDeferredDeletion::connect(notifier, &PDFLifetimeNotifier::aboutToBeDeleted, this, &PDFAppToolResultDialog::onRunnerGone);
        }
    }

    const PDFAppDocument* document = m_runner ? m_runner->getDocument() : nullptr;
    m_state.hasFile = document && !document->getFilePath().isEmpty();
    m_state.isSigned = m_snapshot.isValid() && PDFForm::getSignatureCount(m_snapshot.document.data()) > 0;
    m_state.isLocked = document && document->isLocked();
    m_state.isOnlyCopyWritable = m_snapshot.isValid() && PDFAppDocumentFileWriter::isOnlyCopyWritable(m_snapshot);
    m_state.isCertificationRemoved = PDFAppToolResultWriter::isCertificationRemoved(m_outputTraits, &m_input.result);
    m_state.isCopyOnlyByTool = !m_input.copyOnlyText.isEmpty();
    for (const PDFDocumentToolOutputFile& output : m_input.result.outputs)
    {
        m_state.isTextOutput = m_state.isTextOutput && output.mimeType.startsWith(QLatin1String("text/"));
    }

    m_writer = new PDFAppToolResultWriter(this);
    connect(m_writer, &PDFAppToolResultWriter::finished, this, &PDFAppToolResultDialog::onWriterFinished);

    createHead();
    createBody();

    m_discardButton = addActionButton(QString(), ActionPosition::Leading, false);
    m_discardButton->setObjectName(QStringLiteral("discardResultButton"));
    m_discardButton->setIcon(PDFThemeIcons::getIcon(QStringLiteral("trash")));
    connect(m_discardButton, &QPushButton::clicked, this, &PDFAppToolResultDialog::onDiscardClicked);

    // 383:11374, 403:29978: Close next to Open Folder (the Primary button); the exports of images
    // have Close at the leading edge (339:6505, 356:12504, 339:7293, 341:8462)
    const bool isImageExport = m_kind == ResultKind::WrittenFiles && PDFAppToolResultDialogHelper::isImageExport(m_outputTraits);
    if (m_kind == ResultKind::WrittenFiles)
    {
        m_closeButton = addActionButton(QString(), isImageExport ? ActionPosition::Leading : ActionPosition::Trailing, false);
        m_closeButton->setObjectName(QStringLiteral("closeResultButton"));
        connect(m_closeButton, &QPushButton::clicked, this, &PDFAppToolResultDialog::onCloseClicked);
    }

    // 339:7293 (K4.11): Choose Folder… and Retry N Files (the Primary button) in the place of Open
    // Folder; both end the dialog by the outcome Retry (their own slots)
    const bool isRetry = m_kind == ResultKind::WrittenFiles && !m_isStoppedRun && isRetryOffered(m_outputTraits, m_input.result);
    if (isRetry)
    {
        m_chooseFolderButton = addActionButton(QString(), ActionPosition::Trailing, false);
        m_chooseFolderButton->setObjectName(QStringLiteral("chooseFolderResultButton"));
        m_chooseFolderButton->setIcon(PDFThemeIcons::getIcon(QStringLiteral("folder-open")));
        connect(m_chooseFolderButton, &QPushButton::clicked, this, &PDFAppToolResultDialog::onChooseFolderClicked);
        m_retryButton = addActionButton(QString(), ActionPosition::Trailing, true);
        m_retryButton->setObjectName(QStringLiteral("retryResultButton"));
        m_retryButton->setIcon(PDFThemeIcons::getIcon(QStringLiteral("refresh-cw")));
        connect(m_retryButton, &QPushButton::clicked, this, &PDFAppToolResultDialog::onRetryClicked);
    }

    m_confirmButton = addActionButton(QString(), ActionPosition::Trailing, !isRetry);
    m_confirmButton->setObjectName(QStringLiteral("confirmResultButton"));
    connect(m_confirmButton, &QPushButton::clicked, this, &PDFAppToolResultDialog::onConfirmClicked);
    m_confirmButton->setVisible(!isRetry);

    // An analysis has nothing to discard; the written files of a finished run neither, those
    // of a stopped run can be deleted (Delete Written Files, K46)
    m_discardButton->setVisible(m_kind == ResultKind::WrittenFiles ? m_isStoppedRun && !getDeletableFiles().isEmpty() : m_kind != ResultKind::Analysis);

    updateTexts();
    updateContinueVisibility();
    updateConfirmButton();
}

PDFAppToolResultDialog::~PDFAppToolResultDialog()
{
    // Deleted without a decision: the result is gone, the runner must not hold the
    // document for it (the deletion of the runner itself comes here decided)
    if (!m_isDecided && m_runner)
    {
        m_runner->endDecision();
    }
}

PDFAppToolResultDialog* PDFAppToolResultDialog::open(PDFAppDocumentTab* tab, PDFDocumentToolRunner* runner, PDFAppToolResultInput input)
{
    QWidget* window = tab ? tab->window() : nullptr;
    PDFAppToolResultDialog* dialog = new PDFAppToolResultDialog(tab ? tab->getContext() : nullptr, tab, runner, std::move(input), window);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->QDialog::open();
    return dialog;
}

void PDFAppToolResultDialog::createHead()
{
    using Helper = PDFAppToolResultDialogHelper;

    // The head of 312:7375: the texts have their natural lines (19 + 2 + 15), the
    // head of the message box has the lines of its text of 16
    QWidget* head = new QWidget(this);
    head->setObjectName(QStringLiteral("toolResultHead"));
    QHBoxLayout* headLayout = new QHBoxLayout(head);
    headLayout->setContentsMargins(0, 0, 0, 0);
    headLayout->setSpacing(Helper::HEAD_GAP);

    // A partial result has the warning of 378:4376 (alert-triangle in amber), a stopped run of
    // more files too (403:29978)
    const bool isWarning = m_isPartial || m_isStoppedRun || isFinishedWithErrors() || m_input.isWarningResult;
    PDFIconBadge* badge = new PDFIconBadge(isWarning ? QStringLiteral("alert-triangle") : QStringLiteral("check"), Helper::HEAD_BADGE, Helper::HEAD_ICON, head);
    badge->setObjectName(QStringLiteral("toolResultBadge"));
    badge->setHue(isWarning ? PDFAccentHue::Amber : PDFAccentHue::Green);
    headLayout->addWidget(badge, 0, Qt::AlignVCenter);

    QVBoxLayout* textLayout = new QVBoxLayout();
    textLayout->setContentsMargins(0, 0, 0, 0);
    textLayout->setSpacing(Helper::HEAD_TEXT_GAP);
    m_titleLabel = PDFAppPageWidgets::createText(QString(), PDFThemeFonts::getFont(PDFThemeFonts::Role::DialogTitle), 19, PDFThemeColors::TextPrimary, head);
    m_titleLabel->setObjectName(QStringLiteral("toolResultTitle"));
    m_subtitleLabel = PDFAppPageWidgets::createText(QString(), PDFThemeFonts::getFont(QFont::Normal, 12), 15, PDFThemeColors::TextSecondary, head);
    m_subtitleLabel->setObjectName(QStringLiteral("toolResultSubtitle"));
    if (m_input.reportText.isEmpty())
    {
        textLayout->addWidget(m_titleLabel);
    }
    else
    {
        // No frame of the design: the link Copy report of the panel (303:5373) cannot get a
        // click beside this modal dialog, so the dialog has it too, at the trailing edge of the
        // line of its title (the head keeps its height)
        QHBoxLayout* titleLayout = new QHBoxLayout();
        titleLayout->setContentsMargins(0, 0, 0, 0);
        titleLayout->setSpacing(Helper::HEAD_GAP);
        titleLayout->addWidget(m_titleLabel, 1);
        m_reportLink = new PDFTextLink(head);
        m_reportLink->setObjectName(QStringLiteral("toolResultReportLink"));
        connect(m_reportLink.data(), &PDFTextLink::clicked, this, &PDFAppToolResultDialog::onReportLinkClicked);
        titleLayout->addWidget(m_reportLink, 0, Qt::AlignVCenter);
        textLayout->addLayout(titleLayout);
    }
    textLayout->addWidget(m_subtitleLabel);
    headLayout->addLayout(textLayout, 1);
    setHeadWidget(head);
}

void PDFAppToolResultDialog::createBody()
{
    using Helper = PDFAppToolResultDialogHelper;

    // A low window scrolls the facts, the options and the next tool; the head and
    // the buttons stay
    QScrollArea* scrollArea = new QScrollArea(this);
    scrollArea->setObjectName(QStringLiteral("toolResultBody"));
    scrollArea->setFrameShape(QFrame::NoFrame);
    scrollArea->setWidgetResizable(true);
    scrollArea->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    PDFWidgetStyleProperties::set(scrollArea, PDFWidgetStyleProperties::OVERLAY_SCROLL_BARS);
    m_scrollArea = scrollArea;

    QWidget* body = new QWidget(scrollArea);
    body->setObjectName(QStringLiteral("toolResultBodyContent"));
    m_body = body;
    QVBoxLayout* layout = new QVBoxLayout(body);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(Helper::SECTION_GAP);

    createResultWarning(layout, body);
    createFacts(layout, body);
    createOptions(layout, body);
    createContinueWith(layout, body);
    layout->addStretch(1);

    scrollArea->setWidget(body);
    addContent(scrollArea);
}

void PDFAppToolResultDialog::createResultWarning(QVBoxLayout* layout, QWidget* parent)
{
    if (m_input.warnings.isEmpty())
    {
        return;
    }

    // D6-1 of the review of the manual: what the tool warns about is the first thing below the head, before
    // the facts and the choices. No frame of the design, the parts of the other callouts of the dialog
    PDFAppToolCallout* callout = new PDFAppToolCallout(PDFAccentHue::Amber, QStringLiteral("alert-triangle"), QString(), QString(), parent);
    callout->setObjectName(QStringLiteral("resultWarning"));
    callout->getTitleLabel()->setObjectName(QStringLiteral("resultWarningTitle"));
    callout->getTitleLabel()->setWordWrap(true);
    callout->getTextLabel()->setObjectName(QStringLiteral("resultWarningText"));

    // The texts come with updateTexts: the label is not hidden as an empty one
    callout->getTextLabel()->setVisible(true);
    m_resultWarning = callout;
    layout->addWidget(callout);
}

PDFAppToolCallout* PDFAppToolResultDialog::getResultWarning() const
{
    return m_resultWarning.data();
}

QString PDFAppToolResultDialog::getResultWarningText() const
{
    QStringList lines;
    for (const QString& warning : m_input.warnings)
    {
        if (lines.size() == MAXIMUM_WARNINGS)
        {
            const int hiddenCount = int(qMin<qsizetype>(m_input.warnings.size() - MAXIMUM_WARNINGS, std::numeric_limits<int>::max()));
            lines << (hiddenCount == 1 ? tr("%Ln more warning", nullptr, hiddenCount) : tr("%Ln more warnings", nullptr, hiddenCount));
            break;
        }
        lines << warning;
    }
    if (!m_input.warningNote.isEmpty())
    {
        lines << m_input.warningNote;
    }
    return lines.join(QLatin1Char('\n'));
}

void PDFAppToolResultDialog::createFacts(QVBoxLayout* layout, QWidget* parent)
{
    using Helper = PDFAppToolResultDialogHelper;

    if (m_kind == ResultKind::WrittenFiles)
    {
        createWrittenFilesFacts(layout, parent);
        return;
    }

    if (!m_input.result.facts.empty() || m_isPartial)
    {
        PDFAppToolResultFactsPanel* panel = new PDFAppToolResultFactsPanel(parent);
        panel->setObjectName(QStringLiteral("toolResultFacts"));
        m_factsPanel = panel;
        QVBoxLayout* panelLayout = new QVBoxLayout(panel);
        panelLayout->setContentsMargins(12, 4, 12, 4);
        panelLayout->setSpacing(0);

        m_facts = new PDFKeyValueList(panel);
        for (const PDFDocumentToolFact& fact : m_input.result.facts)
        {
            m_facts->addRow(fact.title, fact.value);
        }

        // 378:4376: Left out "Annex_A.pdf · 9 pages", a row per input not in the result
        for (const PDFDocumentToolLeftOutInput& input : m_input.result.leftOutInputs)
        {
            const int pageCount = int(qBound(PDFInteger(0), input.pageCount, PDFInteger(std::numeric_limits<int>::max())));
            const QString pages = pageCount == 1 ? tr("%Ln page", nullptr, pageCount) : tr("%Ln pages", nullptr, pageCount);
            m_facts->addRow(tr("Left out"), pageCount > 0 ? tr("%1 · %2").arg(input.name.left(256), pages) : input.name.left(256));
        }
        panelLayout->addWidget(m_facts);
        layout->addWidget(panel);
    }

    // 378:4376: the amber callout of the reason below the facts - callout-amber 378:5028 is the
    // compact callout (radius 8, paddings 10 / 12, the head and the text 4 apart, the text
    // Regular 11 in lines of 13)
    if (m_isPartial)
    {
        PDFAppToolCallout* callout = new PDFAppToolCallout(PDFAccentHue::Amber, QStringLiteral("alert-triangle"), QString(), QString(), parent);
        callout->setCompactStyle();
        callout->setObjectName(QStringLiteral("partialWarning"));
        callout->getTitleLabel()->setObjectName(QStringLiteral("partialWarningTitle"));
        callout->getTextLabel()->setObjectName(QStringLiteral("partialWarningText"));
        // The reason comes with updateTexts: the text is not hidden as an empty one
        callout->getTextLabel()->setVisible(true);
        m_partialWarning = callout;
        layout->addWidget(m_partialWarning);
    }

    // The warning of chapter 4 below the facts (O31): no frame of the design, the
    // parts of 295:2621
    if (m_kind == ResultKind::ChangeDocument && (PDFAppToolResultWriter::isSignatureLost(m_outputTraits, m_state.isSigned, m_state.isOnlyCopyWritable, &m_input.result) ||
                                                 PDFAppToolResultWriter::isCopyOnly(m_outputTraits, m_state.isSigned, m_state.hasFile, m_state.isOnlyCopyWritable, &m_input.result) ||
                                                 m_state.isCopyOnlyByTool))
    {
        PDFLabel* title = nullptr;
        PDFAppParagraph* text = nullptr;
        m_signedWarning = Helper::createCallout(PDFAccentHue::Amber, QStringLiteral("alert-triangle"), &title, &text, 12, parent);
        m_signedWarning->setObjectName(QStringLiteral("signedWarning"));
        title->setObjectName(QStringLiteral("signedWarningTitle"));
        text->setObjectName(QStringLiteral("signedWarningText"));
        layout->addWidget(m_signedWarning);
    }
}

PDFAppToolResultOption* PDFAppToolResultDialog::addOption(Choice choice, QVBoxLayout* layout, QWidget* parent)
{
    PDFAppToolResultOption* option = new PDFAppToolResultOption(parent);
    m_options[choice] = option;
    m_choiceGroup->addButton(option->getRadioButton(), int(choice));
    layout->addWidget(option);
    connect(option, &PDFAppToolResultOption::selectionChanged, this, &PDFAppToolResultDialog::onChoiceToggled);
    return option;
}

void PDFAppToolResultDialog::createFileControls(QVBoxLayout* layout, bool isFullPath, bool isChecked)
{
    using Helper = PDFAppToolResultDialogHelper;

    QWidget* parent = layout->parentWidget();

    m_folder = getInitialFolder();
    m_consentedPath = m_folder;

    if (isFullPath)
    {
        // The whole path in one field and Browse… (355:9882)
        QHBoxLayout* row = new QHBoxLayout();
        row->setContentsMargins(0, 0, 0, 0);
        row->setSpacing(Helper::PATH_GAP);
        m_filePathField = new PDFLineEdit(parent);
        m_filePathField->setObjectName(QStringLiteral("resultFilePath"));
        m_filePathField->setFixedHeight(Helper::PATH_HEIGHT);
        m_filePathField->setText(QDir::toNativeSeparators(QDir(m_folder).absoluteFilePath(getSuggestedFileName())));
        row->addWidget(m_filePathField, 1);
        m_browseButton = Helper::createButton(QString(), QString(), parent);
        m_browseButton->setAutoDefault(false);
        row->addWidget(m_browseButton);
        layout->addLayout(row);
        connect(m_filePathField, &QLineEdit::textEdited, this, &PDFAppToolResultDialog::onTargetEdited);
    }
    else
    {
        // The name in its field, the folder and Browse… below it (312:7410, 809:140624)
        m_fileNameField = new PDFLineEdit(parent);
        m_fileNameField->setObjectName(QStringLiteral("resultFileName"));
        m_fileNameField->setFixedHeight(Helper::FIELD_HEIGHT);
        m_fileNameField->setText(getSuggestedFileName());
        layout->addWidget(m_fileNameField);
        connect(m_fileNameField, &QLineEdit::textEdited, this, &PDFAppToolResultDialog::onTargetEdited);

        QHBoxLayout* row = new QHBoxLayout();
        row->setContentsMargins(0, 0, 0, 0);
        row->setSpacing(PDFAppToolResultOption::DETAIL_SPACING);
        m_folderLabel = new PDFAppToolPathLabel(parent);
        m_folderLabel->setObjectName(QStringLiteral("resultFolder"));
        m_folderLabel->setPath(QDir::toNativeSeparators(m_folder));
        row->addWidget(m_folderLabel, 1, Qt::AlignVCenter);
        m_browseButton = Helper::createButton(QString(), QStringLiteral("folder-open"), parent);
        m_browseButton->setAutoDefault(false);
        row->addWidget(m_browseButton);
        layout->addLayout(row);
    }
    m_browseButton->setObjectName(QStringLiteral("browseButton"));
    connect(m_browseButton, &QPushButton::clicked, this, &PDFAppToolResultDialog::onBrowseClicked);

    // The reason of a refused name or of an existing file: below the name, in the
    // text of 448:15959
    m_nameError = PDFAppPageWidgets::createLabel(QString(), PDFThemeFonts::Role::CaptionRegular, PDFThemeColors::TextDanger, parent);
    m_nameError->setObjectName(QStringLiteral("resultNameError"));
    m_nameError->setTextFormat(Qt::PlainText);
    m_nameError->setWordWrap(true);
    m_nameError->setMinimumWidth(1);
    m_nameError->setVisible(false);
    layout->insertWidget(1, m_nameError);

    m_openCheckBox = new QCheckBox(parent);
    m_openCheckBox->setObjectName(QStringLiteral("resultOpenCheck"));
    m_openCheckBox->setChecked(isChecked);
    layout->addWidget(m_openCheckBox);
    connect(m_openCheckBox, &QCheckBox::toggled, this, &PDFAppToolResultDialog::onOpenCheckToggled);
}

void PDFAppToolResultDialog::createOptions(QVBoxLayout* layout, QWidget* parent)
{
    using Helper = PDFAppToolResultDialogHelper;

    const std::vector<Choice> choices = getChoices(m_outputTraits, m_kind, m_state);
    if (choices.empty())
    {
        return;
    }

    if (m_kind == ResultKind::FileOnly)
    {
        // Tools.md 9.3 point 11: no option cards, the controls of the file
        createFileOnlyControls(layout, parent);
        m_selectedChoice = Choice::File;
        return;
    }

    m_choiceGroup = new QButtonGroup(this);
    m_choiceGroup->setExclusive(true);

    QVBoxLayout* optionsLayout = new QVBoxLayout();
    optionsLayout->setContentsMargins(0, 0, 0, 0);
    optionsLayout->setSpacing(Helper::OPTION_GAP);

    for (const Choice choice : choices)
    {
        PDFAppToolResultOption* option = addOption(choice, optionsLayout, parent);
        switch (choice)
        {
            case Choice::Keep:
                option->setObjectName(QStringLiteral("optionKeep"));
                break;
            case Choice::Copy:
                option->setObjectName(QStringLiteral("optionCopy"));
                createFileControls(option->getControlsLayout(), false, true);
                break;
            case Choice::Overwrite:
                option->setObjectName(QStringLiteral("optionOverwrite"));
                break;
            case Choice::NewTab:
                option->setObjectName(QStringLiteral("optionNewTab"));
                break;
            case Choice::File:
                option->setObjectName(QStringLiteral("optionFile"));
                // A file of an export has the whole path (339:10301), the frame of a
                // new document does not draw it: the controls of a copy
                createFileControls(option->getControlsLayout(), m_kind == ResultKind::Files, m_kind != ResultKind::Files);
                if (m_input.isResultInThisTab && m_kind == ResultKind::NewDocument && m_openCheckBox)
                {
                    // 336:3572: the written file always opens in this tab, nothing to choose
                    m_openCheckBox->setChecked(true);
                    m_openCheckBox->setVisible(false);
                }
                break;
            case Choice::Clipboard:
                option->setObjectName(QStringLiteral("optionClipboard"));
                break;
        }
    }
    layout->addLayout(optionsLayout);

    m_selectedChoice = getPreselectedChoice(m_outputTraits, choices);
    if (PDFAppToolResultOption* option = getOption(m_selectedChoice))
    {
        option->getRadioButton()->setChecked(true);
    }
}

void PDFAppToolResultDialog::createFileOnlyControls(QVBoxLayout* layout, QWidget* parent)
{
    // The controls of a copy (the name in its field, the folder and Browse…, the reason of a refused
    // name, the check box of the opening) in a plain column - one choice has no card and no radio
    // button (tools.md 9.3 point 11; plan of step 6 of phase 2, 2.1, 2.2, 2.5)
    using Helper = PDFAppToolResultDialogHelper;

    QWidget* controls = new QWidget(parent);
    controls->setObjectName(QStringLiteral("resultFileOnly"));
    QVBoxLayout* controlsLayout = new QVBoxLayout(controls);
    controlsLayout->setContentsMargins(0, 0, 0, 0);
    m_fileOnlyControls = controls;
    createFileControls(controlsLayout, false, m_input.isFileOpenChecked);

    // 434:9276, 435:8356, 437:13887: the field "File name" (the label Medium 12 in text/secondary, 4
    // above the field, the reason of a refused name below it), the folder row and the check box are
    // the parts of the dialog, 14 apart (its gap)
    QVBoxLayout* fieldLayout = new QVBoxLayout();
    fieldLayout->setContentsMargins(0, 0, 0, 0);
    fieldLayout->setSpacing(Helper::FIELD_LABEL_GAP);
    m_fileNameLabel = PDFAppPageWidgets::createLabel(QString(), QFont::Medium, 12, PDFThemeColors::TextSecondary, controls);
    m_fileNameLabel->setObjectName(QStringLiteral("resultFileNameLabel"));
    m_fileNameLabel->setBuddy(m_fileNameField);
    controlsLayout->removeWidget(m_fileNameField);
    controlsLayout->removeWidget(m_nameError);
    fieldLayout->addWidget(m_fileNameLabel);
    fieldLayout->addWidget(m_fileNameField);
    fieldLayout->addWidget(m_nameError);
    controlsLayout->insertLayout(0, fieldLayout);
    controlsLayout->setSpacing(Helper::SECTION_GAP);
    layout->addWidget(controls);

    // An export has the check box only with a text of its tool (484:18811 "Open the report when it is
    // saved"; 480:15368, 478:15674 have none)
    if (m_isExport && m_input.fileOpenText.isEmpty() && m_openCheckBox)
    {
        m_openCheckBox->setChecked(false);
        m_openCheckBox->setVisible(false);
        m_isOpenCheckedByUser = false;
    }
}

void PDFAppToolResultDialog::updateOpenCheckLock()
{
    if (m_kind != ResultKind::FileOnly || !m_openCheckBox)
    {
        return;
    }

    // Q6.16: the next tool runs on the opened copy, so a chosen tool opens it; the check box is
    // locked while a tool is chosen and gets back the choice of the user afterwards
    const bool isContinuing = m_continueWith && m_continueWith->getSelectedChoice() >= 0;
    const QSignalBlocker blocker(m_openCheckBox);
    m_openCheckBox->setChecked(isContinuing || m_isOpenCheckedByUser);
    m_openCheckBox->setEnabled(!isContinuing);
}

void PDFAppToolResultDialog::createContinueWith(QVBoxLayout* layout, QWidget* parent)
{
    // Not for an export (K20), not for an analysis, which has no result to go on with, and
    // not for a partial result (tools.md 9.3 point 12, 378:4376); a file only offers it, when its
    // tool does (Redact, Q6.16 - not Sign and Timestamp, the rule of isOfferingSuccessors below)
    if ((m_kind != ResultKind::ChangeDocument && m_kind != ResultKind::NewDocument && m_kind != ResultKind::FileOnly) || m_isPartial)
    {
        return;
    }

    // Nor after the export of an analysis: a file of data, nothing to go on with (owner answer Q7.15)
    if (m_isExport)
    {
        return;
    }

    // Nor after a change of the security (the tools of Encryption: tools.md 10.3, 430:3226)
    if (m_input.tool && !PDFDocumentToolUsage::isOfferingSuccessors(m_input.tool->getId()))
    {
        return;
    }

    m_continueWith = new PDFContinueWith(parent);
    m_continueWith->setObjectName(QStringLiteral("toolResultContinueWith"));

    // The scroll area takes the larger of the height for the width and of the minimal
    // height of its widget, and that one is of the smallest width with more wrapped lines
    m_continueWith->setMinimumHeight(1);

    // Its minimal width has the longest word of each name: a long word of another language is
    // elided in its tile, the row is never wider than the card, which does not scroll sideways
    m_continueWith->setMinimumWidth(1);
    connect(m_continueWith, &PDFContinueWith::selectedChoiceChanged, this, &PDFAppToolResultDialog::onContinueChanged);
    connect(m_continueWith, &PDFContinueWith::anotherToolRequested, this, &PDFAppToolResultDialog::onAnotherToolRequested);

    if (m_input.tool)
    {
        // Every tool of the catalog (owner answer B): the suggestions are not limited to
        // the implemented ones
        QStringList toolIds = m_input.tool->getDefaultSuccessors();
        if (m_context && m_context->getDatabase())
        {
            PDFDocumentToolAvailability availability;
            availability.hasDocument = true;
            availability.isDocumentLocked = m_state.isLocked;

            // A tool, which needs an OCR engine, is offered only by an installation that has one
            availability.isTesseractAvailable = PDFAppOcrEngine::isEngineAvailable();
            availability.isScannerAvailable = PDFScannerBackendFactory::isBuilt();
            toolIds = PDFDocumentToolUsage(m_context->getDatabase()).getSuggestions(m_input.tool->getId(), availability);
        }

        QList<PDFContinueWith::Choice> continueChoices;
        for (const QString& toolId : toolIds)
        {
            if (const PDFDocumentToolCatalogEntry* tool = PDFDocumentToolCatalog::findTool(toolId))
            {
                PDFContinueWith::Choice choice;
                choice.name = tool->getTitle();
                choice.iconName = tool->getIconName();
                choice.hue = PDFAppToolPresentation::getHue(tool->getHue());
                continueChoices << choice;
                m_continueToolIds << toolId;
            }
        }
        m_continueWith->setChoices(continueChoices);
    }
    layout->addWidget(m_continueWith);
}

PDFAppToolResultOption* PDFAppToolResultDialog::getOption(Choice choice) const
{
    const auto it = m_options.find(choice);
    return it != m_options.cend() ? it->second.data() : nullptr;
}

void PDFAppToolResultDialog::selectChoice(Choice choice)
{
    if (PDFAppToolResultOption* option = getOption(choice))
    {
        option->getRadioButton()->setChecked(true);
    }
}

QString PDFAppToolResultDialog::getDefaultTitle() const
{
    const QString toolTitle = m_input.tool ? m_input.tool->getTitle() : QString();
    if (m_isPartial)
    {
        const int count = getLeftOutCount();
        return count == 1 ? tr("%1 finished without %Ln file", nullptr, count).arg(toolTitle) : tr("%1 finished without %Ln files", nullptr, count).arg(toolTitle);
    }
    if (m_isStoppedRun)
    {
        // 403:29978 "Split stopped"
        return tr("%1 stopped").arg(toolTitle);
    }
    if (isFinishedWithErrors())
    {
        // 339:7293 "PDF to Images finished with errors"
        return tr("%1 finished with errors").arg(toolTitle);
    }
    return tr("%1 finished").arg(toolTitle);
}

int PDFAppToolResultDialog::getLeftOutCount() const
{
    return int(qMin<size_t>(m_input.result.leftOutInputs.size(), size_t(std::numeric_limits<int>::max())));
}

QString PDFAppToolResultDialog::getDefaultSubtitle() const
{
    if (m_isPartial)
    {
        return tr("The new document is ready, but it is not complete.");
    }

    switch (m_kind)
    {
        case ResultKind::ChangeDocument:
            return tr("Nothing has been written yet – choose what to do with the result.");
        case ResultKind::NewDocument:
            return tr("The new document is ready – choose what to do with it.");
        case ResultKind::FileOnly:
            if (m_isExport)
            {
                // 480:15368, 478:15674
                return tr("Nothing has been written yet – choose where to save the file.");
            }

            // No frame of the design names it (the tools give their own subtitles of 434:9276,
            // 435:8356, 437:13887 by PDFAppToolResultInput::subtitle)
            return tr("Nothing has been written yet – choose where the new file goes. The open document stays as it is.");
        case ResultKind::Files:
            return tr("Nothing has been written yet – choose what to do with the result.");
        case ResultKind::WrittenFiles:
        {
            if (PDFAppToolResultDialogHelper::isImageExport(m_outputTraits))
            {
                // 339:6505 "1,592 images were written to the folder Exports.", 339:7293 "1,589 of 1,592
                // images were written to the folder Exports; 3 files failed.", 356:12504 "411 of 1,592
                // images were written to the folder Exports before you stopped the export."
                const PDFDocumentToolResult& result = m_input.result;
                const QString folder = PDFAppToolResultDialogHelper::getFolderName(getWrittenFolder());
                const int written = int(result.writtenFiles.size());
                const int total = written + int(result.notWrittenFiles.size());
                if (m_isStoppedRun)
                {
                    return (written == 1 ? tr("%1 of %2 was written to the folder %3 before you stopped the export.") : tr("%1 of %2 were written to the folder %3 before you stopped the export."))
                            .arg(PDFAppLocale::formatNumber(qint64(written)), PDFDocumentToolFormat::formatImageCount(total), folder);
                }
                if (isFinishedWithErrors())
                {
                    return (written == 1 ? tr("%1 of %2 was written to the folder %3; %4 failed.") : tr("%1 of %2 were written to the folder %3; %4 failed."))
                            .arg(PDFAppLocale::formatNumber(qint64(written)), PDFDocumentToolFormat::formatImageCount(total), folder, PDFDocumentToolFormat::formatFileCount(qint64(result.failedFiles.size())));
                }
                return (written == 1 ? tr("1 image was written to the folder %1.") : tr("%Ln images were written to the folder %1.", nullptr, written)).arg(folder);
            }

            // 383:11374 "Handbook.pdf was not changed.", 403:29978 with the settings, which stay
            const QString documentName = QFileInfo(m_snapshot.filePath).fileName();
            const QString unchanged = documentName.isEmpty() ? tr("The document was not changed.") : tr("%1 was not changed.").arg(documentName);
            return m_isStoppedRun ? tr("%1 The settings stay as they are, so the tool can be run again.").arg(unchanged) : unchanged;
        }
        case ResultKind::Analysis:
            return tr("Nothing has been changed.");
    }
    return QString();
}

void PDFAppToolResultDialog::updateContinueNames()
{
    if (!m_continueWith || m_continueToolIds.isEmpty())
    {
        return;
    }

    // The names come from the catalog in the current language; the chosen tool stays
    QList<PDFContinueWith::Choice> choices = m_continueWith->getChoices();
    for (qsizetype i = 0; i < choices.size() && i < m_continueToolIds.size(); ++i)
    {
        if (const PDFDocumentToolCatalogEntry* tool = PDFDocumentToolCatalog::findTool(m_continueToolIds[i]))
        {
            choices[i].name = tool->getTitle();
        }
    }

    const int selected = m_continueWith->getSelectedChoice();
    m_continueWith->setChoices(choices);
    m_continueWith->setSelectedChoice(selected);
}

void PDFAppToolResultDialog::updateTexts()
{
    const QString title = m_input.title.isEmpty() ? getDefaultTitle() : m_input.title;
    const QString subtitle = m_isDisplayVersion ? PDFAppDocument::getPagedXFARefusalText() : (m_input.subtitle.isEmpty() ? getDefaultSubtitle() : m_input.subtitle);
    setTitle(title);
    setText(subtitle);
    m_titleLabel->setText(title);
    m_subtitleLabel->setText(subtitle);
    if (m_reportLink)
    {
        m_reportLink->setText(m_isReportCopied ? tr("Report copied") : tr("Copy report"));
    }

    if (m_resultWarning)
    {
        const QString warningTitle = m_input.warningTitle.isEmpty() ? tr("Check the result") : m_input.warningTitle;
        const QString warningText = getResultWarningText();
        m_resultWarning->setTexts(warningTitle, warningText);
        m_resultWarning->setAccessibleName(warningTitle);
        m_resultWarning->setAccessibleDescription(warningText);

        // A screen reader reads the description of the dialog when it opens
        setAccessibleDescription(QStringList({ subtitle, warningTitle, warningText }).join(QLatin1Char('\n')));
    }

    if (m_signedWarning)
    {
        // The strings of chapter 4 of the plan; without a file the result can be kept (F5), no
        // frame of the design (owner 2026-11-02)
        if (PDFLabel* warningTitle = m_signedWarning->findChild<PDFLabel*>(QStringLiteral("signedWarningTitle")))
        {
            // The reason of the tool (PDFAppToolResultInput::copyOnlyTitle) comes after the certification
            const QString toolTitle = m_input.copyOnlyTitle.isEmpty() ? tr("Only a copy can be saved") : m_input.copyOnlyTitle;
            warningTitle->setText(m_state.isCertificationRemoved ? tr("The certification is removed in the copy")
                                  : m_state.isCopyOnlyByTool ? toolTitle
                                  : !m_state.isSigned ? tr("Only a copy can be saved")
                                                      : (m_state.hasFile ? tr("The signatures of the copy will not be valid") : tr("The signatures will stop being valid")));
        }
        if (PDFAppParagraph* warningText = m_signedWarning->findChild<PDFAppParagraph*>(QStringLiteral("signedWarningText")))
        {
            if (m_state.isCopyOnlyByTool && !m_state.isCertificationRemoved)
            {
                warningText->setText(m_input.copyOnlyText);
            }
            else if (m_state.isCertificationRemoved)
            {
                // Q12, R10 of step 3: no level of a certification allows a change of the pages
                // (ISO 32000-2, 12.8.2.2, Table 257), an incremental update would show it broken
                warningText->setText(tr("The document is certified and its certification allows no change of the pages. Only a copy without the certification and the signatures can be saved, written whole; the open document and its file stay as they are."));
            }
            else if (m_state.isOnlyCopyWritable)
            {
                // The file is damaged: the reason is not the tool
                warningText->setText(m_state.hasFile ? tr("The file is damaged, so PDF4QT does not change it. Only a copy can be saved; the open document and its file stay as they are.")
                                                     : tr("This document comes from a damaged file, so it cannot keep the signed revision. When you save the result, its signatures will no longer be valid."));
            }
            else
            {
                warningText->setText(m_state.hasFile ? tr("This tool rewrites the whole file, so it cannot keep the signed revision. Only a copy can be saved; the open document and its file stay as they are.")
                                                     : tr("This tool rewrites the whole file, so it cannot keep the signed revision. When you save the result, its signatures will no longer be valid."));
            }
        }
    }

    if (m_partialWarning && !m_input.result.leftOutInputs.empty())
    {
        // 378:4376 (K36 corrected): "Annex_A.pdf could not be copied" and the reason of the core (Q5: the copy of
        // the input failed during the run; the text of the frame about a change on the disk
        // is not used, K36)
        const std::vector<PDFDocumentToolLeftOutInput>& leftOut = m_input.result.leftOutInputs;
        const int count = getLeftOutCount();
        if (PDFLabel* warningTitle = m_partialWarning->findChild<PDFLabel*>(QStringLiteral("partialWarningTitle")))
        {
            warningTitle->setText(count == 1 ? tr("%1 could not be copied").arg(leftOut.front().name.left(256)) : tr("%Ln files could not be copied", nullptr, count));
        }
        if (PDFAppParagraph* warningText = m_partialWarning->findChild<PDFAppParagraph*>(QStringLiteral("partialWarningText")))
        {
            QStringList reasons;
            for (const PDFDocumentToolLeftOutInput& input : leftOut)
            {
                const QString reason = input.reason.isEmpty() ? tr("Its pages could not be copied.") : input.reason.left(512);
                reasons << (count == 1 ? reason : tr("%1: %2").arg(input.name.left(256), reason));
                if (reasons.size() >= MAXIMUM_LEFT_OUT_REASONS)
                {
                    break;
                }
            }
            reasons << tr("The other files are in the new document; Discard result returns to the list of files.");
            warningText->setText(reasons.join(QStringLiteral(" ")));
        }
    }

    const bool isCopyOnly = m_state.isCopyOnlyByTool || PDFAppToolResultWriter::isCopyOnly(m_outputTraits, m_state.isSigned, m_state.hasFile, m_state.isOnlyCopyWritable, &m_input.result);
    const Choice preselected = getPreselectedChoice(m_outputTraits, getChoices(m_outputTraits, m_kind, m_state));
    const QString documentFileName = QFileInfo(m_snapshot.filePath).fileName();
    for (const auto& item : m_options)
    {
        PDFAppToolResultOption* option = item.second.data();
        if (!option)
        {
            continue;
        }

        switch (item.first)
        {
            case Choice::Keep:
                option->setTexts(tr("Keep in this tab"), tr("The result replaces the document in this tab. It is not saved yet and Undo brings the original back."));
                break;
            case Choice::Copy:
                option->setTexts(tr("Save as a copy"), tr("A new file is written, the open document and its file stay as they are."));
                break;
            case Choice::Overwrite:
                option->setTexts(tr("Overwrite the original file"), tr("The result replaces the document and is saved to %1 right away.").arg(documentFileName));
                break;
            case Choice::NewTab:
                if (m_input.isResultInThisTab)
                {
                    // 336:3572: the new document replaces the own tab of the tool (R16)
                    option->setTexts(tr("Open in this tab"), tr("The new document opens here as an unsaved document. Save it whenever you want."));
                }
                else
                {
                    option->setTexts(tr("Open in a new tab"), tr("The new document opens unsaved. Save it when you are ready."));
                }
                break;
            case Choice::File:
                if (m_kind == ResultKind::Files)
                {
                    option->setTexts(tr("Save as a file"), m_input.fileDescription.isEmpty() ? tr("The result is written to a new file. The document is not changed.") : m_input.fileDescription);
                }
                else if (m_input.isResultInThisTab)
                {
                    option->setTexts(tr("Save as a file"), tr("The PDF is written to a file you choose and then opened in this tab."));
                }
                else
                {
                    option->setTexts(tr("Save as a file"), tr("The document is written to a file of your choice."));
                }
                break;
            case Choice::Clipboard:
                option->setTexts(tr("Copy to clipboard"), tr("The whole text is put on the clipboard. Nothing is written to disk."));
                break;
        }

        // A single choice recommends nothing (chapter 4), 378:3674 has no tag; Open in this tab
        // is Recommended (336:3572)
        const bool isRecommendedKind = m_kind != ResultKind::NewDocument || m_input.isResultInThisTab;
        option->setTagText(!isCopyOnly && isRecommendedKind && item.first == preselected ? tr("Recommended") : QString());
    }

    if (m_browseButton)
    {
        m_browseButton->setText(tr("Browse…"));
    }
    if (m_fileNameLabel)
    {
        // 434:9646
        m_fileNameLabel->setText(tr("File name"));
    }
    if (m_openCheckBox)
    {
        if (m_kind == ResultKind::FileOnly)
        {
            // The text of the tool ("Open the signed copy in a new tab", 434:9276)
            m_openCheckBox->setText(m_input.fileOpenText.isEmpty() ? tr("Open the file in a new tab") : m_input.fileOpenText);
        }
        else
        {
            m_openCheckBox->setText(m_kind == ResultKind::Files ? tr("Open the folder afterwards") : (m_kind == ResultKind::NewDocument ? tr("Open the file in a new tab") : tr("Open the copy in a new tab")));
        }
    }
    if (m_discardButton)
    {
        // An export discards only its file, the result stays in the tool (480:15368, 484:18811 "Discard")
        m_discardButton->setText(m_kind == ResultKind::WrittenFiles ? tr("Delete Written Files") : (m_isExport ? tr("Discard") : tr("Discard result")));
    }
    if (m_closeButton)
    {
        m_closeButton->setText(tr("Close"));
    }
    if (m_kind == ResultKind::WrittenFiles && m_facts)
    {
        // 383:11374: Files, Folder, Size; 403:29978: Written, Not written, Folder - and the other
        // facts of the tool (attachments, tags, ...)
        const PDFDocumentToolResult& result = m_input.result;
        QStringList writtenNames;
        for (const QString& path : result.writtenFiles)
        {
            writtenNames << QFileInfo(path).fileName();
        }
        const int fileCount = int(result.writtenFiles.size() + result.notWrittenFiles.size());
        m_facts->clear();
        if (PDFAppToolResultDialogHelper::isImageExport(m_outputTraits))
        {
            // 339:6505 Files, Total size, Time; 339:7293 Written, Failed, Time; 356:12504 Written, Not
            // exported, Time; 341:8462 Files, Left out, Total size, Time: the facts of the tool in
            // their order. The rendering issues and the failed files are lists below them.
            for (const PDFDocumentToolFact& fact : result.facts)
            {
                if (fact.id != QLatin1String("renderingIssues"))
                {
                    m_facts->addRow(fact.title, fact.value);
                }
            }
        }
        else if (m_isStoppedRun)
        {
            m_facts->addRow(tr("Written"), tr("%1 of %Ln · %2", nullptr, fileCount).arg(PDFAppLocale::formatNumber(qint64(writtenNames.size())), PDFDocumentToolFileOutput::formatFileNames(writtenNames)));
            m_facts->addRow(tr("Not written"), PDFDocumentToolFileOutput::formatFileNames(result.notWrittenFiles));
            m_facts->addRow(tr("Folder"), QDir::toNativeSeparators(getWrittenFolder()), PDFComponentPainter::TextKind::Path);
        }
        else
        {
            m_facts->addRow(tr("Files"), tr("%Ln · %1", nullptr, int(writtenNames.size())).arg(PDFDocumentToolFileOutput::formatFileNames(writtenNames)));
            m_facts->addRow(tr("Folder"), QDir::toNativeSeparators(getWrittenFolder()), PDFComponentPainter::TextKind::Path);
            qint64 size = 0;
            for (const QString& path : result.writtenFiles)
            {
                size += QFileInfo(path).size();
            }
            m_facts->addRow(tr("Size"), tr("%1 in total").arg(PDFAppLocale::formatDataSize(size, 1, QLocale::DataSizeTraditionalFormat)));
            if (!result.notWrittenFiles.isEmpty())
            {
                m_facts->addRow(tr("Not written"), tr("%Ln · %1", nullptr, int(result.notWrittenFiles.size())).arg(PDFDocumentToolFileOutput::formatFileNames(result.notWrittenFiles)));
            }
        }
        for (const PDFDocumentToolFact& fact : result.facts)
        {
            if (!PDFAppToolResultDialogHelper::isImageExport(m_outputTraits) && fact.id != QLatin1String("files") && fact.id != QLatin1String("size") && fact.id != QLatin1String("notWritten"))
            {
                m_facts->addRow(fact.title, fact.value);
            }
        }

        // K4.11: the lists of the problems of the pages (339:6505) and of the failed files (339:7293)
        PDFAppToolResultDialogHelper::fillProblemRows(findChild<QWidget*>(QStringLiteral("toolResultIssueList")), result, false);
        PDFAppToolResultDialogHelper::fillProblemRows(findChild<QWidget*>(QStringLiteral("toolResultFailedList")), result, true);
        if (PDFLabel* issuesTitle = findChild<PDFLabel*>(QStringLiteral("toolResultIssuesTitle")))
        {
            issuesTitle->setText(tr("Rendering issues"));
        }
        if (PDFTag* tag = findChild<PDFTag*>(QStringLiteral("toolResultIssuesTag")))
        {
            tag->setText(PDFDocumentToolFormat::formatPageCount(PDFAppToolResultDialogHelper::getIssuePageCount(result)));
        }
        if (PDFAppParagraph* note = findChild<PDFAppParagraph*>(QStringLiteral("toolResultRetryNote")))
        {
            note->setText(result.failedFiles.size() == 1 ? tr("The export settings are kept. Retry writes only the missing file; Choose Folder writes it somewhere else.")
                                                         : tr("The export settings are kept. Retry writes only the %Ln missing files; Choose Folder writes them somewhere else.", nullptr, int(result.failedFiles.size())));
        }
    }
    if (m_retryButton)
    {
        // 339:7293 "Retry 3 Files"
        m_retryButton->setText(m_input.result.failedFiles.size() == 1 ? tr("Retry 1 File") : tr("Retry %Ln Files", nullptr, int(m_input.result.failedFiles.size())));
    }
    if (m_chooseFolderButton)
    {
        m_chooseFolderButton->setText(tr("Choose Folder…"));
    }
    if (m_openFilesCheckBox)
    {
        const int count = int(m_input.result.writtenFiles.size());
        m_openFilesCheckBox->setText(count > MAXIMUM_OPENED_FILES ? tr("Open the first %Ln files in new tabs", nullptr, MAXIMUM_OPENED_FILES) : tr("Open the files in new tabs"));
    }
    if (m_writeErrorTitle)
    {
        m_writeErrorTitle->setText(getFailedWriteTitle());
    }
    if (m_chooseLocationButton)
    {
        m_chooseLocationButton->setText(tr("Choose location…"));
    }
    if (m_continueWith)
    {
        m_continueWith->setTitle(tr("Then continue with"));
        m_continueWith->setTitleNote(tr("optional"));
        m_continueWith->setLinkText(tr("Another tool…"));
        m_continueWith->setCaption(tr("Nothing is chosen – the tool just finishes."));
        m_continueWith->setCurrentToolName(m_input.tool ? m_input.tool->getTitle() : QString());
        updateContinueNames();
    }
    if (m_nameError && m_isReplaceConfirmed)
    {
        m_nameError->setText(tr("A file of this name exists already. Replace it, or enter another name."));
    }
    updateConfirmButton();
}

QString PDFAppToolResultDialog::getFailedWriteTitle() const
{
    if (m_isFileWrittenError || m_selectedChoice == Choice::Keep)
    {
        return tr("The document in this tab was not changed");
    }
    return m_selectedChoice == Choice::Copy ? tr("The copy could not be written") : tr("The file could not be written");
}

QString PDFAppToolResultDialog::getConfirmText() const
{
    if (m_isReplaceConfirmed)
    {
        return tr("Replace File");
    }

    const bool isContinuing = m_continueWith && !m_continueWith->isHidden() && m_continueWith->getSelectedChoice() >= 0;
    if (m_kind == ResultKind::Analysis)
    {
        return tr("Close");
    }
    if (m_kind == ResultKind::WrittenFiles)
    {
        return tr("Open Folder");
    }

    switch (m_selectedChoice)
    {
        case Choice::Keep:
            return isContinuing ? tr("Keep and Continue") : tr("Keep in This Tab");
        case Choice::Copy:
            return isContinuing ? tr("Save Copy and Continue") : tr("Save Copy");
        case Choice::Overwrite:
            return isContinuing ? tr("Overwrite and Continue") : tr("Overwrite File");
        case Choice::NewTab:
            return isContinuing ? tr("Open and Continue") : tr("Open Document");
        case Choice::File:
            if (isContinuing)
            {
                return tr("Save and Continue");
            }
            return m_input.fileConfirmText.isEmpty() ? tr("Save File") : m_input.fileConfirmText;
        case Choice::Clipboard:
            return tr("Copy to Clipboard");
    }
    return QString();
}

QString PDFAppToolResultDialog::getConfirmIconName() const
{
    if (m_kind == ResultKind::Analysis)
    {
        return QStringLiteral("check");
    }
    if (m_kind == ResultKind::WrittenFiles)
    {
        return QStringLiteral("folder-open");
    }

    switch (m_selectedChoice)
    {
        case Choice::Keep:
            return QStringLiteral("check");
        case Choice::Copy:
            // 296:2761, 438:14342 (icon/save-as)
            return QStringLiteral("save-as");
        case Choice::Overwrite:
            return QStringLiteral("save");
        case Choice::NewTab:
            return QStringLiteral("external-link");
        case Choice::File:
            // 339:10323 confirms an export by the check mark; the file only saves a copy (icon/save-as of
            // btn-dlg-save 434:9674, 435:8356, 437:13887)
            if (m_kind == ResultKind::FileOnly)
            {
                return QStringLiteral("save-as");
            }
            return m_kind == ResultKind::Files ? QStringLiteral("check") : QStringLiteral("save");
        case Choice::Clipboard:
            return QStringLiteral("copy");
    }
    return QString();
}

void PDFAppToolResultDialog::updateConfirmButton()
{
    if (m_confirmButton)
    {
        m_confirmButton->setText(getConfirmText());
        m_confirmButton->setIcon(PDFThemeIcons::getIcon(getConfirmIconName()));
    }
}

void PDFAppToolResultDialog::updateContinueVisibility()
{
    if (!m_continueWith)
    {
        return;
    }

    if (m_kind == ResultKind::FileOnly)
    {
        // Q6.16: always offered, a chosen tool opens the copy (updateOpenCheckLock)
        m_continueWith->setVisible(true);
        updateOpenCheckLock();
        return;
    }

    // Then continue with runs on the opened copy: without it there is nothing to run
    // on (F11)
    const bool isFileChoice = m_selectedChoice == Choice::Copy || m_selectedChoice == Choice::File;
    const bool isOffered = !isFileChoice || !m_openCheckBox || m_openCheckBox->isChecked();
    if (!isOffered && m_continueWith->getSelectedChoice() >= 0)
    {
        m_continueWith->setSelectedChoice(-1);
    }
    m_continueWith->setVisible(isOffered);
}

bool PDFAppToolResultDialog::isLocationChoice() const
{
    return m_selectedChoice == Choice::Copy || m_selectedChoice == Choice::File;
}

void PDFAppToolResultDialog::onChoiceToggled()
{
    if (!m_choiceGroup)
    {
        return;
    }

    const int id = m_choiceGroup->checkedId();
    if (id >= 0)
    {
        m_selectedChoice = Choice(id);
    }

    clearStates();
    updateContinueVisibility();
    updateConfirmButton();
    adaptToHost();
}

void PDFAppToolResultDialog::onOpenCheckToggled()
{
    // The choice of the user (the lock of Q6.16 changes the check box without the signal)
    if (m_openCheckBox && m_openCheckBox->isEnabled())
    {
        m_isOpenCheckedByUser = m_openCheckBox->isChecked();
    }
    updateContinueVisibility();
    updateConfirmButton();
    adaptToHost();
}

void PDFAppToolResultDialog::onContinueChanged()
{
    updateOpenCheckLock();
    updateConfirmButton();
}

void PDFAppToolResultDialog::onTargetEdited()
{
    clearStates();
    updateConfirmButton();
    adaptToHost();
}

void PDFAppToolResultDialog::setTargetInvalid(bool isInvalid)
{
    if (m_fileNameField)
    {
        m_fileNameField->setInvalid(isInvalid);
    }
    if (m_filePathField)
    {
        m_filePathField->setInvalid(isInvalid);
    }
}

void PDFAppToolResultDialog::clearStates()
{
    m_isReplaceConfirmed = false;
    m_isFileWrittenError = false;
    setTargetInvalid(false);
    if (m_nameError)
    {
        m_nameError->setVisible(false);
    }
    if (m_writeError)
    {
        m_writeError->setVisible(false);
    }
    if (!m_statusError.isEmpty())
    {
        m_statusError.clear();
        Q_EMIT statusTextChanged(getStatusText());
    }
}

QString PDFAppToolResultDialog::getInitialFolder() const
{
    // The folder of the document (T1); no file: the folder given by the shell (an export without a run),
    // else the documents of the user
    if (!m_snapshot.filePath.isEmpty())
    {
        return QFileInfo(m_snapshot.filePath).absolutePath();
    }
    if (!m_input.initialFolder.isEmpty())
    {
        return m_input.initialFolder;
    }

    const QString documents = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    return documents.isEmpty() ? QDir::homePath() : documents;
}

QString PDFAppToolResultDialog::getOriginFilePath() const
{
    const PDFAppDocument* document = m_runner ? m_runner->getDocument() : nullptr;
    return document ? document->getOriginFilePath() : m_snapshot.filePath;
}

const PDFDocumentToolOutputDocument* PDFAppToolResultDialog::findOutput(PDFDocumentToolOutputDocument::Kind kind) const
{
    for (const PDFDocumentToolOutputDocument& output : m_input.result.documents)
    {
        if (output.kind == kind && !output.document.isNull())
        {
            return &output;
        }
    }
    return nullptr;
}

QString PDFAppToolResultDialog::getSuggestedFileName() const
{
    QString name;
    if ((m_kind == ResultKind::Files || m_isExport) && !m_input.result.outputs.empty())
    {
        name = m_input.result.outputs.front().suggestedFileName;
    }
    else if (!m_input.result.documents.empty())
    {
        name = m_input.result.documents.front().suggestedFileName;
    }

    // The name comes from the name of a file (T2): a hostile one is not offered
    if (PDFAppToolPathRules::checkFileName(name) == PDFAppToolPathRules::NameProblem::None)
    {
        return name;
    }

    // A copy never takes the name of its document (the file of the tab is refused): the
    // default name of files.save_copy of an assistant
    const QString base = QFileInfo(m_snapshot.filePath).completeBaseName();
    const bool isSafe = !base.isEmpty() && PDFAppToolPathRules::checkFileName(base + QStringLiteral("_copy.pdf")) == PDFAppToolPathRules::NameProblem::None;
    if (m_kind == ResultKind::Files)
    {
        return (isSafe ? base : tr("Result")) + QStringLiteral(".txt");
    }
    if (m_isExport)
    {
        return withTargetExtension(isSafe ? base : tr("Result"));
    }
    return isSafe ? base + QStringLiteral("_copy.pdf") : tr("Result") + QStringLiteral(".pdf");
}

QString PDFAppToolResultDialog::withTargetExtension(const QString& fileName) const
{
    if (!m_isExport || m_input.result.outputs.empty())
    {
        return PDFAppToolResultDialogHelper::withPdfExtension(fileName);
    }

    // The extension of the file of the export (".csv", ".html"): the format was chosen before the dialog
    const QString extension = QFileInfo(m_input.result.outputs.front().suggestedFileName).suffix();
    if (extension.isEmpty() || QFileInfo(fileName).suffix().compare(extension, Qt::CaseInsensitive) == 0)
    {
        return fileName;
    }
    return fileName + QLatin1Char('.') + extension;
}

QString PDFAppToolResultDialog::getTargetFilePath() const
{
    if (m_filePathField)
    {
        return QDir::fromNativeSeparators(m_filePathField->text().trimmed());
    }

    if (m_fileNameField)
    {
        return QDir(m_folder).absoluteFilePath(withTargetExtension(m_fileNameField->text()));
    }
    return QString();
}

void PDFAppToolResultDialog::showNameError(const QString& text)
{
    if (m_nameError)
    {
        m_nameError->setText(text);
        m_nameError->setVisible(true);
    }
    setTargetInvalid(true);
    adaptToHost();
}

bool PDFAppToolResultDialog::checkTarget()
{
    QString fileName;
    if (m_filePathField)
    {
        // The field of the whole path: a typed location of another computer or a device
        // needs Browse…, the conscious choice of the location (T1)
        const QString path = getTargetFilePath();
        const QFileInfo info(path);
        const QString folder = info.path();
        if (!QDir::isAbsolutePath(path))
        {
            showNameError(tr("Enter the whole path of the file."));
            return false;
        }
        if (PDFAppToolPathRules::hasStream(QDir::cleanPath(path)))
        {
            showNameError(PDFAppToolPathRules::getNameProblemText(PDFAppToolPathRules::NameProblem::Stream));
            return false;
        }
        if (QDir::cleanPath(folder).compare(QDir::cleanPath(m_consentedPath), Qt::CaseInsensitive) != 0 &&
            path.compare(m_consentedPath, Qt::CaseInsensitive) != 0 && PDFAppToolPathRules::isDeviceOrNetworkPath(path))
        {
            showNameError(tr("This location is on another computer or on a device. Choose it by Browse…"));
            return false;
        }
        fileName = info.fileName();
    }
    else if (m_fileNameField)
    {
        // The typed name itself first: the extension added to "a.pdf." hides its dot
        const PDFAppToolPathRules::NameProblem typedProblem = PDFAppToolPathRules::checkFileName(m_fileNameField->text());
        if (typedProblem != PDFAppToolPathRules::NameProblem::None)
        {
            showNameError(PDFAppToolPathRules::getNameProblemText(typedProblem));
            return false;
        }
        fileName = withTargetExtension(m_fileNameField->text());
    }

    const PDFAppToolPathRules::NameProblem problem = PDFAppToolPathRules::checkFileName(fileName);
    if (problem != PDFAppToolPathRules::NameProblem::None)
    {
        showNameError(PDFAppToolPathRules::getNameProblemText(problem));
        return false;
    }

    if (isTargetOpenInTab(getTargetFilePath()))
    {
        showNameError(tr("This file is open in a tab. Choose another name."));
        return false;
    }
    return true;
}

bool PDFAppToolResultDialog::isTargetOpenInTab(const QString& filePath) const
{
    const PDFAppDocumentRegistry* registry = m_context ? m_context->getDocumentRegistry() : nullptr;
    if (!registry)
    {
        return false;
    }

    if (registry->findByCanonicalPath(filePath))
    {
        return true;
    }

    // The links are resolved only on this computer: the thread of the user interface
    // never waits for another one
    const QString canonicalPath = PDFAppToolPathRules::isDeviceOrNetworkPath(filePath) ? QString() : QFileInfo(filePath).canonicalFilePath();
    return registry->findByCanonicalPath(canonicalPath) != nullptr;
}

void PDFAppToolResultDialog::placeWriteError()
{
    // The error stays at the choice, which failed (tools.md 9.3 point 16): in the
    // controls of a choice, above its last check box (316:7764)
    using Helper = PDFAppToolResultDialogHelper;

    PDFAppToolResultOption* option = getOption(m_selectedChoice);
    if (!m_writeError)
    {
        PDFLabel* title = nullptr;
        PDFAppParagraph* text = nullptr;
        m_writeError = Helper::createCallout(PDFAccentHue::Red, QStringLiteral("alert-circle"), &title, &text, 11, this);
        m_writeError->setObjectName(QStringLiteral("writeError"));
        m_writeErrorTitle = title;
        m_writeErrorTitle->setObjectName(QStringLiteral("writeErrorTitle"));
        m_writeErrorText = text;
        m_writeErrorText->setObjectName(QStringLiteral("writeErrorText"));
    }
    if (!m_chooseLocationButton)
    {
        m_chooseLocationButton = new QPushButton(tr("Choose location…"), m_writeError);
        m_chooseLocationButton->setObjectName(QStringLiteral("chooseLocationButton"));

        // Secondary also with the focus: Enter is the confirmation of the dialog (316:7770)
        m_chooseLocationButton->setAutoDefault(false);
        static_cast<QVBoxLayout*>(m_writeError->layout())->addWidget(m_chooseLocationButton, 0, Qt::AlignLeading);
        connect(m_chooseLocationButton, &QPushButton::clicked, this, &PDFAppToolResultDialog::onChooseLocationClicked);
    }

    // The file only has its controls without an option (FileOnly)
    QVBoxLayout* fileOnlyLayout = m_fileOnlyControls ? qobject_cast<QVBoxLayout*>(m_fileOnlyControls->layout()) : nullptr;
    if (option || fileOnlyLayout)
    {
        QVBoxLayout* layout = option ? option->getControlsLayout() : fileOnlyLayout;
        layout->removeWidget(m_writeError);
        m_writeError->setParent(layout->parentWidget());
        const int checkIndex = m_openCheckBox ? layout->indexOf(m_openCheckBox) : -1;
        layout->insertWidget(checkIndex >= 0 ? checkIndex : layout->count(), m_writeError);
        layout->parentWidget()->setVisible(true);
    }
}

void PDFAppToolResultDialog::showWriteError(const QString& text, bool isFileWritten)
{
    m_isFileWrittenError = isFileWritten;
    placeWriteError();
    m_chooseLocationButton->setVisible(isLocationChoice());
    setTargetInvalid(isLocationChoice());
    m_writeErrorTitle->setText(getFailedWriteTitle());
    if (isFileWritten)
    {
        // The file has the bytes of the result: nothing may say, that nothing was changed
        m_writeErrorText->setText(tr("%1 The file has been written, this tab keeps the older version until it is refreshed.").arg(text));
    }
    else
    {
        m_writeErrorText->setText(isLocationChoice() ? tr("%1 Nothing was changed – the result is still waiting. Choose another location and save again.").arg(text)
                                                     : tr("%1 Nothing was changed – the result is still waiting.").arg(text));
    }
    m_writeError->setVisible(true);

    // 316:7293: "Compress: the copy could not be written – <the reason>"
    const QString toolTitle = m_input.tool ? m_input.tool->getTitle() : QString();
    QString reason = text.trimmed();
    if (reason.endsWith(QLatin1Char('.')))
    {
        reason.chop(1);
    }
    if (isFileWritten || m_selectedChoice == Choice::Keep)
    {
        m_statusError = tr("%1: the document in this tab was not changed – %2").arg(toolTitle, reason);
    }
    else
    {
        m_statusError = m_selectedChoice == Choice::Copy ? tr("%1: the copy could not be written – %2").arg(toolTitle, reason)
                                                         : tr("%1: the file could not be written – %2").arg(toolTitle, reason);
    }
    adaptToHost();
    Q_EMIT statusTextChanged(getStatusText());

    if (m_scrollArea)
    {
        m_scrollArea->ensureWidgetVisible(m_writeError);
    }
    if (m_chooseLocationButton->isVisible())
    {
        m_chooseLocationButton->setFocus(Qt::OtherFocusReason);
    }
}

QString PDFAppToolResultDialog::getStatusText() const
{
    if (!m_statusError.isEmpty())
    {
        return m_statusError;
    }
    if (!m_input.statusText.isEmpty())
    {
        return m_input.statusText;
    }

    const QString toolTitle = m_input.tool ? m_input.tool->getTitle() : QString();
    if (m_isPartial)
    {
        // 378:4376 "Merge finished without 1 file · …"
        const int count = getLeftOutCount();
        return count == 1 ? tr("%1 finished without %Ln file · the incomplete document is waiting for your decision", nullptr, count).arg(toolTitle)
                          : tr("%1 finished without %Ln files · the incomplete document is waiting for your decision", nullptr, count).arg(toolTitle);
    }
    if (m_kind == ResultKind::WrittenFiles)
    {
        // 383:11374 "Split finished · 4 files written to C:\…", 403:29978 "Split stopped · 2 of 4 files were written to …"
        const QString folder = QDir::toNativeSeparators(getWrittenFolder());
        const int written = int(m_input.result.writtenFiles.size());
        if (PDFAppToolResultDialogHelper::isImageExport(m_outputTraits))
        {
            // 339:6505 "PDF to Images finished · 1,592 files written", 339:7293 "… · 3 of 1,592 files
            // could not be written", 356:12504 "PDF to Images stopped · 411 of 1,592 files written"
            const int total = written + int(m_input.result.notWrittenFiles.size());
            if (m_isStoppedRun)
            {
                return tr("%1 stopped · %2 of %3 written").arg(toolTitle, PDFAppLocale::formatNumber(qint64(written)), PDFDocumentToolFormat::formatFileCount(total));
            }
            if (isFinishedWithErrors())
            {
                return tr("%1 finished · %2 of %3 could not be written").arg(toolTitle, PDFAppLocale::formatNumber(qint64(m_input.result.failedFiles.size())), PDFDocumentToolFormat::formatFileCount(total));
            }
            return tr("%1 finished · %2 written").arg(toolTitle, PDFDocumentToolFormat::formatFileCount(written));
        }
        if (m_isStoppedRun)
        {
            const int total = written + int(m_input.result.notWrittenFiles.size());
            return (written == 1 ? tr("%1 stopped · %2 of %3 was written to %4") : tr("%1 stopped · %2 of %3 were written to %4"))
                    .arg(toolTitle, PDFAppLocale::formatNumber(written), PDFDocumentToolFormat::formatFileCount(total), folder);
        }
        return tr("%1 finished · %2 written to %3").arg(toolTitle, PDFDocumentToolFormat::formatFileCount(written), folder);
    }
    if (m_kind == ResultKind::FileOnly)
    {
        return tr("%1 finished · the new file is waiting for your decision").arg(toolTitle);
    }
    return m_kind == ResultKind::NewDocument ? tr("%1 finished · the new document is waiting for your decision").arg(toolTitle)
                                             : tr("%1 finished · the result is waiting for your decision").arg(toolTitle);
}

bool PDFAppToolResultDialog::isWriting() const
{
    return m_isOverwriteRunning || (m_writer && m_writer->isWriting());
}

void PDFAppToolResultDialog::setBusy(bool isBusy)
{
    if (m_confirmButton)
    {
        m_confirmButton->setEnabled(!isBusy);
    }
    if (m_discardButton)
    {
        m_discardButton->setEnabled(!isBusy);
    }
    if (m_body)
    {
        m_body->setEnabled(!isBusy);
    }
}

bool PDFAppToolResultDialog::isFileRequestPending() const
{
    return m_fileRequest && m_fileRequest->isPending();
}

void PDFAppToolResultDialog::onBrowseClicked()
{
    // A0: the file dialog answers onBrowseFileChosen / onBrowseFolderChosen (the request is a child of the dialog: a
    // dialog deleted meanwhile gets nothing); one file dialog at a time
    if (isFileRequestPending())
    {
        return;
    }

    if (m_filePathField)
    {
        m_fileRequest = PDFAppFileDialogs::requestPrintFileName(this, getTargetFilePath(), QFileInfo(getTargetFilePath()).suffix(), this,
                                                                &PDFAppToolResultDialog::onBrowseFileChosen);
    }
    else
    {
        m_fileRequest = PDFAppFileDialogs::requestExistingDirectory(this, m_folder, this, &PDFAppToolResultDialog::onBrowseFolderChosen);
    }
}

void PDFAppToolResultDialog::onBrowseFileChosen(const QString& path)
{
    // The state again: the decision taken or a write started meanwhile keeps its target; the field still there
    if (path.isEmpty() || m_isDecided || isWriting() || !m_filePathField)
    {
        return;
    }

    m_consentedPath = path;
    m_filePathField->setText(QDir::toNativeSeparators(path));

    clearStates();
    updateConfirmButton();
    adaptToHost();
}

void PDFAppToolResultDialog::onBrowseFolderChosen(const QString& folder)
{
    // The state again: the decision taken or a write started meanwhile keeps its target
    if (folder.isEmpty() || m_isDecided || isWriting())
    {
        return;
    }

    m_folder = folder;
    m_consentedPath = folder;
    if (m_folderLabel)
    {
        m_folderLabel->setPath(QDir::toNativeSeparators(folder));
    }

    clearStates();
    updateConfirmButton();
    adaptToHost();
}

void PDFAppToolResultDialog::onChooseLocationClicked()
{
    onBrowseClicked();
}

void PDFAppToolResultDialog::onConfirmClicked()
{
    confirm();
}

void PDFAppToolResultDialog::onRetryClicked()
{
    // 339:7293 (K4.11): Retry N Files writes the failed files again into the folder of the run
    if (!isWriting() && !m_isDecided)
    {
        finishWithRetry(QString());
    }
}

void PDFAppToolResultDialog::onChooseFolderClicked()
{
    // 339:7293 (K4.11): Choose Folder… writes the failed files again into another folder
    if (isWriting() || m_isDecided || isFileRequestPending())
    {
        return;
    }

    // A0: the file dialog answers onRetryFolderChosen (the request is a child of the dialog: a dialog deleted meanwhile
    // gets nothing)
    m_fileRequest = PDFAppFileDialogs::requestExistingDirectory(this, getWrittenFolder(), this, &PDFAppToolResultDialog::onRetryFolderChosen);
}

void PDFAppToolResultDialog::onRetryFolderChosen(const QString& folder)
{
    // The state again: a decision taken or a write started meanwhile wins
    if (folder.isEmpty() || m_isDecided || isWriting())
    {
        return;
    }
    finishWithRetry(folder);
}

void PDFAppToolResultDialog::finishWithRetry(const QString& folder)
{
    // The shell runs the tool with the same settings only for the failed files
    // (PDFDocumentToolShell::retryFiles); an empty folder is the folder of the run
    PDFAppToolResultOutcome outcome;
    outcome.action = PDFAppToolResultOutcome::Action::Retry;
    for (const PDFDocumentToolFileProblem& problem : m_input.result.failedFiles)
    {
        outcome.retryFileNames << problem.fileName;
    }
    outcome.retryFolder = folder;
    finishWith(outcome);
}

void PDFAppToolResultDialog::confirm()
{
    if (isWriting() || m_isDecided)
    {
        return;
    }

    PDFAppToolResultOutcome outcome;
    if (m_kind == ResultKind::Analysis)
    {
        // A refused display version: the result is gone, the tool was of no use
        outcome.action = m_isDisplayVersion ? PDFAppToolResultOutcome::Action::Discarded : PDFAppToolResultOutcome::Action::Closed;
        finishWith(outcome);
        return;
    }
    if (m_kind == ResultKind::WrittenFiles)
    {
        // Open Folder (383:11374): the folder opens after the tool closes (the navigator checks
        // the address); a stopped run keeps the tool, the folder opens through its tab
        outcome.action = m_isStoppedRun ? PDFAppToolResultOutcome::Action::Discarded : PDFAppToolResultOutcome::Action::Closed;
        outcome.isOpenFolderRequested = true;
        outcome.filePath = m_input.result.writtenFiles.isEmpty() ? QDir(getWrittenFolder()).filePath(QStringLiteral("_")) : m_input.result.writtenFiles.front();
        finishWith(outcome);
        return;
    }

    switch (m_selectedChoice)
    {
        case Choice::Keep:
            commitKeep();
            return;

        case Choice::Overwrite:
            startOverwrite();
            return;

        case Choice::Copy:
        {
            const PDFDocumentToolOutputDocument* output = findOutput(PDFDocumentToolOutputDocument::Kind::Changed);
            if (checkTarget() && output && m_writer->writeCopy(m_outputTraits, m_snapshot, output->document, getTargetFilePath(), getOriginFilePath(), m_isReplaceConfirmed, &m_input.result))
            {
                setBusy(true);
            }
            return;
        }

        case Choice::NewTab:
        {
            const PDFDocumentToolOutputDocument* output = findOutput(PDFDocumentToolOutputDocument::Kind::New);
            if (output && !output->writtenData.isEmpty())
            {
                // The run has written the document already (its size, plan of step 2 of
                // phase 2, 4.5): the new tab reads these bytes, nothing is written twice
                PDFAppToolResultWriter::Result written;
                written.isWritten = true;
                written.data = output->writtenData;
                onWriterFinished(written);
            }
            else if (output && m_writer->writeDocumentToMemory(output->document))
            {
                setBusy(true);
            }
            return;
        }

        case Choice::File:
        {
            if (!checkTarget())
            {
                return;
            }

            bool isStarted = false;
            if (m_isExport)
            {
                // The file of the export of an analysis (R7-13): the one write of an output
                isStarted = m_writer->writeOutput(m_input.result.outputs.front(), getTargetFilePath(), getOriginFilePath(), m_isReplaceConfirmed);
            }
            else if (m_kind == ResultKind::FileOnly)
            {
                // The verified bytes of the run, never a document written again (an incremental update
                // of a signature written again would destroy it; R6-27)
                const PDFDocumentToolOutputDocument* output = findOutput(PDFDocumentToolOutputDocument::Kind::New);
                if (!output || !m_writer->writeFileOnly(*output, getTargetFilePath(), getOriginFilePath(), m_isReplaceConfirmed))
                {
                    showWriteError(tr("The result has no verified file."));
                    return;
                }
                isStarted = true;
            }
            else if (m_kind == ResultKind::Files)
            {
                // R4-1: the one write of an output - the bytes, or the temporary file moved or copied
                isStarted = !m_input.result.outputs.empty() && m_writer->writeOutput(m_input.result.outputs.front(), getTargetFilePath(), getOriginFilePath(), m_isReplaceConfirmed);
            }
            else if (const PDFDocumentToolOutputDocument* output = findOutput(PDFDocumentToolOutputDocument::Kind::New))
            {
                // The bytes of the run, when it has written the document (4.5: one write)
                isStarted = output->writtenData.isEmpty() ? m_writer->writeDocument(output->document, getTargetFilePath(), getOriginFilePath(), m_isReplaceConfirmed)
                                                          : m_writer->writeFile(output->writtenData, getTargetFilePath(), getOriginFilePath(), m_isReplaceConfirmed);
            }
            if (isStarted)
            {
                setBusy(true);
            }
            return;
        }

        case Choice::Clipboard:
            if (!m_input.result.outputs.empty())
            {
                // The charset of the output (Latin-1, the code page of the system)
                QStringDecoder decoder = PDFDocumentTextExporter::createDecoder(m_input.result.outputs.front().mimeType);
                const QString text = decoder.decode(m_input.result.outputs.front().data);
                QGuiApplication::clipboard()->setText(text);
                outcome.action = PDFAppToolResultOutcome::Action::CopiedToClipboard;
                finishWith(outcome);
            }
            return;
    }
}

void PDFAppToolResultDialog::commitKeep()
{
    if (!m_runner || !m_input.tool)
    {
        return;
    }

    QPointer<PDFAppToolResultDialog> guard(this);
    QString error;
    const PDFDocumentToolRunner::CommitStatus status = m_runner->commitResult(m_input.result, m_input.tool->getTitle(), &error);
    if (!guard)
    {
        return;
    }

    PDFAppToolResultOutcome outcome;
    switch (status)
    {
        case PDFDocumentToolRunner::CommitStatus::Committed:
            outcome.action = PDFAppToolResultOutcome::Action::Kept;
            finishWith(outcome);
            return;

        case PDFDocumentToolRunner::CommitStatus::Rerun:
            outcome.action = PDFAppToolResultOutcome::Action::Rerun;
            finishWith(outcome);
            return;

        case PDFDocumentToolRunner::CommitStatus::Refused:
            showWriteError(error);
            return;
    }
}

void PDFAppToolResultDialog::startOverwrite()
{
    PDFAppDocumentTab* tab = m_tab.data();
    PDFAppDocumentFileCommandHandler* handler = tab ? PDFAppDocumentFileCommandHandler::find(tab) : nullptr;
    PDFAppDocumentSaver* saver = handler ? handler->getSaver() : nullptr;
    PDFAppDocument* document = m_runner ? m_runner->getDocument() : nullptr;
    if (!saver || !document || !m_input.tool)
    {
        showWriteError(tr("The document is not available any more."));
        return;
    }

    if (document->getVersion() != m_snapshot.version)
    {
        // The document has changed under the result: the file is not touched, the
        // tool runs again on the new version
        commitKeep();
        return;
    }

    // The announcement of the write may delete the window with this dialog
    QPointer<PDFAppToolResultDialog> guard(this);
    m_isOverwriteRunning = true;
    setBusy(true);
    const bool isStarted = m_writer->overwrite(m_runner.data(), saver, m_input.result, m_input.tool->getTitle());
    if (guard && !isStarted)
    {
        m_isOverwriteRunning = false;
        setBusy(false);
        showWriteError(tr("The file cannot be written now."));
    }
}

void PDFAppToolResultDialog::onWriterFinished(const PDFAppToolResultWriter::Result& result)
{
    m_isOverwriteRunning = false;
    setBusy(false);

    if (result.isTargetExisting)
    {
        // The state of an existing file inside of the dialog (tools.md 9.3 point 11)
        m_isReplaceConfirmed = true;
        updateConfirmButton();
        showNameError(tr("A file of this name exists already. Replace it, or enter another name."));
        return;
    }

    if (!result.isWritten)
    {
        showWriteError(result.errorMessage, result.isCommitRefused);
        return;
    }

    PDFAppToolResultOutcome outcome;
    outcome.filePath = result.filePath;
    switch (m_selectedChoice)
    {
        case Choice::Copy:
            outcome.action = PDFAppToolResultOutcome::Action::CopySaved;
            break;
        case Choice::Overwrite:
            outcome.action = PDFAppToolResultOutcome::Action::Overwritten;
            break;
        case Choice::NewTab:
            outcome.action = m_input.isResultInThisTab ? PDFAppToolResultOutcome::Action::OpenedInThisTab : PDFAppToolResultOutcome::Action::OpenedInNewTab;
            break;
        default:
            outcome.action = PDFAppToolResultOutcome::Action::FileSaved;
            break;
    }

    if (m_selectedChoice == Choice::NewTab)
    {
        // The bytes are kept by the new tab
        m_input.result.outputs.clear();
        PDFDocumentToolOutputFile memory;
        memory.data = result.data;
        m_input.result.outputs.push_back(std::move(memory));
    }
    finishWith(outcome);
}

void PDFAppToolResultDialog::onDiscardClicked()
{
    if (m_kind == ResultKind::WrittenFiles)
    {
        deleteWrittenFiles();
        return;
    }
    reject();
}

void PDFAppToolResultDialog::onCloseClicked()
{
    reject();
}

QString PDFAppToolResultDialog::getWrittenFolder() const
{
    if (!m_input.result.writtenFiles.isEmpty())
    {
        return QFileInfo(m_input.result.writtenFiles.front()).absolutePath();
    }

    // Nothing written: the folder of the parameters is not known here - the folder of the document
    return m_snapshot.filePath.isEmpty() ? QString() : QFileInfo(m_snapshot.filePath).absolutePath();
}

bool PDFAppToolResultDialog::isRetryOffered(const PDFDocumentToolOutputTraits& tool, const PDFDocumentToolResult& result)
{
    // R4-20: only the two exports of step 4 write the files again; Split and Extract Pages stay
    return !result.failedFiles.empty() && PDFAppToolResultDialogHelper::isImageExport(tool);
}

bool PDFAppToolResultDialog::isFinishedWithErrors() const
{
    return m_kind == ResultKind::WrittenFiles && !m_input.result.failedFiles.empty();
}

QStringList PDFAppToolResultDialog::getDeletableFiles() const
{
    // K46: only the files this run created; an overwritten file cannot be restored
    QStringList overwritten;
    for (const QJsonValue& value : m_input.result.data.value(QStringLiteral("overwrittenFiles")).toArray())
    {
        overwritten << value.toString();
    }

    QStringList files;
    for (const QString& path : m_input.result.writtenFiles)
    {
        if (!overwritten.contains(path) && QFileInfo(path).isFile())
        {
            files << path;
        }
    }
    return files;
}

void PDFAppToolResultDialog::deleteWrittenFiles()
{
    if (isWriting() || m_isDecided)
    {
        return;
    }

    for (const QString& path : getDeletableFiles())
    {
        QFile::remove(path);
    }

    PDFAppToolResultOutcome outcome;
    outcome.action = PDFAppToolResultOutcome::Action::Discarded;
    finishWith(outcome);
}

void PDFAppToolResultDialog::createWrittenFilesFacts(QVBoxLayout* layout, QWidget* parent)
{
    // The rows are written by updateTexts (they follow the language)
    PDFAppToolResultFactsPanel* panel = new PDFAppToolResultFactsPanel(parent);
    panel->setObjectName(QStringLiteral("toolResultFacts"));
    m_factsPanel = panel;
    QVBoxLayout* panelLayout = new QVBoxLayout(panel);
    panelLayout->setContentsMargins(12, 4, 12, 4);
    panelLayout->setSpacing(0);
    m_facts = new PDFKeyValueList(panel);
    panelLayout->addWidget(m_facts);
    layout->addWidget(panel);

    // K4.11: the pages of an export with problems (339:6505: the title "Rendering issues" with the
    // tag of the count and a card of a row per page) and the failed files (339:7293: a red card of a
    // row per file and the note of Retry). The rows and the texts are made by updateTexts.
    const PDFDocumentToolResult& result = m_input.result;
    if (!result.renderingIssues.empty())
    {
        QWidget* header = new QWidget(parent);
        header->setObjectName(QStringLiteral("toolResultIssuesHeader"));
        QHBoxLayout* headerLayout = new QHBoxLayout(header);
        headerLayout->setContentsMargins(0, 0, 0, 0);
        headerLayout->setSpacing(PDFAppToolResultDialogHelper::CALLOUT_GAP);
        PDFLabel* title = PDFAppPageWidgets::createLabel(QString(), PDFThemeFonts::Role::BodySemiBold, PDFThemeColors::TextPrimary, header);
        title->setObjectName(QStringLiteral("toolResultIssuesTitle"));
        headerLayout->addWidget(title);
        PDFTag* tag = new PDFTag(header);
        tag->setObjectName(QStringLiteral("toolResultIssuesTag"));
        headerLayout->addWidget(tag);
        headerLayout->addStretch(1);
        layout->addWidget(header);

        PDFTintedCard* list = new PDFTintedCard(std::nullopt, parent);
        list->setObjectName(QStringLiteral("toolResultIssueList"));
        list->setRadius(PDFAppToolResultDialogHelper::CALLOUT_RADIUS);
        QVBoxLayout* listLayout = new QVBoxLayout(list);
        listLayout->setContentsMargins(4, 4, 4, 4);
        listLayout->setSpacing(0);
        layout->addWidget(list);
    }
    if (!result.failedFiles.empty())
    {
        PDFTintedCard* list = new PDFTintedCard(PDFAccentHue::Red, parent);
        list->setObjectName(QStringLiteral("toolResultFailedList"));
        list->setRadius(PDFAppToolResultDialogHelper::CALLOUT_RADIUS);
        QVBoxLayout* listLayout = new QVBoxLayout(list);
        listLayout->setContentsMargins(4, 4, 4, 4);
        listLayout->setSpacing(0);
        layout->addWidget(list);

        if (!m_isStoppedRun && isRetryOffered(m_outputTraits, result))
        {
            PDFAppParagraph* note = PDFAppPageWidgets::createText(QString(), PDFThemeFonts::getFont(QFont::Normal, 12), 16, PDFThemeColors::TextSecondary, parent);
            note->setObjectName(QStringLiteral("toolResultRetryNote"));
            layout->addWidget(note);
        }
    }

    // "Open the files in new tabs" (383:11374): PDF files of a finished run only (R14)
    bool isPdf = !m_input.result.writtenFiles.isEmpty();
    for (const QString& path : m_input.result.writtenFiles)
    {
        isPdf = isPdf && path.endsWith(QLatin1String(".pdf"), Qt::CaseInsensitive);
    }
    if (!m_isStoppedRun && isPdf)
    {
        m_openFilesCheckBox = new QCheckBox(parent);
        m_openFilesCheckBox->setObjectName(QStringLiteral("resultOpenFilesCheck"));
        layout->addWidget(m_openFilesCheckBox);
    }
}

void PDFAppToolResultDialog::reject()
{
    if (isWriting() || m_isDecided)
    {
        return;
    }

    PDFAppToolResultOutcome outcome;
    if (m_kind == ResultKind::WrittenFiles)
    {
        // Close: the files stay written (a finished run is a use of the tool, a stopped one
        // returns to its settings)
        outcome.action = m_isStoppedRun ? PDFAppToolResultOutcome::Action::Discarded : PDFAppToolResultOutcome::Action::Closed;
        finishWith(outcome);
        return;
    }
    outcome.action = m_kind == ResultKind::Analysis && !m_isDisplayVersion ? PDFAppToolResultOutcome::Action::Closed : PDFAppToolResultOutcome::Action::Discarded;
    finishWith(outcome);
}

void PDFAppToolResultDialog::onRunnerGone()
{
    if (m_isDecided)
    {
        return;
    }

    // The tab or the document has gone: the result has no place to go. The worker of a
    // write ends by itself. The dialog closes unanswered (step A: a popup is closed by retire; the runner is no part
    // of its subtree, so its emission goes on)
    m_isDecided = true;
    m_writer->disconnect(this);
    PDFDeferredDeletion::retire(this);
}

void PDFAppToolResultDialog::openResult(PDFAppToolResultOutcome* outcome)
{
    // Opening a document runs slots of the application: they may delete this dialog
    QPointer<PDFAppToolResultDialog> guard(this);
    PDFAppMainWindow* window = qobject_cast<PDFAppMainWindow*>(parentWidget() ? parentWidget()->window() : nullptr);

    const int continueIndex = m_continueWith ? m_continueWith->getSelectedChoice() : -1;
    if (continueIndex >= 0 && continueIndex < m_continueToolIds.size())
    {
        outcome->continueToolId = m_continueToolIds[continueIndex];
    }

    const PDFAppDocument* document = m_runner ? m_runner->getDocument() : nullptr;
    switch (outcome->action)
    {
        case PDFAppToolResultOutcome::Action::Kept:
        case PDFAppToolResultOutcome::Action::Overwritten:
            outcome->continueDocumentId = document ? document->getId() : QString();
            break;

        case PDFAppToolResultOutcome::Action::OpenedInThisTab:
            // 336:3572 (R16): the page replaces the own tab of the tool by the new document
            // (PDFAppToolCloseRequest::newDocumentData); nothing is opened here
            if (!m_input.result.outputs.empty())
            {
                outcome->newDocumentData = m_input.result.outputs.front().data;
                outcome->newDocumentTitle = QFileInfo(getSuggestedFileName()).completeBaseName();
            }
            break;

        case PDFAppToolResultOutcome::Action::CopySaved:
        case PDFAppToolResultOutcome::Action::FileSaved:
            if (m_isExport)
            {
                // 484:18811 "Open the report when it is saved": the GUI of the tool opens it (an HTML or XML
                // file is not a document of PDF4QT); nothing is opened here
                outcome->isFileOpenRequested = !m_input.fileOpenText.isEmpty() && m_openCheckBox && m_openCheckBox->isChecked();
            }
            else if (m_kind == ResultKind::Files)
            {
                outcome->isOpenFolderRequested = m_openCheckBox && m_openCheckBox->isChecked();
            }
            else if (m_input.isResultInThisTab && m_kind == ResultKind::NewDocument)
            {
                // 336:3572: the written file is then opened in this tab (the page replaces it,
                // PDFAppToolCloseRequest::newDocumentFilePath)
                outcome->isFileOpenedInThisTab = true;
            }
            else if (m_openCheckBox && m_openCheckBox->isChecked() && window)
            {
                // The copy opens in its own tab: the next tool runs on it (F11). The opening
                // runs slots of the application, which may delete the window with this dialog.
                window->openDocuments({ outcome->filePath }, 0);
                if (!guard)
                {
                    return;
                }
                if (const PDFAppDocument* opened = m_context && m_context->getDocumentRegistry() ? m_context->getDocumentRegistry()->findByCanonicalPath(outcome->filePath) : nullptr)
                {
                    outcome->continueDocumentId = opened->getId();
                }
            }
            break;

        case PDFAppToolResultOutcome::Action::OpenedInNewTab:
            if (window && !m_input.result.outputs.empty())
            {
                // After the own tab of the tool (4.5), else after the tab of the input document
                const QString title = getSuggestedFileName();
                const int index = m_input.anchorTab ? window->getTabIndexAfter(m_input.anchorTab.data()) : window->getTabIndexAfter(document);
                // The opening runs slots of the application: a slot may delete the window with
                // this dialog and the new tab, so both are checked before they are read
                const QPointer<PDFAppDocumentTab> tab = window->openDocumentFromMemoryAt(m_input.result.outputs.front().data, title, getOriginFilePath(), index);
                if (!guard)
                {
                    return;
                }
                if (tab)
                {
                    outcome->continueDocumentId = tab->getDocumentId();
                }
            }
            break;

        default:
            break;
    }

    if (m_kind != ResultKind::WrittenFiles)
    {
        return;
    }

    // Open the files in new tabs (383:11374): at most MAXIMUM_OPENED_FILES; the window opens
    // them after the modal dialogs are closed
    if (window && m_openFilesCheckBox && m_openFilesCheckBox->isChecked())
    {
        window->openDocuments(m_input.result.writtenFiles.mid(0, MAXIMUM_OPENED_FILES), 0);
        if (!guard)
        {
            return;
        }
    }

    // A stopped run keeps the tool open (403:29978): its folder opens through the tab of the
    // document, the navigator checks the address; a finished run opens it as the tool closes
    if (m_isStoppedRun && outcome->isOpenFolderRequested && m_tab)
    {
        outcome->isOpenFolderRequested = false;
        const QString folder = getWrittenFolder();
        if (!folder.isEmpty())
        {
            Q_EMIT m_tab->externalUrlRequested(QUrl::fromLocalFile(folder));
        }
    }
}

void PDFAppToolResultDialog::finishWith(PDFAppToolResultOutcome outcome)
{
    if (m_isDecided)
    {
        return;
    }
    m_isDecided = true;

    QPointer<PDFAppToolResultDialog> guard(this);

    // The operation ends with the decision (a commit has ended it already)
    if (m_runner && outcome.action != PDFAppToolResultOutcome::Action::Rerun)
    {
        m_runner->endDecision();
        if (!guard)
        {
            return;
        }
    }

    // A preview is no use of a tool, an accepted result is; an export of an analysis is not, its run was
    // (PDFDocumentToolShell records the run of a result kept in the tool)
    if (outcome.isAccepted() && !m_isExport && m_context && m_context->getDatabase() && m_input.tool)
    {
        const PDFDatabaseError error = PDFDocumentToolUsage(m_context->getDatabase()).recordRun(m_input.tool->getId(), m_input.previousToolId);
        if (error.isError())
        {
            qWarning("The use of the tool was not recorded: %s", qPrintable(error.toString()));
        }
    }

    // The dialog is closed first: a modal dialog delays the opening of documents
    QDialog::done(outcome.isAccepted() ? QDialog::Accepted : QDialog::Rejected);
    if (!guard)
    {
        return;
    }

    openResult(&outcome);
    if (guard)
    {
        Q_EMIT decided(outcome);
    }
}

void PDFAppToolResultDialog::onAnotherToolRequested()
{
    // The search of the catalog over this dialog; no nested event loop: the window may
    // be deleted while it is open
    if (m_chooser)
    {
        return;
    }

    PDFAppToolChooserDialog* chooser = new PDFAppToolChooserDialog(this);
    m_chooser = chooser;
    chooser->setAttribute(Qt::WA_DeleteOnClose);
    connect(chooser, &QDialog::finished, this, &PDFAppToolResultDialog::onChooserFinished);
    chooser->QDialog::open();
}

void PDFAppToolResultDialog::onReportLinkClicked()
{
    // The link says it first; the clipboard is the last thing (its signals reach the application)
    m_isReportCopied = true;
    if (m_reportLink)
    {
        m_reportLink->setText(tr("Report copied"));
    }
    if (QClipboard* clipboard = QGuiApplication::clipboard())
    {
        clipboard->setText(m_input.reportText);
    }
}

void PDFAppToolResultDialog::onChooserFinished(int result)
{
    const QString toolId = m_chooser ? m_chooser->getChosenToolId() : QString();
    m_chooser = nullptr;

    const PDFDocumentToolCatalogEntry* tool = result == QDialog::Accepted ? PDFDocumentToolCatalog::findTool(toolId) : nullptr;
    if (!tool || !m_continueWith)
    {
        return;
    }

    // The chosen tool takes the last place of the row, when the row is full
    qsizetype index = m_continueToolIds.indexOf(toolId);
    if (index < 0)
    {
        QList<PDFContinueWith::Choice> choices = m_continueWith->getChoices();
        PDFContinueWith::Choice choice;
        choice.name = tool->getTitle();
        choice.iconName = tool->getIconName();
        choice.hue = PDFAppToolPresentation::getHue(tool->getHue());
        if (choices.size() >= 3)
        {
            choices.removeLast();
            m_continueToolIds.removeLast();
        }
        choices << choice;
        m_continueToolIds << toolId;
        m_continueWith->setChoices(choices);
        index = m_continueToolIds.size() - 1;
    }
    m_continueWith->setSelectedChoice(int(index));
    adaptToHost();
}

void PDFAppToolResultDialog::changeEvent(QEvent* event)
{
    if (event->type() == QEvent::LanguageChange && m_titleLabel)
    {
        updateTexts();
        adaptToHost();
    }
    BaseClass::changeEvent(event);
}

void PDFAppToolResultDialog::showEvent(QShowEvent* event)
{
    BaseClass::showEvent(event);

    // The children are polished now: their heights are final
    adaptToHost();
}

void PDFAppToolResultDialog::setVisible(bool visible)
{
    if (visible)
    {
        // The card follows the window it covers
        QWidget* host = PDFAppMainWindow::findDialogHost(parentWidget());
        if (!host)
        {
            host = parentWidget();
        }

        if (host != m_host.data())
        {
            if (m_host)
            {
                m_host->removeEventFilter(this);
            }
            m_host = host;
            if (host)
            {
                PDFDeferredDeletion::installEventFilter(host, this);
            }
        }
        adaptToHost();
    }
    BaseClass::setVisible(visible);
}

bool PDFAppToolResultDialog::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == m_host.data() && event->type() == QEvent::Resize)
    {
        adaptToHost();
    }
    return BaseClass::eventFilter(watched, event);
}

void PDFAppToolResultDialog::adaptToHost()
{
    if (!m_scrollArea || !m_body)
    {
        return;
    }

    // Its controls are laid out again by the selection. The nested layouts too: a text set
    // before the event loop ran (the reason of the partial warning, 378:4376) has not
    // invalidated the cached height of its card yet, the body would be measured without it
    // and the last option would be cut off below a scroll bar
    for (QLayout* nestedLayout : m_body->findChildren<QLayout*>())
    {
        nestedLayout->invalidate();
    }
    if (QLayout* bodyLayout = m_body->layout())
    {
        bodyLayout->invalidate();
    }

    QWidget* host = m_host.data();
    const int availableWidth = host ? host->width() - 2 * HOST_MARGIN : CARD_WIDTH;
    setCardWidth(qBound(MINIMUM_CARD_WIDTH, availableWidth, int(CARD_WIDTH)));

    const int contentWidth = getContentWidth();
    const int bodyHeight = m_body->hasHeightForWidth() ? m_body->heightForWidth(contentWidth) : m_body->sizeHint().height();

    if (!host)
    {
        m_scrollArea->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        m_scrollArea->setFixedHeight(bodyHeight);
        return;
    }

    // The parts of the card around the body (the shadow is outside of the card)
    const QMargins shadowMargins = getShadowMargins();
    const int otherHeight = sizeHint().height() - shadowMargins.top() - shadowMargins.bottom() - m_scrollArea->minimumHeight();
    const int availableHeight = host->height() - 2 * HOST_MARGIN - qMax(0, otherHeight);
    const int scrollAreaHeight = qMax(int(MINIMUM_BODY_HEIGHT), qMin(bodyHeight, availableHeight));
    // A body, which fits, has no scroll bar (378:3674): the overlay bar, which became visible
    // while the area was lower, sometimes stayed with the range 0 as a full slider over the
    // facts. The height of the body is measured with every nested layout invalidated above.
    m_scrollArea->setVerticalScrollBarPolicy(bodyHeight > scrollAreaHeight ? Qt::ScrollBarAsNeeded : Qt::ScrollBarAlwaysOff);
    m_scrollArea->setFixedHeight(scrollAreaHeight);

    // The height for the width of the card is cached by the layout
    if (layout())
    {
        layout()->invalidate();
    }

    // The scroll bar lies over the content: a scrolled body keeps its width free
    if (QLayout* bodyLayout = m_body->layout())
    {
        const int scrollBarWidth = bodyHeight > scrollAreaHeight ? style()->pixelMetric(QStyle::PM_ScrollBarExtent, nullptr, m_scrollArea) : 0;
        bodyLayout->setContentsMargins(isRightToLeft() ? scrollBarWidth : 0, 0, isRightToLeft() ? 0 : scrollBarWidth, 0);
    }

    // The card lies over the canvas of the tool, when it fits; a small window: over its
    // whole body (312:7373, the case of the minimal window has no frame)
    QWidget* target = m_input.scrimTarget.data();
    const int cardHeight = otherHeight + scrollAreaHeight;
    if (!target || target->width() < getCardWidth() || target->height() < cardHeight)
    {
        target = host;
    }
    setScrimTarget(target);

    if (isVisible() && isWindow())
    {
        // A shown card takes its new size and stays centered over its target
        if (layout())
        {
            layout()->activate();
        }
        adjustSize();
        const QRect card = rect().marginsRemoved(shadowMargins);
        QRect cardRect(QPoint(0, 0), card.size());
        cardRect.moveCenter(QRect(target->mapToGlobal(QPoint(0, 0)), target->size()).center());
        move(cardRect.topLeft() - card.topLeft());
    }
}

}   // namespace pdf

#include "moc_pdfapptoolresultdialog.cpp"
