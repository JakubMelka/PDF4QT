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

// Edit Content, stage E5: the tab Structure. The contract (8) is the head comment of
// pdfappeditcontentpanels_structure.h. The frames: -structure (the tree, the header, the chips, the note),
// -structure-move (the drop line, the status text of a move).

#include "pdfappeditcontentpanels_structure.h"

#include "pdfappdocumentpanels_common.h"
#include "pdfappeditcontentcards_tag.h"
#include "pdfappeditcontentkeyboard.h"
#include "pdfappeditcontentpanels_objects.h"
#include "pdfappeditcontentregistry.h"
#include "pdfappeditcontentselection.h"
#include "pdfappeditcontentview.h"
#include "pdfappworkspace.h"

#include "pdfcomponentdelegates.h"
#include "pdfcomponentpainter.h"
#include "pdffluentwidgets.h"
#include "pdfstylepainter.h"
#include "pdfthemecolors.h"
#include "pdfthemefonts.h"
#include "pdfthemeiconengine.h"
#include "pdfwidgetstyleproperties.h"

#include "pdfcontentcommands_structure.h"
#include "pdfcontenteditsession.h"
#include "pdfcontentstructuretypes.h"
#include "pdfpainterutils.h"
#include "pdfthreadannotations.h"

#include <QAction>
#include <QApplication>
#include <QCursor>
#include <QDataStream>
#include <QDropEvent>
#include <QEvent>
#include <QFontMetricsF>
#include <QHBoxLayout>
#include <QIODevice>
#include <QItemSelection>
#include <QKeyEvent>
#include <QMenu>
#include <QMimeData>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QShowEvent>
#include <QToolButton>
#include <QVBoxLayout>
#include <QtConcurrent/QtConcurrentRun>

#include <algorithm>
#include <limits>
#include <optional>
#include <utility>

namespace pdf
{

static_assert(PDFAppEditContentStructureItemModel::MAXIMUM_OBJECT_ROWS == PDFAppEditContentObjectsModel::MAXIMUM_FORM_ROWS,
              "The object rows of the tab Structure are bounded as the form rows of the tab Objects");

/// Functions and constants of this file
class PDFAppEditContentStructureHelper
{
public:
    PDFAppEditContentStructureHelper() = delete;

    /// The internal ids of the rows, which are no element: the highest bit set (an element row has the element id + 1)
    static constexpr quintptr SPECIAL = quintptr(1) << (sizeof(quintptr) * 8 - 1);
    static constexpr quintptr NOT_TAGGED_OBJECTS = quintptr(1) << (sizeof(quintptr) * 8 - 2);
    static constexpr quintptr ARTIFACT_OBJECTS = quintptr(1) << (sizeof(quintptr) * 8 - 3);
    static constexpr quintptr ARTIFACTS_ROW = SPECIAL | 1;
    static constexpr quintptr NOT_TAGGED_ROW = SPECIAL | 2;

    /// The characters of a description of a row
    static constexpr int MAXIMUM_DESCRIPTION_LENGTH = 256;

    /// The objects of an element tried for its description (the first one with a text)
    static constexpr size_t MAXIMUM_DESCRIPTION_OBJECTS = 8;

    /// The parents of a widget walked to its tab (the depth of the widgets of a window)
    static constexpr int MAXIMUM_WIDGET_DEPTH = 64;

    static quintptr getObjectId(bool isArtifact, int row) { return SPECIAL | (isArtifact ? ARTIFACT_OBJECTS : NOT_TAGGED_OBJECTS) | quintptr(row); }
    static bool isObjectId(quintptr id) { return (id & SPECIAL) && (id & (ARTIFACT_OBJECTS | NOT_TAGGED_OBJECTS)); }
    static bool isArtifactObjectId(quintptr id) { return (id & ARTIFACT_OBJECTS) != 0; }
    static int getObjectRow(quintptr id) { return int(id & ~(SPECIAL | ARTIFACT_OBJECTS | NOT_TAGGED_OBJECTS)); }

    /// A text of a row: one line, at most MAXIMUM_DESCRIPTION_LENGTH characters, without the quotes of the tab Objects
    static QString getRowText(const QString& text)
    {
        QString result = text.simplified();
        if (result.size() >= 2 && result.front() == QChar(0x201C) && result.back() == QChar(0x201D))
        {
            result = result.mid(1, result.size() - 2);
        }
        if (result.size() > MAXIMUM_DESCRIPTION_LENGTH)
        {
            result = result.left(MAXIMUM_DESCRIPTION_LENGTH) + QChar(0x2026);
        }
        return result;
    }

    /// The type of an element as the tree shows it ("P", "Heading1 (H1)")
    static QString getTypeText(const PDFContentStructureElement& element)
    {
        return PDFContentStructureTypes::getElementText(element.type, element.standardType);
    }

    /// The target of a move in the status text (frame -structure-move: "before the figure"): the description of the
    /// standard type ("paragraph"), a standard type, which is a word, in lower case ("figure"), else the type itself
    static QString getTargetText(const PDFContentStructureElement& element)
    {
        const QString description = PDFContentStructureTypes::getDescription(element.standardType);
        if (!description.isEmpty())
        {
            return description;
        }
        return PDFContentStructureTypes::findType(element.type) ? QString::fromLatin1(element.type).toLower() : getTypeText(element);
    }

    /// Adds the element and its ancestors to \p shown: a climb by the parents, bounded by the depth; an element in
    /// \p shown already ends it (so one set shared by more climbs is their one visited set)
    static void addWithAncestors(const PDFContentStructureModel& model, PDFContentStructureElementId current, std::set<PDFContentStructureElementId>* shown)
    {
        for (int depth = 0; current > 0 && depth <= PDFContentStructureModel::MAXIMUM_DEPTH; ++depth)
        {
            const PDFContentStructureElement* element = model.getElement(current);
            if (!element || element->isRemoved || !shown->insert(current).second)
            {
                break;
            }
            current = element->parent;
        }
    }

    /// The element has a content item of the page \p page among its children (Table 357: an integer child of an
    /// element with /Pg of the page, a marked-content reference or an object reference with /Pg of the page); false for
    /// a page, which is not valid (the shown container is no page)
    static bool hasContentOfPage(const PDFContentStructureElement& element, PDFObjectReference page)
    {
        if (!page.isValid())
        {
            return false;
        }

        for (const PDFContentStructureChild& child : element.children)
        {
            switch (child.kind)
            {
                case PDFContentStructureChild::Kind::MarkedContent:
                    if (element.page == page)
                    {
                        return true;
                    }
                    break;

                case PDFContentStructureChild::Kind::MarkedContentReference:
                case PDFContentStructureChild::Kind::ObjectReference:
                    if ((child.page.isValid() ? child.page : element.page) == page)
                    {
                        return true;
                    }
                    break;

                case PDFContentStructureChild::Kind::Element:
                    break;
            }
        }
        return false;
    }

    /// The part of a row, over which a drop goes before / after it (the rule of QAbstractItemView: a margin of
    /// a fifth of the row, 2 ... 12 pixels); 0 = onto the row
    static int getDropEdge(const QRect& rect, const QPoint& position)
    {
        const int margin = qBound(2, qRound(qreal(rect.height()) / 5.5), 12);
        if (position.y() - rect.top() < margin)
        {
            return -1;
        }
        if (rect.bottom() - position.y() < margin)
        {
            return 1;
        }
        return 0;
    }
};

// ---------------------------------------------------------------------------------------------------------------------
//  The rows of the tree
// ---------------------------------------------------------------------------------------------------------------------

/// The rows of the tree Structure (frame -structure: rows 28 px with a gap of 2, radius 6; the type icon 14 px, the type
/// Medium 12 text/primary, the description Regular 11 text/tertiary elided; the selected row and the row of the tag
/// of the selected object bg/accent-subtle; Not tagged with icon/alert-triangle; a drop of objects fills the row as the
/// drop target of the tab Layers). The chevrons and the indentation of 14 px per level are of the view.
class PDFAppEditContentStructureDelegate : public PDFRowDelegate
{
private:
    using BaseClass = PDFRowDelegate;

public:
    using Model = PDFAppEditContentStructureItemModel;

    static constexpr int ROW_HEIGHT = 30;
    static constexpr int ROW_GAP = 2;
    static constexpr int ROW_RADIUS = 6;
    static constexpr int PADDING = 4;
    static constexpr int ICON = 14;
    static constexpr int GAP = 6;

    using BaseClass::BaseClass;

protected:
    virtual QSize getItemSize(const QStyleOptionViewItem& option, const QModelIndex& index, int width) const override
    {
        Q_UNUSED(option);
        Q_UNUSED(index);
        return QSize(width > 0 ? width : 240, ROW_HEIGHT);
    }

    virtual void paintItem(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index, const PDFComponentPainter::State& state) const override
    {
        using Color = PDFThemeColors::Color;

        const QRectF rect = QRectF(option.rect).adjusted(0.0, ROW_GAP / 2.0, 0.0, -ROW_GAP / 2.0);
        const int kind = index.data(Model::KindRole).toInt();
        const bool isEnabled = state.isEnabled();
        const bool isSelected = state.isSelected();
        const bool isMarked = index.data(Model::IsMarkedRole).toBool();
        const bool isDropTarget = index.data(Model::IsDropTargetRole).toBool();
        const bool isSecondary = kind == Model::ObjectKind || kind == Model::MoreKind;
        {
            PDFPainterStateGuard guard(painter);
            painter->setRenderHint(QPainter::Antialiasing, true);
            std::optional<Color> fill;
            if (isSelected || isMarked || isDropTarget)
            {
                fill = state.isPressed() ? Color::BgAccentSubtlePressed : (state.isHovered() ? Color::BgAccentSubtleHover : Color::BgAccentSubtle);
            }
            else if (state.isPressed())
            {
                fill = Color::BgPressed;
            }
            else if (state.isHovered())
            {
                fill = Color::BgHover;
            }
            if (fill)
            {
                QPainterPath shape;
                shape.addRoundedRect(rect, ROW_RADIUS, ROW_RADIUS);
                painter->fillPath(shape, PDFStylePainter::color(*fill));
            }
            if (isDropTarget)
            {
                // The drop target of the frame -layers-assign: 1.5 px border/focus inside of the row
                QPainterPath frame;
                frame.addRoundedRect(rect.adjusted(0.75, 0.75, -0.75, -0.75), ROW_RADIUS, ROW_RADIUS);
                painter->strokePath(frame, QPen(PDFStylePainter::color(Color::BorderFocus), 1.5));
            }
        }

        // The icon of the row (the selected and the marked rows in accent; Not tagged in amber)
        qreal left = rect.left() + PADDING;
        const QString iconName = index.data(Model::IconNameRole).toString();
        if (!iconName.isEmpty())
        {
            Color iconColor = isSelected || isMarked ? Color::IconAccent : Color::IconDefault;
            if (kind == Model::NotTaggedKind && !isSelected && !isMarked)
            {
                iconColor = Color::AccentAmberIcon;
            }
            if (!isEnabled)
            {
                iconColor = Color::IconDisabled;
            }
            const QRectF iconRect(left, rect.top() + (rect.height() - ICON) / 2.0, ICON, ICON);
            PDFThemeIcons::paint(painter, state.visualRect(rect, iconRect), iconName, PDFStylePainter::color(iconColor));
            left = iconRect.right() + GAP;
        }

        // The type (the name of an object row), then the description
        const qreal right = rect.right() - PADDING;
        const QString text = index.data(Qt::DisplayRole).toString();
        const QString description = index.data(Model::DescriptionRole).toString();
        const QFont textFont = PDFThemeFonts::getFont(QFont::Medium, 12);
        const QFont descriptionFont = PDFThemeFonts::getFont(QFont::Normal, 11);
        Color textColor = isSecondary ? Color::TextSecondary : (isSelected ? Color::TextAccent : Color::TextPrimary);
        if (kind == Model::MoreKind)
        {
            textColor = Color::TextTertiary;
        }
        if (!isEnabled)
        {
            textColor = Color::TextDisabled;
        }
        const qreal textWidth = qMin(qMax(right - left, 0.0), QFontMetricsF(textFont).horizontalAdvance(text) + 1.0);
        const QRectF textRect(left, rect.top(), textWidth, rect.height());
        PDFComponentPainter::drawElidedText(painter, state, state.visualRect(rect, textRect), text, textFont, textColor, PDFComponentPainter::TextKind::Data);
        const qreal descriptionLeft = textRect.right() + GAP;
        if (!description.isEmpty() && right - descriptionLeft > 12.0)
        {
            const QRectF descriptionRect(descriptionLeft, rect.top(), right - descriptionLeft, rect.height());
            PDFComponentPainter::drawElidedText(painter, state, state.visualRect(rect, descriptionRect), description, descriptionFont,
                                                isEnabled ? Color::TextTertiary : Color::TextDisabled, PDFComponentPainter::TextKind::Data);
        }

        if (state.hasFocusRing())
        {
            PDFComponentPainter::paintFocusRingInside(painter, rect, PDFStylePainter::Radii(ROW_RADIUS));
        }
    }
};

// ---------------------------------------------------------------------------------------------------------------------
//  The service
// ---------------------------------------------------------------------------------------------------------------------

PDFAppEditContentStructureTabService::PDFAppEditContentStructureTabService(PDFAppEditContentContext* context, QObject* parent) :
    BaseClass(parent),
    PDFRetirable(this),
    m_context(context)
{
    setObjectName(QStringLiteral("editContentStructureService"));
    if (!context)
    {
        return;
    }

    PDFDeferredDeletion::connect(context, &PDFAppEditContentContext::sessionReplaced, this, &PDFAppEditContentStructureTabService::onSessionReplaced);
    PDFDeferredDeletion::connect(context, &PDFAppEditContentContext::pageChanged, this, &PDFAppEditContentStructureTabService::onPageChanged);
    PDFDeferredDeletion::connect(context, &PDFAppEditContentContext::containerChanged, this, &PDFAppEditContentStructureTabService::onPageChanged);
    PDFDeferredDeletion::connect(context, &PDFAppEditContentContext::structureSelectionChanged, this, &PDFAppEditContentStructureTabService::onStructureSelectionChanged);
    PDFDeferredDeletion::connect(context, &PDFAppEditContentContext::previewActiveChanged, this, &PDFAppEditContentStructureTabService::onPreviewChanged);
    if (PDFAppEditContentOptions* options = context->getOptions())
    {
        PDFDeferredDeletion::connect(options, &PDFAppEditContentOptions::changed, this, &PDFAppEditContentStructureTabService::onOptionsChanged);
    }
    connectSession();

    // The state of the tab was created before the services: it gets the service now
    if (PDFAppEditContentStructureTabState* state = PDFAppEditContentStructureTabState::find(context))
    {
        state->attachService(this);
    }

    // The reading order of a stored option asks for the model at once
    if (context->getOptions() && context->getOptions()->getBool(QString::fromLatin1(PDFAppEditContentOptions::SHOW_READING_ORDER)))
    {
        ensureModel();
    }
}

PDFAppEditContentStructureTabService::~PDFAppEditContentStructureTabService()
{
    // The job ends alone: it holds its inputs and the control by shared pointers
    if (m_job && m_job->control)
    {
        m_job->control->cancel();
    }
}

PDFAppEditContentStructureTabService* PDFAppEditContentStructureTabService::find(const PDFAppEditContentContext* context)
{
    return context ? qobject_cast<PDFAppEditContentStructureTabService*>(context->getService(QLatin1String(PDFAppEditContentServiceIds::STRUCTURE))) : nullptr;
}

void PDFAppEditContentStructureTabService::connectSession()
{
    if (m_session)
    {
        m_session->disconnect(this);
    }
    m_session = m_context ? m_context->getSession() : nullptr;
    if (m_session)
    {
        PDFDeferredDeletion::connect(m_session.data(), &PDFContentEditSession::structureLoaded, this, &PDFAppEditContentStructureTabService::onStructureLoaded);
        PDFDeferredDeletion::connect(m_session.data(), &PDFContentEditSession::modelChanged, this, &PDFAppEditContentStructureTabService::onModelChanged);
    }
}

void PDFAppEditContentStructureTabService::ensureModel()
{
    const bool wasWanted = m_isModelWanted;
    m_isModelWanted = true;
    if (!m_session || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    if (m_session->getStructure())
    {
        // The model is there: the content of the page is classified from now on
        if (!wasWanted)
        {
            queueUpdate();
        }
        return;
    }

    // The one request of the GUI; structureLoaded answers from the event loop
    if (!m_isModelRequested)
    {
        m_isModelRequested = true;
        ++m_modelRequestCount;
        m_session->requestStructure();
    }
}

PDFContentStructureModelPointer PDFAppEditContentStructureTabService::getModel() const
{
    return m_session ? m_session->getStructure() : nullptr;
}

PDFContentContainerPointer PDFAppEditContentStructureTabService::getShownContainer() const
{
    return (m_context && m_session) ? m_session->getContainer(m_context->getContainerKey()) : nullptr;
}

bool PDFAppEditContentStructureTabService::isPageContentCurrent() const
{
    if (!m_pageContent)
    {
        return false;
    }

    const PDFContentContainerPointer container = getShownContainer();
    const PDFContentStructureModelPointer model = getModel();
    return container && m_pageContainer.lock() == container && m_pageContent->containerVersion == container->getVersion() &&
           m_pageContent->structureVersion == (model ? model->getVersion() : quint64(0));
}

PDFContentTaggedPagePointer PDFAppEditContentStructureTabService::getPageContent() const
{
    return isPageContentCurrent() ? m_pageContent : nullptr;
}

void PDFAppEditContentStructureTabService::setDirectNodesBound(size_t bound)
{
    m_directNodesBound = bound;
    m_pageContent.reset();
    queueUpdate();
}

void PDFAppEditContentStructureTabService::onSessionReplaced()
{
    // The model, the content and the job of the old session are gone; the model is asked for again, when it was
    cancelJob();
    m_pageContent.reset();
    m_pageContainer.reset();
    m_isModelRequested = false;
    connectSession();
    if (m_isModelWanted)
    {
        m_isModelWanted = false;
        ensureModel();
    }
    queueUpdate();
}

void PDFAppEditContentStructureTabService::onStructureLoaded()
{
    m_isModelRequested = false;
    queueUpdate();
}

void PDFAppEditContentStructureTabService::onModelChanged(const PDFContentChange& change)
{
    // A command changes the content of the page or the model: the content is classified again from the event loop
    Q_UNUSED(change);
    queueUpdate();
}

void PDFAppEditContentStructureTabService::onPageChanged()
{
    queueUpdate();
}

void PDFAppEditContentStructureTabService::onOptionsChanged(const QString& name)
{
    // The reading order switched on: its numbers need the model (one state with View > Reading Order)
    if (name == QLatin1String(PDFAppEditContentOptions::SHOW_READING_ORDER) && m_context && m_context->getOptions()->getBool(name))
    {
        ensureModel();
    }
}

void PDFAppEditContentStructureTabService::onStructureSelectionChanged()
{
    updateStatusText();
}

void PDFAppEditContentStructureTabService::onPreviewChanged()
{
    // Preview outlines nothing: the status text of a selected tag says so
    updateStatusText();
}

void PDFAppEditContentStructureTabService::queueUpdate()
{
    if (!m_isUpdateQueued && !PDFDeferredDeletion::isRetired(this))
    {
        m_isUpdateQueued = true;
        QMetaObject::invokeMethod(this, &PDFAppEditContentStructureTabService::onQueuedUpdate, Qt::QueuedConnection);
    }
}

void PDFAppEditContentStructureTabService::onQueuedUpdate()
{
    m_isUpdateQueued = false;
    if (!m_context || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    const PDFContentStructureModelPointer model = getModel();
    const PDFContentTaggedPagePointer oldContent = getPageContent();
    if (m_isModelWanted && !isPageContentCurrent())
    {
        const PDFContentContainerPointer container = getShownContainer();
        m_pageContent.reset();
        m_pageContainer.reset();
        if (!container)
        {
            cancelJob();
        }
        else if (m_job && m_job->container == container && m_job->model == model)
        {
            // The job of this container and this model runs: its result is taken
        }
        else if (container->getNodeCount() <= m_directNodesBound)
        {
            // A small container in the GUI thread (PDFContentTagging::classifyLoaded does the same under its bound)
            cancelJob();
            m_pageContent = PDFContentTagging::classify(container, model, nullptr);
            m_pageContainer = container;
        }
        else
        {
            startJob(container, model);
        }
    }

    const bool isAvailabilityChanged = (model != nullptr) != m_hadModel;
    const PDFContentTaggedPagePointer newContent = getPageContent();
    const bool isContentChanged = newContent != oldContent;
    const quint64 modelVersion = model ? model->getVersion() : 0;
    const bool isModelChanged = modelVersion != m_lastModelVersion;
    m_hadModel = model != nullptr;
    m_lastModelVersion = modelVersion;

    // The status text, then the signals - each emission may close the tool
    const QPointer<PDFAppEditContentStructureTabService> guard(this);
    updateStatusText();
    if (isAvailabilityChanged && guard && !PDFDeferredDeletion::isRetired(this))
    {
        Q_EMIT modelAvailableChanged();
    }
    if (isContentChanged && guard && !PDFDeferredDeletion::isRetired(this))
    {
        Q_EMIT pageContentChanged();
    }
    if ((isAvailabilityChanged || isContentChanged || isModelChanged) && guard && !PDFDeferredDeletion::isRetired(this))
    {
        Q_EMIT structureChanged();
    }
}

void PDFAppEditContentStructureTabService::runJob(PDFAppEditContentStructureJobPointer job)
{
    // The inputs were made by the GUI thread before the task (the hand-off of the pool, which the detectors do not see)
    PDFThreadAnnotations::happensAfter(job.get());
    job->result = PDFContentTagging::classify(job->container, job->model, job->control.get());
    PDFThreadAnnotations::happensBefore(job.get());
}

void PDFAppEditContentStructureTabService::startJob(const PDFContentContainerPointer& container, const PDFContentStructureModelPointer& model)
{
    cancelJob();

    // ONE job (CLAUDE.md): it reads the immutable container and model only, never the session or a widget
    PDFAppEditContentStructureJobPointer job = std::make_shared<PDFAppEditContentStructureJob>();
    job->container = container;
    job->model = model;
    job->control = std::make_shared<PDFAppEditContentStructureJobControl>();
    m_job = job;
    ++m_jobCount;

    m_watcher = new QFutureWatcher<void>(this);
    connect(m_watcher, &QFutureWatcherBase::finished, this, &PDFAppEditContentStructureTabService::onJobFinished);
    PDFThreadAnnotations::happensBefore(job.get());
    m_watcher->setFuture(QtConcurrent::run(&PDFAppEditContentStructureTabService::runJob, std::move(job)));
}

void PDFAppEditContentStructureTabService::cancelJob()
{
    // Canceled, never waited for: a job, which ends later, is dropped with its watcher
    if (m_job && m_job->control)
    {
        m_job->control->cancel();
    }
    m_job.reset();
    if (m_watcher)
    {
        m_watcher->disconnect(this);
        m_watcher->deleteLater();
        m_watcher = nullptr;
    }
}

void PDFAppEditContentStructureTabService::onJobFinished()
{
    QFutureWatcher<void>* watcher = m_watcher;
    m_watcher = nullptr;
    const PDFAppEditContentStructureJobPointer job = std::move(m_job);
    m_job.reset();
    if (!watcher)
    {
        return;
    }
    watcher->deleteLater();
    if (!job)
    {
        return;
    }

    PDFThreadAnnotations::happensAfter(job.get());
    PDFThreadAnnotations::forget(job.get());
    if (PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    // Taken only while the container object and the model are those of now; otherwise the update starts again
    const PDFContentContainerPointer container = getShownContainer();
    const PDFContentStructureModelPointer model = getModel();
    if (job->result && !job->control->isOperationCanceled() && container == job->container && model == job->model)
    {
        m_pageContent = job->result;
        m_pageContainer = container;
        const QPointer<PDFAppEditContentStructureTabService> guard(this);
        updateStatusText();
        if (guard && !PDFDeferredDeletion::isRetired(this))
        {
            Q_EMIT pageContentChanged();
        }
        if (guard && !PDFDeferredDeletion::isRetired(this))
        {
            Q_EMIT structureChanged();
        }
        return;
    }
    queueUpdate();
}

void PDFAppEditContentStructureTabService::addTag(const QByteArray& type)
{
    PDFAppEditContentContext* context = m_context.data();
    if (!context || PDFDeferredDeletion::isRetired(this) || !context->isEditingAllowed() || type.isEmpty())
    {
        return;
    }

    // Under the current element of the selection of the tab, else under the root (an empty model gets its root)
    const PDFContentStructureModelPointer model = getModel();
    const PDFContentStructureElementId current = context->getStructureSelection().getCurrentElement();
    const PDFContentStructureElementId parent = (model && current > 0 && model->getElement(current)) ? current : PDFContentStructureElementId(0);
    const PDFContentCommandPointer command = PDFContentStructureCommands::createAddTag(parent, -1, type);
    if (!command)
    {
        return;
    }

    const QPointer<PDFAppEditContentStructureTabService> guard(this);
    if (!context->execute(command) || !guard || PDFDeferredDeletion::isRetired(this) || !m_context)
    {
        return;
    }

    // The new element selected, its parent expanded (the rows follow from the event loop) - the last call
    const PDFContentStructureElementId added = PDFContentStructureCommands::getAddedTag(command);
    if (PDFAppEditContentStructureTabState* state = PDFAppEditContentStructureTabState::find(m_context.data()); state && parent > 0)
    {
        state->setElementExpanded(parent, true);
    }
    if (added > 0)
    {
        m_context->setStructureSelection(PDFAppEditContentStructureSelection::createElements({ added }));
    }
}

void PDFAppEditContentStructureTabService::showMoreTypesMenu(const QPoint& globalPosition)
{
    if (!m_context || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    // One menu at a time: the shown one is closed and retired (its slot may be on the stack)
    if (m_moreTypesMenu)
    {
        QMenu* old = m_moreTypesMenu.data();
        m_moreTypesMenu = nullptr;
        old->close();
        PDFDeferredDeletion::retire(old);
    }

    // No frame (zadani.md 2.9): built as the menu Tag as - every offered type, the categories separated
    QWidget* dialogParent = m_context->getDialogParent();
    QMenu* menu = new QMenu(dialogParent ? dialogParent->window() : nullptr);
    menu->setObjectName(QStringLiteral("editContentStructureMoreTypes"));
    PDFDeferredDeletion::setOwner(menu, this);
    bool isFirst = true;
    PDFContentStructureTypeInfo::Category category = PDFContentStructureTypeInfo::Category::Document;
    for (const PDFContentStructureTypeInfo& info : PDFContentStructureTypes::getOfferedTypes())
    {
        if (!isFirst && info.category != category)
        {
            menu->addSeparator();
        }
        isFirst = false;
        category = info.category;
        QAction* action = menu->addAction(PDFThemeIcons::getIcon(QStringLiteral("structure-tag")), PDFContentStructureTypes::getMenuText(info.name));
        action->setObjectName(QStringLiteral("editContentStructureType-") + QString::fromLatin1(info.name));
        action->setData(info.name);
    }

    // Qt reads the menu after triggered: the choice runs from the event loop
    connect(menu, &QMenu::triggered, this, &PDFAppEditContentStructureTabService::onMoreTypesTriggered);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    m_moreTypesMenu = menu;
    menu->popup(globalPosition);
}

void PDFAppEditContentStructureTabService::onMoreTypesTriggered(QAction* action)
{
    if (action)
    {
        m_chosenType = action->data().toByteArray();
        QMetaObject::invokeMethod(this, &PDFAppEditContentStructureTabService::onMoreTypeChosen, Qt::QueuedConnection);
    }
}

void PDFAppEditContentStructureTabService::onMoreTypeChosen()
{
    const QByteArray type = std::exchange(m_chosenType, QByteArray());
    if (!type.isEmpty() && m_context && !PDFDeferredDeletion::isRetired(this))
    {
        m_context->triggerAction(QLatin1String(PDFAppEditContentActionIds::TAG_NEW), QLatin1String(PDFAppEditContentTagCards::CHOICE_TYPE_PREFIX) + QString::fromLatin1(type));
    }
}

void PDFAppEditContentStructureTabService::updateStatusText()
{
    if (!m_context || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    // Frames -structure (a selected tag) and -structure-artifact (the row Artifacts)
    const PDFAppEditContentStructureSelection& selection = m_context->getStructureSelection();
    const PDFContentStructureModelPointer model = getModel();
    QString text;
    if (selection.isArtifacts())
    {
        text = tr("Artifacts are outside the structure tree · a screen reader skips them");
    }
    else if (selection.isElements() && model)
    {
        // R27-5: the frame text only while the canvas outlines something (the outline of the tag cards: their objects,
        // which may be changed, on the shown page; not in Preview, not in a level of a form); that the page has none of
        // their content, when that is known; else no word about the outline
        const std::optional<bool> hasContent = m_context->isPreviewActive() ? std::nullopt : PDFAppEditContentTagCards::isElementContentOnPage(m_context.data());
        const bool isOutlined = hasContent.value_or(false) && !PDFAppEditContentTagCards::getElementNodes(m_context.data(), 1).empty();
        const bool isWithoutContent = hasContent.has_value() && !*hasContent;
        const PDFContentStructureElement* element = model->getElement(selection.getCurrentElement());
        if (selection.elements.size() == 1 && element)
        {
            const QString type = PDFAppEditContentStructureHelper::getTypeText(*element);
            text = isOutlined ? tr("Tag “%1” · its content on the page is outlined · the order of the tree is the reading order").arg(type)
                              : (isWithoutContent ? tr("Tag “%1” · it has no content on this page · the order of the tree is the reading order").arg(type)
                                                  : tr("Tag “%1” · the order of the tree is the reading order").arg(type));
        }
        else if (selection.elements.size() > 1)
        {
            const int count = int(selection.elements.size());
            text = isOutlined ? tr("%Ln tags · their content on the page is outlined · the order of the tree is the reading order", nullptr, count)
                              : (isWithoutContent ? tr("%Ln tags · they have no content on this page · the order of the tree is the reading order", nullptr, count)
                                                  : tr("%Ln tags · the order of the tree is the reading order", nullptr, count));
        }
    }

    // The last call (the status bar is foreign code)
    m_context->setPartStatusText(QLatin1String(STATUS_PART), text, false);
}

void PDFAppEditContentStructureTabService::retire()
{
    cancelJob();
    m_chosenType.clear();
    if (m_context)
    {
        m_context->setPartStatusText(QLatin1String(STATUS_PART), QString(), false);
    }
}

// ---------------------------------------------------------------------------------------------------------------------
//  The item model
// ---------------------------------------------------------------------------------------------------------------------

PDFAppEditContentStructureItemModel::PDFAppEditContentStructureItemModel(PDFAppEditContentContext* context, QObject* parent) :
    BaseClass(parent),
    m_context(context)
{

}

PDFAppEditContentStructureItemModel::~PDFAppEditContentStructureItemModel() = default;

void PDFAppEditContentStructureItemModel::setSnapshot(Snapshot snapshot)
{
    beginResetModel();
    m_snapshot = std::move(snapshot);
    m_children.clear();
    m_rows.clear();
    m_descriptions.clear();
    m_fetched.clear();
    m_shown.clear();
    m_contentShown.clear();
    m_dropTarget = 0;
    m_artifactObjects = m_snapshot.page ? m_snapshot.page->getArtifactObjects() : std::vector<PDFContentNodeId>();

    const PDFContentStructureModel* model = m_snapshot.model.get();
    if (model && m_snapshot.isPageScope)
    {
        // This page: the elements with content on the page and all their ancestors - a climb per item, bounded by the
        // depth, with ONE visited set for the whole filter (an ancestor shown already ends the climb); then the pinned
        // elements (a new tag, the selected tags) with their ancestors in the same way
        if (m_snapshot.page)
        {
            for (const PDFContentTaggedItem& item : m_snapshot.page->items)
            {
                PDFAppEditContentStructureHelper::addWithAncestors(*model, item.element, &m_contentShown);
            }
        }
        m_shown = m_contentShown;
        for (const PDFContentStructureElementId element : m_snapshot.pinned)
        {
            PDFAppEditContentStructureHelper::addWithAncestors(*model, element, &m_shown);
        }
    }

    // Level by level: only the scope Whole document of a large tree (the scope This page shows the items of a page)
    m_isLevelByLevel = model && !m_snapshot.isPageScope && model->getElements().size() > m_levelByLevelBound;
    if (m_isLevelByLevel)
    {
        m_fetched[0] = int(std::min(getChildElements(0).size(), size_t(FETCH_BLOCK)));
    }
    endResetModel();
}

const std::vector<PDFContentStructureElementId>& PDFAppEditContentStructureItemModel::getChildElements(PDFContentStructureElementId parent) const
{
    auto it = m_children.find(parent);
    if (it != m_children.end())
    {
        return it->second;
    }

    // The child elements of /K, which name this element as their parent (an element shared by two parents in a hostile
    // file is a child of the one the model keeps), each once; This page keeps the shown ones
    std::vector<PDFContentStructureElementId> result;
    const PDFContentStructureModel* model = m_snapshot.model.get();
    const PDFContentStructureElement* element = model ? model->getElement(parent) : nullptr;
    if (element && !element->isRemoved)
    {
        std::set<PDFContentStructureElementId> seen;
        for (const PDFContentStructureChild& child : element->children)
        {
            if (child.kind != PDFContentStructureChild::Kind::Element || child.element <= 0)
            {
                continue;
            }
            const PDFContentStructureElement* childElement = model->getElement(child.element);
            if (!childElement || childElement->isRemoved || childElement->parent != parent || (m_snapshot.isPageScope && !m_shown.count(child.element)) ||
                !seen.insert(child.element).second)
            {
                continue;
            }
            m_rows[child.element] = int(result.size());
            result.push_back(child.element);
        }
    }
    return m_children.emplace(parent, std::move(result)).first->second;
}

int PDFAppEditContentStructureItemModel::getElementRowCount(PDFContentStructureElementId parent) const
{
    const int count = int(getChildElements(parent).size());
    if (!m_isLevelByLevel)
    {
        return count;
    }

    auto it = m_fetched.find(parent);
    return it != m_fetched.cend() ? std::min(count, it->second) : 0;
}

int PDFAppEditContentStructureItemModel::getElementRow(PDFContentStructureElementId element) const
{
    const PDFContentStructureElement* data = m_snapshot.model ? m_snapshot.model->getElement(element) : nullptr;
    if (!data || element <= 0)
    {
        return -1;
    }

    const PDFContentStructureElementId parent = data->parent > 0 ? data->parent : PDFContentStructureElementId(0);
    getChildElements(parent);
    auto it = m_rows.find(element);
    if (it == m_rows.cend() || it->second >= getElementRowCount(parent))
    {
        return -1;
    }
    return getChildElements(parent)[size_t(it->second)] == element ? it->second : -1;
}

PDFContentStructureElementId PDFAppEditContentStructureItemModel::getParentElementOf(const QModelIndex& parent) const
{
    if (!parent.isValid())
    {
        return 0;
    }
    return getElement(parent);
}

QModelIndex PDFAppEditContentStructureItemModel::index(int row, int column, const QModelIndex& parent) const
{
    using H = PDFAppEditContentStructureHelper;

    if (column != 0 || row < 0 || !m_snapshot.model)
    {
        return QModelIndex();
    }

    if (!parent.isValid())
    {
        const int elementRows = getElementRowCount(0);
        if (row < elementRows)
        {
            return createIndex(row, 0, quintptr(getChildElements(0)[size_t(row)] + 1));
        }
        if (row == elementRows)
        {
            return createIndex(row, 0, H::ARTIFACTS_ROW);
        }
        if (row == elementRows + 1 && isNotTaggedShown())
        {
            return createIndex(row, 0, H::NOT_TAGGED_ROW);
        }
        return QModelIndex();
    }

    const quintptr parentId = parent.internalId();
    if (!(parentId & H::SPECIAL))
    {
        const PDFContentStructureElementId element = PDFContentStructureElementId(parentId - 1);
        if (row < getElementRowCount(element))
        {
            return createIndex(row, 0, quintptr(getChildElements(element)[size_t(row)] + 1));
        }
        return QModelIndex();
    }

    if (parentId == H::ARTIFACTS_ROW || parentId == H::NOT_TAGGED_ROW)
    {
        const bool isArtifact = parentId == H::ARTIFACTS_ROW;
        const size_t count = isArtifact ? m_artifactObjects.size() : (m_snapshot.page ? m_snapshot.page->notTagged.size() : 0);
        const size_t shown = std::min(count, size_t(MAXIMUM_OBJECT_ROWS));
        if (size_t(row) < shown || (size_t(row) == shown && count > shown))
        {
            return createIndex(row, 0, H::getObjectId(isArtifact, row));
        }
    }
    return QModelIndex();
}

QModelIndex PDFAppEditContentStructureItemModel::parent(const QModelIndex& child) const
{
    using H = PDFAppEditContentStructureHelper;

    if (!child.isValid() || !m_snapshot.model)
    {
        return QModelIndex();
    }

    const quintptr id = child.internalId();
    if (id & H::SPECIAL)
    {
        if (H::isObjectId(id))
        {
            return H::isArtifactObjectId(id) ? getArtifactsIndex() : getNotTaggedIndex();
        }
        return QModelIndex();
    }

    const PDFContentStructureElement* element = m_snapshot.model->getElement(PDFContentStructureElementId(id - 1));
    if (!element || element->parent <= 0)
    {
        return QModelIndex();
    }
    const int row = getElementRow(element->parent);
    return row >= 0 ? createIndex(row, 0, quintptr(element->parent + 1)) : QModelIndex();
}

int PDFAppEditContentStructureItemModel::rowCount(const QModelIndex& parent) const
{
    using H = PDFAppEditContentStructureHelper;

    if (!m_snapshot.model)
    {
        return 0;
    }
    if (!parent.isValid())
    {
        return getElementRowCount(0) + (isNotTaggedShown() ? 2 : 1);
    }

    const quintptr id = parent.internalId();
    if (!(id & H::SPECIAL))
    {
        return getElementRowCount(PDFContentStructureElementId(id - 1));
    }
    if (id == H::ARTIFACTS_ROW || id == H::NOT_TAGGED_ROW)
    {
        const size_t count = id == H::ARTIFACTS_ROW ? m_artifactObjects.size() : (m_snapshot.page ? m_snapshot.page->notTagged.size() : 0);
        return count > size_t(MAXIMUM_OBJECT_ROWS) ? MAXIMUM_OBJECT_ROWS + 1 : int(count);
    }
    return 0;
}

bool PDFAppEditContentStructureItemModel::hasChildren(const QModelIndex& parent) const
{
    using H = PDFAppEditContentStructureHelper;

    if (!parent.isValid())
    {
        return m_snapshot.model != nullptr;
    }

    // An element of a tree loaded level by level has its chevron before its rows are fetched
    const quintptr id = parent.internalId();
    if (!(id & H::SPECIAL))
    {
        return !getChildElements(PDFContentStructureElementId(id - 1)).empty();
    }
    return rowCount(parent) > 0;
}

int PDFAppEditContentStructureItemModel::columnCount(const QModelIndex& parent) const
{
    Q_UNUSED(parent);
    return 1;
}

PDFContentStructureElementId PDFAppEditContentStructureItemModel::getElement(const QModelIndex& index) const
{
    if (!index.isValid() || (index.internalId() & PDFAppEditContentStructureHelper::SPECIAL))
    {
        return -1;
    }
    return PDFContentStructureElementId(index.internalId() - 1);
}

int PDFAppEditContentStructureItemModel::getKind(const QModelIndex& index) const
{
    using H = PDFAppEditContentStructureHelper;

    if (!index.isValid())
    {
        return 0;
    }

    const quintptr id = index.internalId();
    if (!(id & H::SPECIAL))
    {
        return ElementKind;
    }
    if (id == H::ARTIFACTS_ROW)
    {
        return ArtifactsKind;
    }
    if (id == H::NOT_TAGGED_ROW)
    {
        return NotTaggedKind;
    }
    return H::getObjectRow(id) >= MAXIMUM_OBJECT_ROWS ? MoreKind : ObjectKind;
}

PDFContentNodeId PDFAppEditContentStructureItemModel::getObjectNode(const QModelIndex& index) const
{
    using H = PDFAppEditContentStructureHelper;

    if (getKind(index) != ObjectKind)
    {
        return PDFContentNodeId();
    }

    const quintptr id = index.internalId();
    const size_t row = size_t(H::getObjectRow(id));
    if (H::isArtifactObjectId(id))
    {
        return row < m_artifactObjects.size() ? m_artifactObjects[row] : PDFContentNodeId();
    }
    return m_snapshot.page && row < m_snapshot.page->notTagged.size() ? m_snapshot.page->notTagged[row] : PDFContentNodeId();
}

std::vector<PDFContentNodeId> PDFAppEditContentStructureItemModel::getArtifactObjects() const
{
    return m_artifactObjects;
}

std::vector<PDFContentNodeId> PDFAppEditContentStructureItemModel::getNotTaggedObjects() const
{
    return m_snapshot.page ? m_snapshot.page->notTagged : std::vector<PDFContentNodeId>();
}

QModelIndex PDFAppEditContentStructureItemModel::findElement(PDFContentStructureElementId element) const
{
    const PDFContentStructureModel* model = m_snapshot.model.get();
    if (!model || element <= 0)
    {
        return QModelIndex();
    }

    // The chain to the top level (bounded by the depth, one visited set), then the rows from the top
    std::vector<PDFContentStructureElementId> chain;
    std::set<PDFContentStructureElementId> visited;
    for (PDFContentStructureElementId current = element; current > 0; )
    {
        const PDFContentStructureElement* data = model->getElement(current);
        if (!data || data->isRemoved || !visited.insert(current).second || chain.size() > size_t(PDFContentStructureModel::MAXIMUM_DEPTH))
        {
            return QModelIndex();
        }
        chain.push_back(current);
        current = data->parent;
    }

    QModelIndex result;
    for (auto it = chain.crbegin(); it != chain.crend(); ++it)
    {
        const int row = getElementRow(*it);
        if (row < 0)
        {
            return QModelIndex();
        }
        result = index(row, 0, result);
    }
    return result;
}

QModelIndex PDFAppEditContentStructureItemModel::getArtifactsIndex() const
{
    return m_snapshot.model ? createIndex(getElementRowCount(0), 0, PDFAppEditContentStructureHelper::ARTIFACTS_ROW) : QModelIndex();
}

QModelIndex PDFAppEditContentStructureItemModel::getNotTaggedIndex() const
{
    return (m_snapshot.model && isNotTaggedShown()) ? createIndex(getElementRowCount(0) + 1, 0, PDFAppEditContentStructureHelper::NOT_TAGGED_ROW) : QModelIndex();
}

bool PDFAppEditContentStructureItemModel::isNotTaggedShown() const
{
    // Hidden at 0, when the page is known (frames -structure-reading-order, -structure-move, -structure-artifact; the
    // decision of the coordinator, R27-7); a document without tags keeps it (its empty state)
    return !m_snapshot.page || !m_snapshot.page->notTagged.empty() || (m_snapshot.model && m_snapshot.model->isEmpty());
}

bool PDFAppEditContentStructureItemModel::isShownByContent(PDFContentStructureElementId element) const
{
    if (!m_snapshot.isPageScope)
    {
        const PDFContentStructureElement* data = m_snapshot.model ? m_snapshot.model->getElement(element) : nullptr;
        return data && !data->isRemoved;
    }
    return m_contentShown.count(element) > 0;
}

const PDFContentNode* PDFAppEditContentStructureItemModel::getSnapshotNode(PDFContentNodeId id) const
{
    const PDFContentContainer* container = m_snapshot.container.get();
    if (!container || !id.isValid())
    {
        return nullptr;
    }
    const PDFContentNodePointer node = container->getNode(id);
    return node.get();
}

QString PDFAppEditContentStructureItemModel::getCountText(size_t count) const
{
    if (!m_snapshot.page)
    {
        return QString();
    }
    const int value = int(std::min(count, size_t(std::numeric_limits<int>::max())));
    if (!m_snapshot.page->isComplete)
    {
        return tr("at least %Ln objects", nullptr, value);
    }
    return value == 1 ? tr("%Ln object", nullptr, value) : tr("%Ln objects", nullptr, value);
}

QString PDFAppEditContentStructureItemModel::getElementDescription(PDFContentStructureElementId element) const
{
    using H = PDFAppEditContentStructureHelper;

    const PDFContentStructureElement* data = m_snapshot.model ? m_snapshot.model->getElement(element) : nullptr;
    if (!data)
    {
        return QString();
    }

    // The title, the alternate text, the actual text of the element (frame -structure: "Chapter 4", "Revenue chart")
    for (const std::optional<QString>* text : { &data->title, &data->alternateText, &data->actualText, &data->expandedText })
    {
        if (*text && !(*text)->trimmed().isEmpty())
        {
            return H::getRowText(**text);
        }
    }

    // A table: its rows and columns (frame -structure: "4 rows · 3 columns")
    if (PDFContentStructureTypes::isTable(data->standardType))
    {
        const QString summary = getTableSummary(*data);
        if (!summary.isEmpty())
        {
            return summary;
        }
    }

    // Else the beginning of its content on the shown page, as the tab Objects describes it (a text, an image)
    const PDFContentTaggedItem* item = m_snapshot.page ? m_snapshot.page->getItem(element) : nullptr;
    if (item)
    {
        for (size_t i = 0; i < item->objects.size() && i < H::MAXIMUM_DESCRIPTION_OBJECTS; ++i)
        {
            if (const PDFContentNode* node = getSnapshotNode(item->objects[i]))
            {
                const QString text = H::getRowText(PDFAppEditContentObjectsModel::getDescription(*node, m_snapshot.document.data()));
                if (!text.isEmpty())
                {
                    return text;
                }
            }
        }
    }
    return QString();
}

QString PDFAppEditContentStructureItemModel::getTableSummary(const PDFContentStructureElement& table) const
{
    // The rows: the TR children of the table and of its row groups THead, TBody, TFoot (ISO 32000-2, 14.8.4.8.3,
    // Table 371); the columns: the most cells (TH, TD) of a row. Two levels of children, at most
    // PDFContentStructureModel::MAXIMUM_TABLE_CELLS children looked at.
    const PDFContentStructureModel* model = m_snapshot.model.get();
    size_t visited = 0;
    int rows = 0;
    int columns = 0;
    std::vector<const PDFContentStructureElement*> rowElements;
    for (const PDFContentStructureChild& child : table.children)
    {
        const PDFContentStructureElement* element = child.kind == PDFContentStructureChild::Kind::Element ? model->getElement(child.element) : nullptr;
        if (!element || element->isRemoved || ++visited > PDFContentStructureModel::MAXIMUM_TABLE_CELLS)
        {
            continue;
        }
        if (element->standardType == "TR")
        {
            rowElements.push_back(element);
        }
        else if (element->standardType == "THead" || element->standardType == "TBody" || element->standardType == "TFoot")
        {
            for (const PDFContentStructureChild& groupChild : element->children)
            {
                const PDFContentStructureElement* row = groupChild.kind == PDFContentStructureChild::Kind::Element ? model->getElement(groupChild.element) : nullptr;
                if (row && !row->isRemoved && row->standardType == "TR" && ++visited <= PDFContentStructureModel::MAXIMUM_TABLE_CELLS)
                {
                    rowElements.push_back(row);
                }
            }
        }
    }
    for (const PDFContentStructureElement* row : rowElements)
    {
        int cells = 0;
        for (const PDFContentStructureChild& rowChild : row->children)
        {
            const PDFContentStructureElement* cell = rowChild.kind == PDFContentStructureChild::Kind::Element ? model->getElement(rowChild.element) : nullptr;
            if (cell && !cell->isRemoved && PDFContentStructureTypes::isTableCell(cell->standardType) && ++visited <= PDFContentStructureModel::MAXIMUM_TABLE_CELLS)
            {
                ++cells;
            }
        }
        ++rows;
        columns = std::max(columns, cells);
    }

    if (rows == 0)
    {
        return QString();
    }
    const QString rowText = rows == 1 ? tr("%Ln row", nullptr, rows) : tr("%Ln rows", nullptr, rows);
    const QString columnText = columns == 1 ? tr("%Ln column", nullptr, columns) : tr("%Ln columns", nullptr, columns);
    return rowText + PDFComponentPainter::getDetailSeparator() + columnText;
}

QVariant PDFAppEditContentStructureItemModel::getElementData(PDFContentStructureElementId element, int role) const
{
    const PDFContentStructureElement* data = m_snapshot.model ? m_snapshot.model->getElement(element) : nullptr;
    if (!data)
    {
        return QVariant();
    }

    switch (role)
    {
        case Qt::DisplayRole:
            return PDFAppEditContentStructureHelper::getTypeText(*data);

        case DescriptionRole:
        case Qt::AccessibleDescriptionRole:
        {
            const quintptr key = quintptr(element + 1);
            auto it = m_descriptions.find(key);
            if (it == m_descriptions.end())
            {
                it = m_descriptions.emplace(key, getElementDescription(element)).first;
            }
            return it->second;
        }

        case Qt::ToolTipRole:
        {
            const QString description = getElementData(element, DescriptionRole).toString();
            const QString type = PDFAppEditContentStructureHelper::getTypeText(*data);
            return description.isEmpty() ? type : type + PDFComponentPainter::getDetailSeparator() + description;
        }

        case KindRole:
            return int(ElementKind);

        case ElementRole:
            return qlonglong(element);

        case IconNameRole:
            return QStringLiteral("structure-tag");

        case IsMarkedRole:
            return m_mark == Mark::Element && m_markedElement == element;

        case IsDropTargetRole:
            return m_dropTarget == quintptr(element + 1);

        default:
            break;
    }
    return QVariant();
}

QVariant PDFAppEditContentStructureItemModel::getSpecialData(quintptr id, int role) const
{
    using H = PDFAppEditContentStructureHelper;

    if (id == H::ARTIFACTS_ROW || id == H::NOT_TAGGED_ROW)
    {
        const bool isArtifacts = id == H::ARTIFACTS_ROW;
        const size_t count = isArtifacts ? m_artifactObjects.size() : (m_snapshot.page ? m_snapshot.page->notTagged.size() : 0);
        switch (role)
        {
            case Qt::DisplayRole:
                return isArtifacts ? tr("Artifacts") : tr("Not tagged");
            case DescriptionRole:
            case Qt::AccessibleDescriptionRole:
                return getCountText(count);
            case Qt::ToolTipRole:
                return isArtifacts ? tr("Content outside the structure tree: page numbers, running headers, decoration")
                                   : tr("Content that is neither tagged nor an artifact: a screen reader skips it");
            case KindRole:
                return int(isArtifacts ? ArtifactsKind : NotTaggedKind);
            case ElementRole:
                return qlonglong(-1);
            case IconNameRole:
                return isArtifacts ? QStringLiteral("artifact") : QStringLiteral("alert-triangle");
            case IsMarkedRole:
                return isArtifacts ? m_mark == Mark::Artifacts : m_mark == Mark::NotTagged;
            case IsDropTargetRole:
                return m_dropTarget == id;
            default:
                break;
        }
        return QVariant();
    }

    // An object row, or "... and N more"
    const bool isArtifact = H::isArtifactObjectId(id);
    const int row = H::getObjectRow(id);
    if (row >= MAXIMUM_OBJECT_ROWS)
    {
        const size_t count = isArtifact ? m_artifactObjects.size() : (m_snapshot.page ? m_snapshot.page->notTagged.size() : 0);
        const int hidden = int(std::min(count - std::min(count, size_t(MAXIMUM_OBJECT_ROWS)), size_t(std::numeric_limits<int>::max())));
        switch (role)
        {
            case Qt::DisplayRole:
                return tr("… and %Ln more", nullptr, hidden);
            case KindRole:
                return int(MoreKind);
            case ElementRole:
                return qlonglong(-1);
            default:
                break;
        }
        return QVariant();
    }

    const std::vector<PDFContentNodeId>& objects = isArtifact ? m_artifactObjects : m_snapshot.page->notTagged;
    const PDFContentNode* node = size_t(row) < objects.size() ? getSnapshotNode(objects[size_t(row)]) : nullptr;
    switch (role)
    {
        case Qt::DisplayRole:
            return node ? PDFAppEditContentObjectsModel::getKindText(*node, m_snapshot.document.data()) : QString();

        case DescriptionRole:
        case Qt::AccessibleDescriptionRole:
        {
            auto it = m_descriptions.find(id);
            if (it == m_descriptions.end())
            {
                it = m_descriptions.emplace(id, node ? H::getRowText(PDFAppEditContentObjectsModel::getDescription(*node, m_snapshot.document.data())) : QString()).first;
            }
            return it->second;
        }

        case KindRole:
            return int(ObjectKind);

        case ElementRole:
            return qlonglong(-1);

        default:
            break;
    }
    return QVariant();
}

QVariant PDFAppEditContentStructureItemModel::data(const QModelIndex& index, int role) const
{
    if (!index.isValid() || !m_snapshot.model)
    {
        return QVariant();
    }

    const quintptr id = index.internalId();
    if (id & PDFAppEditContentStructureHelper::SPECIAL)
    {
        return getSpecialData(id, role);
    }
    return getElementData(PDFContentStructureElementId(id - 1), role);
}

Qt::ItemFlags PDFAppEditContentStructureItemModel::flags(const QModelIndex& index) const
{
    switch (getKind(index))
    {
        case ElementKind:
            return Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsDragEnabled | Qt::ItemIsDropEnabled;

        case ArtifactsKind:
            return Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsDropEnabled;

        case NotTaggedKind:
            // No kind of the structure selection: a click selects its objects (the context)
            return Qt::ItemIsEnabled | Qt::ItemIsDropEnabled;

        case ObjectKind:
        case MoreKind:
            return Qt::ItemIsEnabled;

        default:
            break;
    }

    // The empty place of the view: a drop of tags at the end of the top level
    return Qt::ItemIsDropEnabled;
}

bool PDFAppEditContentStructureItemModel::canFetchMore(const QModelIndex& parent) const
{
    if (!m_isLevelByLevel || (parent.isValid() && getKind(parent) != ElementKind))
    {
        return false;
    }
    const PDFContentStructureElementId element = getParentElementOf(parent);
    return getElementRowCount(element) < int(getChildElements(element).size());
}

void PDFAppEditContentStructureItemModel::fetchMore(const QModelIndex& parent)
{
    if (!canFetchMore(parent))
    {
        return;
    }

    // One block of the children of one parent
    const PDFContentStructureElementId element = getParentElementOf(parent);
    const int from = getElementRowCount(element);
    const int to = int(std::min(getChildElements(element).size(), size_t(from) + size_t(FETCH_BLOCK)));
    beginInsertRows(parent, from, to - 1);
    m_fetched[element] = to;
    endInsertRows();
}

Qt::DropActions PDFAppEditContentStructureItemModel::supportedDropActions() const
{
    return Qt::MoveAction | Qt::CopyAction;
}

Qt::DropActions PDFAppEditContentStructureItemModel::supportedDragActions() const
{
    return Qt::MoveAction;
}

QStringList PDFAppEditContentStructureItemModel::mimeTypes() const
{
    return { QString::fromLatin1(PDFAppEditContentStructurePanel::TAGS_MIME_TYPE), QString::fromLatin1(PDFAppEditContentView::NODES_MIME_TYPE) };
}

QMimeData* PDFAppEditContentStructureItemModel::mimeData(const QModelIndexList& indexes) const
{
    std::vector<PDFContentStructureElementId> elements;
    for (const QModelIndex& index : indexes)
    {
        const PDFContentStructureElementId element = getElement(index);
        if (element > 0 && std::find(elements.cbegin(), elements.cend(), element) == elements.cend())
        {
            elements.push_back(element);
        }
    }

    if (elements.empty() || !m_snapshot.model)
    {
        return nullptr;
    }
    return PDFAppEditContentStructurePanel::createTagsMimeData(m_snapshot.model->getVersion(), elements);
}

bool PDFAppEditContentStructureItemModel::canDropMimeData(const QMimeData* data, Qt::DropAction action, int row, int column, const QModelIndex& parent) const
{
    Q_UNUSED(action);
    Q_UNUSED(column);

    if (!data || !m_snapshot.model || !m_context)
    {
        return false;
    }

    const int parentKind = getKind(parent);
    if (data->hasFormat(QString::fromLatin1(PDFAppEditContentStructurePanel::TAGS_MIME_TYPE)))
    {
        // Tags of the model shown now, which is still the model of the session
        quint64 version = 0;
        std::vector<PDFContentStructureElementId> elements;
        const PDFContentEditSession* session = m_context->getSession();
        const PDFContentStructureModelPointer sessionModel = session ? session->getStructure() : nullptr;
        if (!PDFAppEditContentStructurePanel::decodeTagsMimeData(data, &version, &elements) || version != m_snapshot.model->getVersion() || !sessionModel ||
            sessionModel->getVersion() != version)
        {
            return false;
        }

        // Onto a tag or between the tags; never under or between the rows Artifacts and Not tagged
        if (parentKind == ElementKind)
        {
            return true;
        }
        return !parent.isValid() && row <= getElementRowCount(0);
    }

    if (data->hasFormat(QString::fromLatin1(PDFAppEditContentView::NODES_MIME_TYPE)))
    {
        // Objects onto a tag, onto Artifacts, onto Not tagged - never between the rows
        return row < 0 && (parentKind == ElementKind || parentKind == ArtifactsKind || parentKind == NotTaggedKind);
    }
    return false;
}

bool PDFAppEditContentStructureItemModel::getMovePlace(const QModelIndex& parent, int row, const std::vector<PDFContentStructureElementId>& moved,
                                                       PDFContentStructureElementId* parentElement, PDFInteger* position) const
{
    if (!m_snapshot.model || (parent.isValid() && getKind(parent) != ElementKind))
    {
        return false;
    }

    const PDFContentStructureElementId target = getParentElementOf(parent);
    const PDFContentStructureElement* targetElement = m_snapshot.model->getElement(target);
    if (!targetElement)
    {
        return false;
    }

    // The gap among the shown rows: before the next shown child, which is not moved, else behind the previous one
    const std::vector<PDFContentStructureElementId>& shown = getChildElements(target);
    const int rows = getElementRowCount(target);
    const std::set<PDFContentStructureElementId> movedSet(moved.cbegin(), moved.cend());
    const int gap = (row < 0 || row > rows) ? rows : row;
    PDFContentStructureElementId before = -1;
    PDFContentStructureElementId after = -1;
    for (int i = gap; i < rows && before < 0; ++i)
    {
        if (!movedSet.count(shown[size_t(i)]))
        {
            before = shown[size_t(i)];
        }
    }
    for (int i = gap - 1; i >= 0 && before < 0 && after < 0; --i)
    {
        if (!movedSet.count(shown[size_t(i)]))
        {
            after = shown[size_t(i)];
        }
    }

    // The position among ALL children of the parent (content items too) without the moved elements; -1 = behind the last
    PDFInteger result = -1;
    PDFInteger index = 0;
    for (const PDFContentStructureChild& child : targetElement->children)
    {
        const bool isElement = child.kind == PDFContentStructureChild::Kind::Element;
        if (isElement && movedSet.count(child.element))
        {
            continue;
        }
        if (isElement && child.element == before)
        {
            result = index;
            break;
        }
        if (isElement && child.element == after)
        {
            result = index + 1;
            break;
        }
        ++index;
    }

    *parentElement = target;
    *position = result;
    return true;
}

bool PDFAppEditContentStructureItemModel::dropMimeData(const QMimeData* data, Qt::DropAction action, int row, int column, const QModelIndex& parent)
{
    if (!canDropMimeData(data, action, row, column, parent))
    {
        return false;
    }

    PendingDrop drop;
    drop.session = m_context->getSession();
    const int parentKind = getKind(parent);
    if (data->hasFormat(QString::fromLatin1(PDFAppEditContentStructurePanel::TAGS_MIME_TYPE)))
    {
        drop.kind = PendingDrop::Kind::MoveTags;
        PDFAppEditContentStructurePanel::decodeTagsMimeData(data, &drop.version, &drop.elements);
        if (parentKind == ElementKind && row < 0)
        {
            // Onto a tag: its last children
            drop.target = getElement(parent);
            drop.position = -1;
        }
        else if (!getMovePlace(parent, row, drop.elements, &drop.target, &drop.position))
        {
            return false;
        }
    }
    else
    {
        // The dragged objects are the selection: the command takes the changeable selection when it runs
        drop.kind = parentKind == ElementKind ? PendingDrop::Kind::TagContent : (parentKind == ArtifactsKind ? PendingDrop::Kind::MarkArtifact : PendingDrop::Kind::Untag);
        drop.target = getElement(parent);
    }

    // Only the request: the command is created and executed from the event loop (CLAUDE.md, item views); the view
    // must not remove or insert anything - false
    m_pendingDrop = std::move(drop);
    if (!m_isDropQueued)
    {
        m_isDropQueued = true;
        QMetaObject::invokeMethod(this, &PDFAppEditContentStructureItemModel::onQueuedDrop, Qt::QueuedConnection);
    }
    return false;
}

void PDFAppEditContentStructureItemModel::dropPendingDrop()
{
    m_pendingDrop = PendingDrop();
}

void PDFAppEditContentStructureItemModel::onQueuedDrop()
{
    m_isDropQueued = false;
    const PendingDrop drop = std::exchange(m_pendingDrop, PendingDrop());
    PDFAppEditContentContext* context = m_context.data();
    if (drop.kind == PendingDrop::Kind::None || !context || PDFDeferredDeletion::isRetired(context) || PDFDeferredDeletion::isRetired(this) || !drop.session ||
        context->getSession() != drop.session.data() || !context->isEditingAllowed())
    {
        return;
    }

    // Checked again: the model of a drag of tags is still the model of the session, the element of a drop of objects
    // exists, the selection has objects the user may change
    const PDFContentStructureModelPointer model = context->getSession()->getStructure();
    PDFContentCommandPointer command;
    switch (drop.kind)
    {
        case PendingDrop::Kind::MoveTags:
            if (model && model->getVersion() == drop.version && !drop.elements.empty())
            {
                command = PDFContentStructureCommands::createMoveTag(drop.elements, drop.target, drop.position);
            }
            break;

        case PendingDrop::Kind::TagContent:
        {
            const PDFContentStructureElement* element = model ? model->getElement(drop.target) : nullptr;
            std::vector<PDFContentNodeReference> nodes = context->getChangeableSelection();
            if (element && !element->isRemoved && !nodes.empty())
            {
                command = PDFContentStructureCommands::createTagContent(std::move(nodes), drop.target, -1);
            }
            break;
        }

        case PendingDrop::Kind::MarkArtifact:
        case PendingDrop::Kind::Untag:
        {
            std::vector<PDFContentNodeReference> nodes = context->getChangeableSelection();
            if (!nodes.empty())
            {
                command = drop.kind == PendingDrop::Kind::MarkArtifact ? PDFContentStructureCommands::createMarkArtifact(std::move(nodes), QByteArray(), QByteArray())
                                                                      : PDFContentStructureCommands::createUntag(std::move(nodes));
            }
            break;
        }

        case PendingDrop::Kind::None:
            break;
    }

    if (!command)
    {
        return;
    }

    // The target of a move stays open (its rows are built again from the event loop); one undo step; a refusal is told
    // by commandRefused (the text of the core) - the last call
    if (drop.kind == PendingDrop::Kind::MoveTags && drop.target > 0)
    {
        if (PDFAppEditContentStructureTabState* state = PDFAppEditContentStructureTabState::find(context))
        {
            state->setElementExpanded(drop.target, true);
        }
    }
    context->execute(command);
}

void PDFAppEditContentStructureItemModel::setMark(Mark mark, PDFContentStructureElementId element)
{
    if (mark != Mark::Element)
    {
        element = -1;
    }
    if (m_mark == mark && m_markedElement == element)
    {
        return;
    }

    const QModelIndex oldIndex = getMarkIndex();
    m_mark = mark;
    m_markedElement = element;
    const QModelIndex newIndex = getMarkIndex();
    for (const QModelIndex& index : { oldIndex, newIndex })
    {
        if (index.isValid())
        {
            Q_EMIT dataChanged(index, index, { IsMarkedRole });
        }
    }
}

QModelIndex PDFAppEditContentStructureItemModel::getMarkIndex() const
{
    switch (m_mark)
    {
        case Mark::Element:
            return findElement(m_markedElement);
        case Mark::Artifacts:
            return getArtifactsIndex();
        case Mark::NotTagged:
            return getNotTaggedIndex();
        case Mark::None:
            break;
    }
    return QModelIndex();
}

QModelIndex PDFAppEditContentStructureItemModel::getIndexOfId(quintptr id) const
{
    if (!id || PDFAppEditContentStructureHelper::isObjectId(id))
    {
        return QModelIndex();
    }
    if (id == PDFAppEditContentStructureHelper::ARTIFACTS_ROW)
    {
        return getArtifactsIndex();
    }
    if (id == PDFAppEditContentStructureHelper::NOT_TAGGED_ROW)
    {
        return getNotTaggedIndex();
    }
    return findElement(PDFContentStructureElementId(id - 1));
}

void PDFAppEditContentStructureItemModel::setDropTarget(const QModelIndex& index)
{
    const quintptr id = index.isValid() ? index.internalId() : 0;
    if (id == m_dropTarget)
    {
        return;
    }

    const QModelIndex oldIndex = getIndexOfId(m_dropTarget);
    m_dropTarget = id;
    for (const QModelIndex& changed : { oldIndex, index })
    {
        if (changed.isValid())
        {
            Q_EMIT dataChanged(changed, changed, { IsDropTargetRole });
        }
    }
}

// ---------------------------------------------------------------------------------------------------------------------
//  The state of the tab
// ---------------------------------------------------------------------------------------------------------------------

PDFAppEditContentStructureTabState::PDFAppEditContentStructureTabState(PDFAppEditContentContext* context, QObject* parent) :
    BaseClass(parent),
    PDFRetirable(this),
    m_context(context)
{
    setObjectName(QStringLiteral("editContentStructureState"));
    m_model = new PDFAppEditContentStructureItemModel(context, this);
    if (!context)
    {
        return;
    }

    // The context is the parent: a foreign sender all the same (the deferred deletion of the tool)
    PDFDeferredDeletion::connect(context, &PDFAppEditContentContext::sessionReplaced, this, &PDFAppEditContentStructureTabState::onSessionReplaced);
    PDFDeferredDeletion::connect(context, &PDFAppEditContentContext::structureSelectionChanged, this, &PDFAppEditContentStructureTabState::onStructureSelectionChanged);
    if (PDFAppEditContentOptions* options = context->getOptions())
    {
        PDFDeferredDeletion::connect(options, &PDFAppEditContentOptions::changed, this, &PDFAppEditContentStructureTabState::onOptionsChanged);
    }
    if (PDFAppEditContentSelection* selection = context->getSelection())
    {
        PDFDeferredDeletion::connect(selection, &PDFAppEditContentSelection::changed, this, &PDFAppEditContentStructureTabState::onObjectSelectionChanged);
    }
}

PDFAppEditContentStructureTabState::~PDFAppEditContentStructureTabState() = default;

PDFAppEditContentStructureTabState* PDFAppEditContentStructureTabState::find(const PDFAppEditContentContext* context)
{
    return context ? qobject_cast<PDFAppEditContentStructureTabState*>(context->getTabState(QLatin1String(PDFAppEditContentTabEntry::TAB_STRUCTURE))) : nullptr;
}

void PDFAppEditContentStructureTabState::attachService(PDFAppEditContentStructureTabService* service)
{
    m_service = service;
    if (service)
    {
        PDFDeferredDeletion::connect(service, &PDFAppEditContentStructureTabService::structureChanged, this, &PDFAppEditContentStructureTabState::onServiceChanged);
    }
    requestRebuild();
}

void PDFAppEditContentStructureTabState::setElementExpanded(PDFContentStructureElementId element, bool isExpanded)
{
    if (isExpanded)
    {
        m_expanded.insert(element);
    }
    else
    {
        m_expanded.erase(element);
    }
}

void PDFAppEditContentStructureTabState::setShown(bool isShown)
{
    m_isShown = isShown;
    if (!isShown)
    {
        // Nothing is pinned for a change made while the tab is hidden: the first rebuild afterwards has no model to
        // find appeared elements against (R30-1)
        m_lastModel.reset();
    }
    if (isShown && m_isDirty)
    {
        requestRebuild();
    }
}

void PDFAppEditContentStructureTabState::requestRebuild()
{
    if (!m_isShown)
    {
        // The rows of a hidden tab are not built (no walk per command); when it is shown
        m_isDirty = true;
        return;
    }
    if (!m_isRebuildQueued && !PDFDeferredDeletion::isRetired(this))
    {
        m_isRebuildQueued = true;
        QMetaObject::invokeMethod(this, &PDFAppEditContentStructureTabState::onQueuedRebuild, Qt::QueuedConnection);
    }
}

void PDFAppEditContentStructureTabState::onQueuedRebuild()
{
    m_isRebuildQueued = false;
    if (PDFDeferredDeletion::isRetired(this))
    {
        return;
    }
    if (!m_isShown)
    {
        m_isDirty = true;
        return;
    }
    rebuild();
}

void PDFAppEditContentStructureTabState::rebuild()
{
    if (!m_model || !m_context || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    m_isDirty = false;
    ++m_rebuildCount;

    // The snapshot: immutable values of now; the item model never reads the session afterwards
    PDFAppEditContentStructureItemModel::Snapshot snapshot;
    if (m_service)
    {
        snapshot.model = m_service->getModel();
        snapshot.page = m_service->getPageContent();
    }
    if (snapshot.page && m_context->getSession())
    {
        snapshot.container = m_context->getSession()->getContainer(snapshot.page->container);
        if (!snapshot.container || snapshot.container->getVersion() != snapshot.page->containerVersion)
        {
            snapshot.page.reset();
            snapshot.container.reset();
        }
    }
    snapshot.document = m_context->getDocumentPointer();
    snapshot.isPageScope = m_context->getOptions()->getValue(QString::fromLatin1(PDFAppEditContentOptions::STRUCTURE_SCOPE)).toString() != QLatin1String("document");

    // The job of a container above the bound runs for a new model: the rows keep the classified content of the last
    // snapshot of the same container, until the job delivers (R26-6; the snapshot holds that container object, so its
    // objects and the content stay one pair, the element ids are checked against the new model). The snapshot is always
    // of this session: sessionReplaced empties it (R30-5).
    const PDFAppEditContentStructureItemModel::Snapshot& previous = m_model->getSnapshot();
    if (!snapshot.page && m_service && m_service->isClassifying() && previous.page && previous.container &&
        previous.page->container == m_context->getContainerKey())
    {
        snapshot.page = previous.page;
        snapshot.container = previous.container;
    }

    // This page: the elements, which the user has just made without content on the shown page, and the selected ones
    // are shown also without content on the page (R26-2). The made ones are pinned for the shown container only: another
    // page or level clears them (R30-1); an element the model no longer has is no pin.
    const PDFContentContainerKey shownContainer = m_context->getContainerKey();
    if (shownContainer != m_pinnedContainer)
    {
        m_pinned.clear();
        m_pinnedContainer = shownContainer;
    }
    scanModel(m_lastModel.get(), snapshot.model);
    m_lastModel = snapshot.model;
    for (auto it = m_pinned.begin(); it != m_pinned.end();)
    {
        const PDFContentStructureElement* element = snapshot.model ? snapshot.model->getElement(*it) : nullptr;
        it = (!element || element->isRemoved) ? m_pinned.erase(it) : std::next(it);
    }
    if (m_context->getStructureSelection().isElements())
    {
        m_pinned.insert(m_context->getStructureSelection().elements.cbegin(), m_context->getStructureSelection().elements.cend());
    }
    snapshot.pinned = m_pinned;

    // The first rows of a tagged document show the top level open (frame -structure: Document and Part open)
    if (!m_isExpandedInitialized && snapshot.model && !snapshot.model->isEmpty())
    {
        m_isExpandedInitialized = true;
        if (const PDFContentStructureElement* root = snapshot.model->getElement(0))
        {
            for (const PDFContentStructureChild& child : root->children)
            {
                if (child.kind == PDFContentStructureChild::Kind::Element && child.element > 0)
                {
                    m_expanded.insert(child.element);
                }
            }
        }
    }

    m_model->setSnapshot(std::move(snapshot));
    updateMark();

    // The panel puts the expanded rows and the selection back - the last call
    Q_EMIT rebuilt();
}

void PDFAppEditContentStructureTabState::setLevelByLevelBound(size_t bound)
{
    if (m_model)
    {
        m_model->setLevelByLevelBound(bound);
    }
    requestRebuild();
}

void PDFAppEditContentStructureTabState::updateMark()
{
    if (!m_model || !m_context)
    {
        return;
    }

    // The tag of the key object of a selection of objects (contract 7: the nearest marked content decides)
    PDFAppEditContentStructureItemModel::Mark mark = PDFAppEditContentStructureItemModel::Mark::None;
    PDFContentStructureElementId element = -1;
    const PDFAppEditContentSelection* selection = m_context->getSelection();
    const PDFContentEditSession* session = m_context->getSession();
    if (session && selection && !selection->isEmpty() && m_context->getStructureSelection().isEmpty())
    {
        const PDFContentNodeReference key = selection->getKeyNode().node.isValid() ? selection->getKeyNode() : selection->getNodes().front();
        const PDFContentContainerPointer container = session->getContainer(key.container);
        const PDFContentStructureModelPointer model = m_service ? m_service->getModel() : nullptr;
        if (container && model)
        {
            const PDFContentNodeTag tag = PDFContentTagging::getTagOfNode(container.get(), model.get(), key.node);
            switch (tag.kind)
            {
                case PDFContentNodeTag::Kind::Tagged:
                    mark = PDFAppEditContentStructureItemModel::Mark::Element;
                    element = tag.element;
                    break;
                case PDFContentNodeTag::Kind::Artifact:
                    mark = PDFAppEditContentStructureItemModel::Mark::Artifacts;
                    break;
                case PDFContentNodeTag::Kind::NotTagged:
                    mark = PDFAppEditContentStructureItemModel::Mark::NotTagged;
                    break;
            }
        }
    }
    m_model->setMark(mark, element);
}

void PDFAppEditContentStructureTabState::scanModel(const PDFContentStructureModel* previous, const PDFContentStructureModelPointer& model)
{
    const bool isNewModel = previous && model && previous != model.get();
    if (!model || (!isNewModel && m_countedModel.lock() == model))
    {
        return;
    }

    // ONE pass over the elements of a new model: its tags counted (the subtitle), the elements, which the previous
    // model of this session (of the last rebuild of the shown tab) has not or has removed, pinned - when they have no
    // content on the shown page (a new tag, an Undo of a removal; a tag made by Tag as… has its content there)
    const PDFObjectReference page = m_pinnedContainer.kind == PDFContentContainerKey::Kind::Page ? m_pinnedContainer.reference : PDFObjectReference();
    int count = 0;
    for (const PDFContentStructureElement& element : model->getElements())
    {
        if (element.id <= 0 || element.isRemoved)
        {
            continue;
        }
        ++count;
        if (isNewModel && m_isShown)
        {
            const PDFContentStructureElement* old = previous->getElement(element.id);
            if ((!old || old->isRemoved) && !PDFAppEditContentStructureHelper::hasContentOfPage(element, page))
            {
                m_pinned.insert(element.id);
            }
        }
    }
    m_countedModel = model;
    m_tagCount = count;
    ++m_tagCountPasses;
}

int PDFAppEditContentStructureTabState::getTagCount(const PDFContentStructureModelPointer& model)
{
    if (!model)
    {
        return 0;
    }
    if (m_countedModel.lock() != model)
    {
        // Not seen by a rebuild yet (the texts of a panel ask first): counted now, the appeared elements are found by
        // the rebuild against its own last model
        int count = 0;
        for (const PDFContentStructureElement& element : model->getElements())
        {
            count += (element.id > 0 && !element.isRemoved) ? 1 : 0;
        }
        m_countedModel = model;
        m_tagCount = count;
        ++m_tagCountPasses;
    }
    return m_tagCount;
}

void PDFAppEditContentStructureTabState::onStructureSelectionChanged()
{
    updateMark();

    // The structure selection moved to other rows: the pinned elements are its elements now; a selection cleared by a
    // selection of objects keeps them (a new Document stays a row to drop the objects onto)
    if (!m_context || !m_model || m_context->getStructureSelection().isEmpty())
    {
        return;
    }
    std::set<PDFContentStructureElementId> pinned;
    const PDFAppEditContentStructureSelection& selection = m_context->getStructureSelection();
    if (selection.isElements())
    {
        pinned.insert(selection.elements.cbegin(), selection.elements.cend());
    }
    if (pinned == m_pinned)
    {
        return;
    }

    // The rows are built again only, when another element is shown than now (a click on a row with content changes no
    // row)
    std::set<PDFContentStructureElementId> oldExtra;
    std::set<PDFContentStructureElementId> newExtra;
    for (const PDFContentStructureElementId element : m_pinned)
    {
        if (!m_model->isShownByContent(element))
        {
            oldExtra.insert(element);
        }
    }
    for (const PDFContentStructureElementId element : pinned)
    {
        if (!m_model->isShownByContent(element))
        {
            newExtra.insert(element);
        }
    }
    m_pinned = std::move(pinned);
    if (oldExtra != newExtra && m_model->getSnapshot().isPageScope)
    {
        requestRebuild();
    }
}

void PDFAppEditContentStructureTabState::onServiceChanged()
{
    requestRebuild();
}

void PDFAppEditContentStructureTabState::onOptionsChanged(const QString& name)
{
    if (name == QLatin1String(PDFAppEditContentOptions::STRUCTURE_SCOPE))
    {
        requestRebuild();
    }
}

void PDFAppEditContentStructureTabState::onObjectSelectionChanged()
{
    updateMark();
}

void PDFAppEditContentStructureTabState::onSessionReplaced()
{
    // The element ids of the expanded and the pinned rows were of the old model (a new model is no "appeared" one)
    m_expanded.clear();
    m_pinned.clear();
    m_pinnedContainer = PDFContentContainerKey();
    m_lastModel.reset();
    m_isExpandedInitialized = false;
    if (m_model)
    {
        // The rows of the old session go now: the content kept for the rows while a job runs (rebuild) is never that
        // of the old session's container, whose node ids may name other objects in the new one (R30-5)
        m_model->dropPendingDrop();
        m_model->setSnapshot(PDFAppEditContentStructureItemModel::Snapshot());
    }
    requestRebuild();
}

void PDFAppEditContentStructureTabState::retire()
{
    m_isShown = false;
    if (m_model)
    {
        m_model->dropPendingDrop();
    }
}

// ---------------------------------------------------------------------------------------------------------------------
//  The tab
// ---------------------------------------------------------------------------------------------------------------------

PDFAppEditContentStructureTab::PDFAppEditContentStructureTab(PDFAppEditContentContext* context, PDFAppEditContentStructureTabState* state, QWidget* parent) :
    BaseClass(parent),
    PDFRetirable(this),
    m_context(context),
    m_state(state),
    m_model(state ? state->getItemModel() : nullptr)
{
    setObjectName(QStringLiteral("editContentStructure"));

    QVBoxLayout* layout = new QVBoxLayout(this);
    layout->setContentsMargins(PDFAppPanelWidgets::CONTENT_PADDING_SIDE, 8, PDFAppPanelWidgets::CONTENT_PADDING_SIDE, PDFAppPanelWidgets::CONTENT_PADDING_BOTTOM);
    layout->setSpacing(8);

    // The header (frame -structure): "Structure" / "Tagged PDF · 214 tags · 28 on this page", the button of the reading
    // order (checked while the reading order is shown)
    QHBoxLayout* headerLayout = new QHBoxLayout();
    headerLayout->setContentsMargins(0, 0, 0, 0);
    headerLayout->setSpacing(8);
    QVBoxLayout* titleLayout = new QVBoxLayout();
    titleLayout->setContentsMargins(0, 0, 0, 0);
    titleLayout->setSpacing(0);
    m_title = new PDFAppHeaderText(PDFThemeFonts::getFont(QFont::DemiBold, 14), PDFThemeColors::TextPrimary, this);
    m_title->setObjectName(QStringLiteral("editContentStructureTitle"));
    m_subtitle = new PDFAppHeaderText(PDFThemeFonts::getFont(QFont::Normal, 11), PDFThemeColors::TextTertiary, this);
    m_subtitle->setObjectName(QStringLiteral("editContentStructureSubtitle"));
    titleLayout->addWidget(m_title);
    titleLayout->addWidget(m_subtitle);
    headerLayout->addLayout(titleLayout, 1);
    m_readingOrderButton = PDFAppPanelWidgets::createHeaderButton(this, QStringLiteral("reading-order"), tr("Reading order"), QStringLiteral("editContentStructureReadingOrder"));
    m_readingOrderButton->setCheckable(true);
    headerLayout->addWidget(m_readingOrderButton, 0, Qt::AlignTop);
    layout->addLayout(headerLayout);

    // The scope (frame -structure: two filter chips 32 px, gap 6, This page selected)
    QHBoxLayout* scopeLayout = new QHBoxLayout();
    scopeLayout->setContentsMargins(0, 0, 0, 0);
    scopeLayout->setSpacing(6);
    for (QPointer<QPushButton>* chip : { &m_pageChip, &m_documentChip })
    {
        QPushButton* button = new QPushButton(this);
        button->setCheckable(true);
        button->setAutoDefault(false);
        button->setFixedHeight(32);
        PDFWidgetStyleProperties::set(button, PDFWidgetStyleProperties::CHIP);
        scopeLayout->addWidget(button);
        *chip = button;
    }
    m_pageChip->setObjectName(QStringLiteral("editContentStructureThisPage"));
    m_documentChip->setObjectName(QStringLiteral("editContentStructureWholeDocument"));
    scopeLayout->addStretch(1);
    layout->addLayout(scopeLayout);

    // A document without a structure (no frame, zadani.md 2.9): the text and the first action
    PDFAppParagraph* empty = new PDFAppParagraph(PDFThemeFonts::getFont(QFont::Normal, 11), 13, PDFThemeColors::TextTertiary, this);
    empty->setObjectName(QStringLiteral("editContentStructureEmpty"));
    m_emptyText = empty;
    layout->addWidget(empty);
    m_emptyButton = new QPushButton(this);
    m_emptyButton->setObjectName(QStringLiteral("editContentStructureStart"));
    m_emptyButton->setAutoDefault(false);
    m_emptyButton->setIcon(PDFThemeIcons::getIcon(QStringLiteral("structure-tag")));
    QHBoxLayout* emptyLayout = new QHBoxLayout();
    emptyLayout->setContentsMargins(0, 0, 0, 0);
    emptyLayout->addWidget(m_emptyButton);
    emptyLayout->addStretch(1);
    layout->addLayout(emptyLayout);

    // The tree: the chevrons of the view, 14 px per level (frame -structure)
    m_tree = new PDFTreeView(this);
    m_tree->setObjectName(QStringLiteral("editContentStructureTree"));
    m_tree->setHeaderHidden(true);
    m_tree->setRootIsDecorated(true);
    m_tree->setIndentation(14);
    m_tree->setUniformRowHeights(true);
    m_tree->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_tree->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_tree->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_tree->setDragEnabled(true);
    m_tree->setAcceptDrops(true);
    m_tree->setDropIndicatorShown(true);
    m_tree->setDragDropMode(QAbstractItemView::DragDrop);
    m_tree->setDefaultDropAction(Qt::MoveAction);
    m_tree->setContextMenuPolicy(Qt::CustomContextMenu);
    PDFAppPanelWidgets::prepareView(m_tree);
    m_tree->setItemDelegate(new PDFAppEditContentStructureDelegate(m_tree));
    m_tree->setModel(m_model.data());
    m_tree->viewport()->installEventFilter(this);
    m_tree->installEventFilter(this);
    layout->addWidget(m_tree, 1);

    // The note under the tree (frame -structure: Regular 11 text/muted)
    PDFAppParagraph* note = new PDFAppParagraph(PDFThemeFonts::getFont(QFont::Normal, 11), 13, PDFThemeColors::TextMuted, this);
    note->setObjectName(QStringLiteral("editContentStructureNote"));
    m_note = note;
    layout->addWidget(note);

    // The signals of the view from the event loop (a slot changes the state of the tool)
    PDFAppItemViewSignalRelay* relay = new PDFAppItemViewSignalRelay(m_tree, this);
    connect(relay, &PDFAppItemViewSignalRelay::selectionChanged, this, &PDFAppEditContentStructureTab::onTreeSelectionChanged);
    connect(relay, &PDFAppItemViewSignalRelay::clicked, this, &PDFAppEditContentStructureTab::onTreeClicked);
    connect(relay, &PDFAppItemViewSignalRelay::activated, this, &PDFAppEditContentStructureTab::onTreeClicked);
    connect(m_tree.data(), &QTreeView::expanded, this, &PDFAppEditContentStructureTab::onExpanded);
    connect(m_tree.data(), &QTreeView::collapsed, this, &PDFAppEditContentStructureTab::onCollapsed);
    connect(m_tree.data(), &QWidget::customContextMenuRequested, this, &PDFAppEditContentStructureTab::onContextMenuRequested);
    connect(m_pageChip.data(), &QPushButton::clicked, this, &PDFAppEditContentStructureTab::onPageChipClicked);
    connect(m_documentChip.data(), &QPushButton::clicked, this, &PDFAppEditContentStructureTab::onDocumentChipClicked);
    connect(m_readingOrderButton.data(), &QToolButton::clicked, this, &PDFAppEditContentStructureTab::onReadingOrderClicked);
    connect(m_emptyButton.data(), &QPushButton::clicked, this, &PDFAppEditContentStructureTab::onEmptyButtonClicked);
    if (context)
    {
        PDFDeferredDeletion::connect(context, &PDFAppEditContentContext::structureSelectionChanged, this, &PDFAppEditContentStructureTab::onStructureSelectionChanged);
        PDFDeferredDeletion::connect(context->getOptions(), &PDFAppEditContentOptions::changed, this, &PDFAppEditContentStructureTab::onOptionsChanged);
        PDFDeferredDeletion::connect(context, &PDFAppEditContentContext::editingAllowedChanged, this, &PDFAppEditContentStructureTab::updateTexts);
    }
    if (state)
    {
        PDFDeferredDeletion::connect(state, &PDFAppEditContentStructureTabState::rebuilt, this, &PDFAppEditContentStructureTab::onRebuilt);
    }

    // The tab is built again at a change of the language: the status text of the service in the new language, from the
    // event loop (no emission inside of the constructor of a part)
    if (PDFAppEditContentStructureTabService* service = PDFAppEditContentStructureTabService::find(context))
    {
        QMetaObject::invokeMethod(service, &PDFAppEditContentStructureTabService::updateStatusText, Qt::QueuedConnection);
    }

    restoreView();
    updateTexts();
}

PDFAppEditContentStructureTab::~PDFAppEditContentStructureTab()
{
    if (m_tree)
    {
        m_tree->viewport()->removeEventFilter(this);
        m_tree->removeEventFilter(this);
    }
}

void PDFAppEditContentStructureTab::retire()
{
    // The texts of the part are taken away; the rows are not built for this panel any more
    if (m_context && m_isDragStatusShown)
    {
        m_context->setPartStatusText(QLatin1String(DRAG_STATUS_PART), QString(), true);
    }
    if (m_context && m_isKeyStatusShown)
    {
        m_context->setPartStatusText(QLatin1String(KEY_STATUS_PART), QString(), true);
    }
    m_isDragStatusShown = false;
    m_isKeyStatusShown = false;
    m_queuedKey = NoKey;
    m_contextMenuElement = -1;
}

void PDFAppEditContentStructureTab::changeEvent(QEvent* event)
{
    BaseClass::changeEvent(event);
    if (event->type() == QEvent::LanguageChange)
    {
        updateTexts();
        if (m_state)
        {
            // The texts of the rows (the kinds of the objects, the counts) are translated
            m_state->requestRebuild();
        }
    }
}

void PDFAppEditContentStructureTab::showEvent(QShowEvent* event)
{
    BaseClass::showEvent(event);
    if (PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    // The first show asks for the model (the service is the one caller of requestStructure); a change while the tab
    // was hidden builds the rows now, from the event loop
    if (m_state)
    {
        m_state->setShown(true);
    }
    if (PDFAppEditContentStructureTabService* service = PDFAppEditContentStructureTabService::find(m_context.data()))
    {
        service->ensureModel();
    }
}

void PDFAppEditContentStructureTab::hideEvent(QHideEvent* event)
{
    BaseClass::hideEvent(event);
    if (m_state && !PDFDeferredDeletion::isRetired(this))
    {
        m_state->setShown(false);
    }
}

bool PDFAppEditContentStructureTab::eventFilter(QObject* watched, QEvent* event)
{
    if (m_tree && watched == m_tree->viewport() && handleDragEvent(event))
    {
        return true;
    }
    if (m_tree && watched == m_tree.data() && handleKeyEvent(event))
    {
        return true;
    }
    return BaseClass::eventFilter(watched, event);
}

bool PDFAppEditContentStructureTab::handleKeyEvent(QEvent* event)
{
    if (event->type() != QEvent::ShortcutOverride && event->type() != QEvent::KeyPress)
    {
        return false;
    }

    // The keys of the tree (the decision of the coordinator, R27-3): Delete, Alt+Up, Alt+Down, Alt+Shift+Left,
    // Alt+Shift+Right - own keys of the tree while it has the focus (no shortcut of the tool or of the window takes them
    // here); Enter / Return stay the view's own (activated)
    const PDFAppToolKeyGroup group = getKeyGroup();
    const PDFAppToolKey* key = group.findKey(static_cast<const QKeyEvent*>(event));
    if (!key)
    {
        return false;
    }

    event->accept();
    if (event->type() == QEvent::KeyPress && !PDFDeferredDeletion::isRetired(this))
    {
        // The work from the event loop (a command; its slots may rebuild this panel)
        const bool isQueued = m_queuedKey != NoKey;
        m_queuedKey = key->id;
        if (!isQueued)
        {
            QMetaObject::invokeMethod(this, &PDFAppEditContentStructureTab::onQueuedKey, Qt::QueuedConnection);
        }
    }
    return true;
}

void PDFAppEditContentStructureTab::onQueuedKey()
{
    const int key = std::exchange(m_queuedKey, NoKey);
    if (key == NoKey || !m_context || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    switch (key)
    {
        case KeyRemove:
            // Remove Tag of the selected tags (the action of the card Tag; nothing without a selected tag) - the last call
            if (m_context->getStructureSelection().isElements())
            {
                m_context->triggerAction(QLatin1String(PDFAppEditContentActionIds::TAG_REMOVE));
            }
            break;

        case KeyMoveUp:
            runKeyMove(KeyMove::Up);
            break;

        case KeyMoveDown:
            runKeyMove(KeyMove::Down);
            break;

        case KeyMoveOut:
            runKeyMove(KeyMove::Out);
            break;

        case KeyMoveIn:
            runKeyMove(KeyMove::In);
            break;

        default:
            break;
    }
}

void PDFAppEditContentStructureTab::runKeyMove(KeyMove move)
{
    PDFAppEditContentContext* context = m_context.data();
    const PDFContentEditSession* session = context ? context->getSession() : nullptr;
    const PDFContentStructureModelPointer model = session ? session->getStructure() : nullptr;
    const PDFAppEditContentStructureSelection& selection = context ? context->getStructureSelection() : PDFAppEditContentStructureSelection();
    if (!model || !selection.isElements() || !context->isEditingAllowed())
    {
        return;
    }

    // The selected tags as the user has them now; one MoveTag (one step of undo); a move, which is not possible, says
    // why (the status text of the part of the keys, shown over the tools)
    std::vector<PDFContentStructureElementId> ordered;
    PDFContentStructureElementId parent = -1;
    PDFInteger position = -1;
    QString errorText;
    const bool isPossible = getKeyMove(*model, selection.elements, move, &ordered, &parent, &position, &errorText);
    const QPointer<PDFAppEditContentStructureTab> guard(this);
    if (m_isKeyStatusShown || !errorText.isEmpty())
    {
        m_isKeyStatusShown = !errorText.isEmpty();
        context->setPartStatusText(QLatin1String(KEY_STATUS_PART), errorText, true);
    }
    if (!isPossible || !guard || PDFDeferredDeletion::isRetired(this) || !m_context)
    {
        return;
    }

    // The new parent stays open (its rows are built again from the event loop) - the command is the last call
    if (PDFAppEditContentStructureTabState* state = PDFAppEditContentStructureTabState::find(context); state && parent > 0)
    {
        state->setElementExpanded(parent, true);
    }
    context->execute(PDFContentStructureCommands::createMoveTag(std::move(ordered), parent, position));
}

bool PDFAppEditContentStructureTab::getKeyMove(const PDFContentStructureModel& model, const std::vector<PDFContentStructureElementId>& elements, KeyMove move,
                                               std::vector<PDFContentStructureElementId>* ordered, PDFContentStructureElementId* parent, PDFInteger* position,
                                               QString* errorText)
{
    ordered->clear();
    *parent = -1;
    *position = -1;

    // The elements and their one parent
    std::set<PDFContentStructureElementId> moved;
    PDFContentStructureElementId parentId = -1;
    const PDFContentStructureElement* first = nullptr;
    for (const PDFContentStructureElementId id : elements)
    {
        const PDFContentStructureElement* element = id > 0 ? model.getElement(id) : nullptr;
        if (!element || element->isRemoved)
        {
            return false;
        }
        if (!first)
        {
            first = element;
            parentId = element->parent;
        }
        else if (element->parent != parentId)
        {
            *errorText = tr("The selected tags have different parents; move them one by one");
            return false;
        }
        moved.insert(id);
    }
    const PDFContentStructureElement* parentElement = first ? model.getElement(parentId) : nullptr;
    if (!parentElement)
    {
        return false;
    }

    // The children of the parent without the moved elements (the positions of MoveTag); the moved ones in their order,
    // the sibling tag right before the first of them and right after the last of them
    PDFInteger index = 0;
    PDFInteger previousIndex = -1;
    PDFInteger nextIndex = -1;
    PDFContentStructureElementId previousElement = -1;
    for (const PDFContentStructureChild& child : parentElement->children)
    {
        const bool isElement = child.kind == PDFContentStructureChild::Kind::Element;
        const PDFContentStructureElement* childElement = isElement ? model.getElement(child.element) : nullptr;
        const bool isTag = childElement && !childElement->isRemoved && childElement->parent == parentId;
        if (isElement && moved.count(child.element))
        {
            if (std::find(ordered->cbegin(), ordered->cend(), child.element) == ordered->cend())
            {
                ordered->push_back(child.element);
            }
            ++index;
            continue;
        }
        if (isTag && ordered->empty())
        {
            previousIndex = index - PDFInteger(ordered->size());
            previousElement = child.element;
        }
        else if (isTag && ordered->size() == moved.size() && nextIndex < 0)
        {
            nextIndex = index - PDFInteger(ordered->size());
        }
        ++index;
    }
    if (ordered->size() != moved.size())
    {
        return false;
    }

    // A refusal names the tag the check is about - the first moved one (up, into the tag above), the last one (down) -,
    // or the selection as a whole for more tags (R30-8)
    const bool isOne = ordered->size() == 1;
    const QString firstName = PDFAppEditContentStructureHelper::getTypeText(*model.getElement(ordered->front()));
    const QString lastName = PDFAppEditContentStructureHelper::getTypeText(*model.getElement(ordered->back()));
    switch (move)
    {
        case KeyMove::Up:
            if (previousIndex < 0)
            {
                *errorText = isOne ? tr("The tag “%1” is the first tag of its parent").arg(firstName) : tr("The selected tags are at the beginning of their parent");
                return false;
            }
            *parent = parentId;
            *position = previousIndex;
            return true;

        case KeyMove::Down:
            if (nextIndex < 0)
            {
                *errorText = isOne ? tr("The tag “%1” is the last tag of its parent").arg(lastName) : tr("The selected tags are at the end of their parent");
                return false;
            }
            *parent = parentId;
            *position = nextIndex + 1;
            return true;

        case KeyMove::Out:
        {
            // To the place right after the parent among the children of the grandparent (the parent is no root)
            const PDFContentStructureElement* grandparent = parentId > 0 ? model.getElement(parentElement->parent) : nullptr;
            if (!grandparent)
            {
                *errorText = isOne ? tr("The tag “%1” is at the top level").arg(firstName) : tr("The selected tags are at the top level");
                return false;
            }
            PDFInteger parentIndex = 0;
            bool isFound = false;
            for (const PDFContentStructureChild& child : grandparent->children)
            {
                if (child.kind == PDFContentStructureChild::Kind::Element && child.element == parentId)
                {
                    isFound = true;
                    break;
                }
                ++parentIndex;
            }
            if (!isFound)
            {
                return false;
            }
            *parent = grandparent->id;
            *position = parentIndex + 1;
            return true;
        }

        case KeyMove::In:
            if (previousElement < 0)
            {
                *errorText = isOne ? tr("The tag “%1” has no tag above it to go into").arg(firstName) : tr("The selected tags have no tag above them to go into");
                return false;
            }
            *parent = previousElement;
            *position = -1;
            return true;
    }
    return false;
}

PDFAppToolKeyGroup PDFAppEditContentStructureTab::getKeyGroup()
{
    PDFAppToolKeyGroup group(tr("In the Structure tab"), tr("Click a tag first"), PDFAppToolKeyGroup::Place::Part);
    group.add(KeyRemove, tr("Remove the selected tags"), { QKeySequence(Qt::Key_Delete) });
    group.add(KeyMoveUp, tr("Move the tag up"), { QKeySequence(Qt::ALT | Qt::Key_Up) });
    group.add(KeyMoveDown, tr("Move the tag down"), { QKeySequence(Qt::ALT | Qt::Key_Down) });
    group.add(KeyMoveOut, tr("Move the tag out of its parent"), { QKeySequence(Qt::ALT | Qt::SHIFT | Qt::Key_Left) });
    group.add(KeyMoveIn, tr("Move the tag into the tag above it"), { QKeySequence(Qt::ALT | Qt::SHIFT | Qt::Key_Right) });
    return group;
}

bool PDFAppEditContentStructureTab::isDragOfTool(const QObject* source) const
{
    // A drag of the canvas or of the tab Objects of this tool: its source is a widget inside of the host of the tool; a
    // drag of another document or application is refused (as the tab Layers refuses it)
    if (!source || !m_context)
    {
        return false;
    }

    const QWidget* widget = qobject_cast<const QWidget*>(source);
    if (!widget)
    {
        const QObject* object = source;
        for (int depth = 0; object && depth < PDFAppEditContentStructureHelper::MAXIMUM_WIDGET_DEPTH; ++depth, object = object->parent())
        {
            if (object == m_context.data())
            {
                return true;
            }
        }
        return false;
    }
    if (const QWidget* host = m_context->getDialogParent())
    {
        return widget == host || host->isAncestorOf(widget);
    }
    return widget->window() == window() || widget == m_context->getView();
}

bool PDFAppEditContentStructureTab::handleDragEvent(QEvent* event)
{
    switch (event->type())
    {
        case QEvent::DragEnter:
        case QEvent::DragMove:
        case QEvent::Drop:
        {
            QDropEvent* dropEvent = static_cast<QDropEvent*>(event);
            const QMimeData* mimeData = dropEvent->mimeData();
            const bool isTags = mimeData && mimeData->hasFormat(QString::fromLatin1(PDFAppEditContentStructurePanel::TAGS_MIME_TYPE));
            const bool isNodes = mimeData && mimeData->hasFormat(QString::fromLatin1(PDFAppEditContentView::NODES_MIME_TYPE));
            if ((isTags && dropEvent->source() != m_tree.data()) || (isNodes && !isTags && !isDragOfTool(dropEvent->source())))
            {
                // Tags only from this tree, objects only from this tool: no target, no drop
                updateDragStatus(nullptr, QPoint());
                dropEvent->ignore();
                return true;
            }
            if (event->type() == QEvent::Drop || (!isTags && !isNodes))
            {
                // The view drops (the model records the drop); the mark of the target ends
                updateDragStatus(nullptr, QPoint());
                return false;
            }
            updateDragStatus(mimeData, dropEvent->position().toPoint());
            return false;
        }

        case QEvent::DragLeave:
            updateDragStatus(nullptr, QPoint());
            return false;

        default:
            return false;
    }
}

void PDFAppEditContentStructureTab::updateDragStatus(const QMimeData* mimeData, const QPoint& position)
{
    using H = PDFAppEditContentStructureHelper;

    QString text;
    QModelIndex target;
    const PDFContentStructureModelPointer model = m_model ? m_model->getSnapshot().model : nullptr;
    if (mimeData && m_model && m_context && m_tree && model)
    {
        const QModelIndex index = m_tree->indexAt(position);
        const int kind = m_model->getKind(index);
        if (mimeData->hasFormat(QString::fromLatin1(PDFAppEditContentStructurePanel::TAGS_MIME_TYPE)))
        {
            // Frame -structure-move: "Moving the tag Caption before the figure · release to drop it · ..."
            quint64 version = 0;
            std::vector<PDFContentStructureElementId> elements;
            const PDFContentStructureElement* first = nullptr;
            if (PDFAppEditContentStructurePanel::decodeTagsMimeData(mimeData, &version, &elements) && !elements.empty())
            {
                first = model->getElement(elements.front());
            }
            const PDFContentStructureElement* over = kind == PDFAppEditContentStructureItemModel::ElementKind ? model->getElement(m_model->getElement(index)) : nullptr;
            if (first && over)
            {
                const int edge = H::getDropEdge(m_tree->visualRect(index), position);
                const QString name = H::getTypeText(*first);
                const QString targetText = H::getTargetText(*over);
                const int count = int(elements.size());
                if (count == 1)
                {
                    text = edge < 0 ? tr("Moving the tag %1 before the %2 · release to drop it · the reading order changes, the page does not").arg(name, targetText)
                                    : (edge > 0 ? tr("Moving the tag %1 after the %2 · release to drop it · the reading order changes, the page does not").arg(name, targetText)
                                                : tr("Moving the tag %1 into the %2 · release to drop it · the reading order changes, the page does not").arg(name, targetText));
                }
                else
                {
                    text = edge < 0 ? tr("Moving %Ln tags before the %1 · release to drop them · the reading order changes, the page does not", nullptr, count).arg(targetText)
                                    : (edge > 0 ? tr("Moving %Ln tags after the %1 · release to drop them · the reading order changes, the page does not", nullptr, count).arg(targetText)
                                                : tr("Moving %Ln tags into the %1 · release to drop them · the reading order changes, the page does not", nullptr, count).arg(targetText));
                }
            }
        }
        else if (mimeData->hasFormat(QString::fromLatin1(PDFAppEditContentView::NODES_MIME_TYPE)))
        {
            // A drop of objects (no frame; the words of -layers-assign)
            const int count = int(m_context->getChangeableSelection().size());
            if (kind == PDFAppEditContentStructureItemModel::ElementKind)
            {
                const PDFContentStructureElement* element = model->getElement(m_model->getElement(index));
                if (element)
                {
                    target = index;
                    text = (count == 1 ? tr("Dragging %Ln object onto the tag “%1” · release to tag it", nullptr, count)
                                       : tr("Dragging %Ln objects onto the tag “%1” · release to tag them", nullptr, count))
                               .arg(H::getTypeText(*element));
                }
            }
            else if (kind == PDFAppEditContentStructureItemModel::ArtifactsKind)
            {
                target = index;
                text = count == 1 ? tr("Dragging %Ln object onto Artifacts · release to mark it as an artifact", nullptr, count)
                                  : tr("Dragging %Ln objects onto Artifacts · release to mark them as artifacts", nullptr, count);
            }
            else if (kind == PDFAppEditContentStructureItemModel::NotTaggedKind)
            {
                target = index;
                text = count == 1 ? tr("Dragging %Ln object onto Not tagged · release to remove its tag", nullptr, count)
                                  : tr("Dragging %Ln objects onto Not tagged · release to remove their tags", nullptr, count);
            }
        }
    }

    if (m_model)
    {
        m_model->setDropTarget(target);
    }

    // Shown also while the drag of the tool Select runs - the last call (the status bar)
    if (m_context && (m_isDragStatusShown || !text.isEmpty()))
    {
        m_isDragStatusShown = !text.isEmpty();
        m_context->setPartStatusText(QLatin1String(DRAG_STATUS_PART), text, true);
    }
}

bool PDFAppEditContentStructureTab::isTreeAt(const PDFAppEditContentContext* context, const QPoint& globalPosition)
{
    // The widget under the point (the top window there), its tab found by its parents
    QWidget* widget = context ? QApplication::widgetAt(globalPosition) : nullptr;
    const QWidget* current = widget;
    for (int depth = 0; current && depth < PDFAppEditContentStructureHelper::MAXIMUM_WIDGET_DEPTH; ++depth, current = current->parentWidget())
    {
        if (const PDFAppEditContentStructureTab* tab = qobject_cast<const PDFAppEditContentStructureTab*>(current))
        {
            const PDFTreeView* tree = tab->m_tree.data();
            return tab->m_context.data() == context && tree && tree->isVisible() && (widget == tree || tree->isAncestorOf(widget)) && !PDFDeferredDeletion::isRetired(tab);
        }
    }
    return false;
}

void PDFAppEditContentStructureTab::updateTexts()
{
    if (m_title)
    {
        m_title->setHeaderText(tr("Structure"));
    }

    const PDFAppEditContentStructureTabService* service = PDFAppEditContentStructureTabService::find(m_context.data());
    const PDFContentStructureModelPointer model = service ? service->getModel() : nullptr;
    const PDFContentTaggedPagePointer page = service ? service->getPageContent() : nullptr;

    // The subtitle: "Tagged PDF · 214 tags · 28 on this page" (frame -structure); the rest has no frame
    QStringList parts;
    if (!model)
    {
        parts << tr("Reading the tags…");
    }
    else if (model->isEmpty())
    {
        parts << tr("No tags");
    }
    else
    {
        // Counted once per model by the state (not at every text update)
        const int tags = m_state ? m_state->getTagCount(model) : 0;
        parts << tr("Tagged PDF") << tr("%Ln tags", nullptr, tags);
        if (page)
        {
            parts << tr("%Ln on this page", nullptr, int(page->items.size()));
        }
    }
    if (m_subtitle)
    {
        m_subtitle->setHeaderText(parts.join(PDFComponentPainter::getDetailSeparator()));
    }

    // The chips and the button of the reading order follow the options
    const PDFAppEditContentOptions* options = m_context ? m_context->getOptions() : nullptr;
    const bool isPageScope = !options || options->getValue(QString::fromLatin1(PDFAppEditContentOptions::STRUCTURE_SCOPE)).toString() != QLatin1String("document");
    if (m_pageChip && m_documentChip)
    {
        m_pageChip->setText(tr("This page"));
        m_documentChip->setText(tr("Whole document"));
        m_pageChip->setChecked(isPageScope);
        m_documentChip->setChecked(!isPageScope);
    }
    if (m_readingOrderButton)
    {
        m_readingOrderButton->setToolTip(tr("Reading order"));
        m_readingOrderButton->setChecked(options && options->getBool(QString::fromLatin1(PDFAppEditContentOptions::SHOW_READING_ORDER)));
    }

    // A document without a structure: the text and the first action (no frame)
    const bool isEmpty = model && model->isEmpty();
    if (PDFAppParagraph* empty = qobject_cast<PDFAppParagraph*>(m_emptyText.data()))
    {
        empty->setText(isEmpty ? tr("The document has no tags, so a screen reader has to guess its reading order. Start the tags with a Document tag, or tag "
                                    "objects of the page with Tag as in their menu.")
                               : QString());
        empty->setVisible(isEmpty);
    }
    if (m_emptyButton)
    {
        const PDFAppEditContentActionEntry* entry = m_context ? m_context->getRegistry()->findAction(QLatin1String(PDFAppEditContentActionIds::TAG_NEW)) : nullptr;
        m_emptyButton->setText(tr("Add a Document Tag"));
        m_emptyButton->setVisible(isEmpty && entry);
        m_emptyButton->setEnabled(entry && entry->isEnabled(m_context.data()));
    }
    if (PDFAppParagraph* note = qobject_cast<PDFAppParagraph*>(m_note.data()))
    {
        note->setText(tr("The order of the tree is the reading order. Drag a tag to move it; drag objects from the page onto a tag to add them to it."));
        note->setVisible(model && !isEmpty);
    }
}

void PDFAppEditContentStructureTab::restoreView()
{
    if (!m_tree || !m_model || !m_state)
    {
        return;
    }

    // The expanded rows of the state (element ids), then the selection of the context
    m_isSyncing = true;
    for (const PDFContentStructureElementId element : m_state->getExpandedElements())
    {
        QModelIndex index;
        if (element == PDFAppEditContentStructureTabState::ARTIFACTS_ROW)
        {
            index = m_model->getArtifactsIndex();
        }
        else if (element == PDFAppEditContentStructureTabState::NOT_TAGGED_ROW)
        {
            index = m_model->getNotTaggedIndex();
        }
        else
        {
            index = m_model->findElement(element);
        }
        if (index.isValid())
        {
            m_tree->setExpanded(index, true);
        }
    }
    m_isSyncing = false;
    syncSelectionFromContext();
}

void PDFAppEditContentStructureTab::syncSelectionFromContext()
{
    if (!m_tree || !m_model || !m_context)
    {
        return;
    }

    // The rows of the structure selection (those shown); its own echo through the relay is recognized by
    // m_syncedElements - only a change of the user sets the selection of the context
    const PDFAppEditContentStructureSelection& selection = m_context->getStructureSelection();
    QItemSelection rows;
    QModelIndex current;
    m_syncedElements.clear();
    m_isSyncedArtifacts = false;
    if (selection.isElements())
    {
        for (const PDFContentStructureElementId element : selection.elements)
        {
            const QModelIndex index = m_model->findElement(element);
            if (index.isValid())
            {
                rows.select(index, index);
                current = index;
                m_syncedElements.insert(element);
            }
        }
    }
    else if (selection.isArtifacts())
    {
        const QModelIndex index = m_model->getArtifactsIndex();
        if (index.isValid())
        {
            rows.select(index, index);
            current = index;
            m_isSyncedArtifacts = true;
        }
    }

    m_isSyncing = true;
    m_tree->selectionModel()->select(rows, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
    if (current.isValid())
    {
        m_tree->selectionModel()->setCurrentIndex(current, QItemSelectionModel::NoUpdate);
        m_tree->scrollTo(current);
    }
    m_isSyncing = false;
}

void PDFAppEditContentStructureTab::onRebuilt()
{
    restoreView();
    updateTexts();
}

void PDFAppEditContentStructureTab::onStructureSelectionChanged()
{
    syncSelectionFromContext();

    // The reason of a refused key move was about the tags selected before (the status bar is foreign code: the last call)
    if (m_isKeyStatusShown && m_context)
    {
        m_isKeyStatusShown = false;
        m_context->setPartStatusText(QLatin1String(KEY_STATUS_PART), QString(), true);
    }
}

void PDFAppEditContentStructureTab::onTreeSelectionChanged()
{
    if (!m_tree || !m_model || !m_context || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    // The selection of the view now (read from the event loop); the current row is the last element
    const QModelIndexList rows = m_tree->selectionModel()->selectedRows();
    const QModelIndex current = m_tree->selectionModel()->currentIndex();
    std::set<PDFContentStructureElementId> elements;
    std::vector<PDFContentStructureElementId> ordered;
    bool isArtifacts = false;
    for (const QModelIndex& index : rows)
    {
        const int kind = m_model->getKind(index);
        if (kind == PDFAppEditContentStructureItemModel::ElementKind && elements.insert(m_model->getElement(index)).second)
        {
            ordered.push_back(m_model->getElement(index));
        }
        isArtifacts = isArtifacts || kind == PDFAppEditContentStructureItemModel::ArtifactsKind;
    }
    if (elements == m_syncedElements && isArtifacts == m_isSyncedArtifacts)
    {
        // The rows the tab selected from the context (its own echo), or no change
        return;
    }

    const PDFContentStructureElementId currentElement = m_model->getElement(current);
    auto it = std::find(ordered.begin(), ordered.end(), currentElement);
    if (it != ordered.end())
    {
        std::rotate(it, it + 1, ordered.end());
    }

    PDFAppEditContentStructureSelection selection;
    if (isArtifacts && (ordered.empty() || m_model->getKind(current) == PDFAppEditContentStructureItemModel::ArtifactsKind))
    {
        selection = PDFAppEditContentStructureSelection::createArtifacts();
        m_syncedElements.clear();
        m_isSyncedArtifacts = true;
    }
    else
    {
        selection = PDFAppEditContentStructureSelection::createElements(ordered);
        m_syncedElements = elements;
        m_isSyncedArtifacts = false;
    }

    // The last call: the slots of the context build the cards again and may close the tool
    m_context->setStructureSelection(selection);
}

void PDFAppEditContentStructureTab::onTreeClicked(const QModelIndex& index)
{
    if (!m_model || !m_context || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    // The row Not tagged selects its objects, an object row its object - the objects the user may change only
    const PDFContentContainerPointer container = m_model->getSnapshot().container;
    PDFAppEditContentSelection* selection = m_context->getSelection();
    if (!container || !selection)
    {
        return;
    }

    std::vector<PDFContentNodeReference> nodes;
    const int kind = m_model->getKind(index);
    if (kind == PDFAppEditContentStructureItemModel::NotTaggedKind)
    {
        for (const PDFContentNodeId& id : m_model->getNotTaggedObjects())
        {
            const PDFContentNodeReference node{ container->getKey(), id };
            if (m_context->isNodeChangeable(node))
            {
                nodes.push_back(node);
            }
        }
    }
    else if (kind == PDFAppEditContentStructureItemModel::ObjectKind)
    {
        const PDFContentNodeReference node{ container->getKey(), m_model->getObjectNode(index) };
        if (m_context->isNodeChangeable(node))
        {
            nodes.push_back(node);
        }
    }
    else
    {
        return;
    }

    // The last call: the slots of the selection may close the tool
    if (!nodes.empty())
    {
        selection->setNodes(nodes);
    }
}

void PDFAppEditContentStructureTab::onExpanded(const QModelIndex& index)
{
    if (!m_state || !m_model)
    {
        return;
    }

    // Only recorded (no application code): the state keeps the expanded rows across the rebuilds
    const int kind = m_model->getKind(index);
    if (kind == PDFAppEditContentStructureItemModel::ElementKind)
    {
        m_state->setElementExpanded(m_model->getElement(index), true);
    }
    else if (kind == PDFAppEditContentStructureItemModel::ArtifactsKind || kind == PDFAppEditContentStructureItemModel::NotTaggedKind)
    {
        m_state->setElementExpanded(kind == PDFAppEditContentStructureItemModel::ArtifactsKind ? PDFAppEditContentStructureTabState::ARTIFACTS_ROW
                                                                                               : PDFAppEditContentStructureTabState::NOT_TAGGED_ROW, true);
    }
}

void PDFAppEditContentStructureTab::onCollapsed(const QModelIndex& index)
{
    if (!m_state || !m_model || m_isSyncing)
    {
        return;
    }

    const int kind = m_model->getKind(index);
    if (kind == PDFAppEditContentStructureItemModel::ElementKind)
    {
        m_state->setElementExpanded(m_model->getElement(index), false);
    }
    else if (kind == PDFAppEditContentStructureItemModel::ArtifactsKind || kind == PDFAppEditContentStructureItemModel::NotTaggedKind)
    {
        m_state->setElementExpanded(kind == PDFAppEditContentStructureItemModel::ArtifactsKind ? PDFAppEditContentStructureTabState::ARTIFACTS_ROW
                                                                                               : PDFAppEditContentStructureTabState::NOT_TAGGED_ROW, false);
    }
}

void PDFAppEditContentStructureTab::onContextMenuRequested(const QPoint& position)
{
    if (!m_tree || !m_model || !m_context)
    {
        return;
    }

    // Read now, the state of the tool changed from the event loop (a signal of an item view)
    const QModelIndex index = m_tree->indexAt(position);
    if (m_model->getKind(index) != PDFAppEditContentStructureItemModel::ElementKind)
    {
        return;
    }
    m_contextMenuElement = m_model->getElement(index);
    m_contextMenuPosition = m_tree->viewport()->mapToGlobal(position);
    QMetaObject::invokeMethod(this, &PDFAppEditContentStructureTab::onContextMenuQueued, Qt::QueuedConnection);
}

void PDFAppEditContentStructureTab::onContextMenuQueued()
{
    const PDFContentStructureElementId element = std::exchange(m_contextMenuElement, PDFContentStructureElementId(-1));
    if (element <= 0 || !m_context || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    // The row of the menu is selected (unless it is one of the selected rows), then the menu - the last call
    const PDFAppEditContentStructureSelection& selection = m_context->getStructureSelection();
    const QPointer<PDFAppEditContentStructureTab> guard(this);
    if (!selection.isElements() || std::find(selection.elements.cbegin(), selection.elements.cend(), element) == selection.elements.cend())
    {
        m_context->setStructureSelection(PDFAppEditContentStructureSelection::createElements({ element }));
    }
    if (guard && m_context && !PDFDeferredDeletion::isRetired(this))
    {
        m_context->requestContextMenu(QLatin1String(PDFAppEditContentMenuIds::TAG_ROW), m_contextMenuPosition);
    }
}

void PDFAppEditContentStructureTab::onOptionsChanged(const QString& name)
{
    if (name == QLatin1String(PDFAppEditContentOptions::STRUCTURE_SCOPE) || name == QLatin1String(PDFAppEditContentOptions::SHOW_READING_ORDER))
    {
        updateTexts();
    }
}

void PDFAppEditContentStructureTab::onPageChipClicked()
{
    if (m_context)
    {
        m_context->getOptions()->setValue(QString::fromLatin1(PDFAppEditContentOptions::STRUCTURE_SCOPE), QStringLiteral("page"));
    }

    // A click on the checked chip unchecks it: the chips show the option again
    updateTexts();
}

void PDFAppEditContentStructureTab::onDocumentChipClicked()
{
    if (m_context)
    {
        m_context->getOptions()->setValue(QString::fromLatin1(PDFAppEditContentOptions::STRUCTURE_SCOPE), QStringLiteral("document"));
    }
    updateTexts();
}

void PDFAppEditContentStructureTab::onReadingOrderClicked()
{
    if (!m_context)
    {
        return;
    }

    // One state with View > Reading Order: the action of the reading order (from the event loop); without its entry
    // the option itself
    const QString name = QString::fromLatin1(PDFAppEditContentOptions::SHOW_READING_ORDER);
    if (!m_context->triggerAction(QLatin1String(PDFAppEditContentActionIds::VIEW_READING_ORDER)))
    {
        m_context->getOptions()->setValue(name, !m_context->getOptions()->getBool(name));
    }
    updateTexts();
}

void PDFAppEditContentStructureTab::onEmptyButtonClicked()
{
    // The first action of a document without a structure: New Tag of the type Document (from the event loop)
    if (m_context)
    {
        m_context->triggerAction(QLatin1String(PDFAppEditContentActionIds::TAG_NEW), QLatin1String(PDFAppEditContentTagCards::CHOICE_TYPE_PREFIX) + QStringLiteral("Document"));
    }
}

// ---------------------------------------------------------------------------------------------------------------------
//  The entries
// ---------------------------------------------------------------------------------------------------------------------

/// The entry of the service of the structure
class PDFAppEditContentStructureServiceEntry : public PDFAppEditContentServiceEntry
{
public:
    virtual QString getId() const override { return QLatin1String(PDFAppEditContentServiceIds::STRUCTURE); }

    virtual QObject* createService(PDFAppEditContentContext* context, QObject* parent) const override
    {
        return new PDFAppEditContentStructureTabService(context, parent);
    }
};

/// The entry of the tab Structure (zadani_gui.md 4.18)
class PDFAppEditContentStructureTabEntry : public PDFAppEditContentDescribedTabEntry
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppEditContentStructureTabEntry)

public:
    PDFAppEditContentStructureTabEntry() :
        PDFAppEditContentDescribedTabEntry({ .id = TAB_STRUCTURE, .order = 400, .translate = &PDFAppEditContentStructureTabEntry::tr,
                                             .title = QT_TR_NOOP("Structure"), .iconName = "structure-tag" })
    {
    }

    virtual QObject* createState(PDFAppEditContentContext* context, QObject* parent) const override
    {
        return new PDFAppEditContentStructureTabState(context, parent);
    }

    virtual QWidget* createPanel(PDFAppEditContentContext* context, QObject* state, QWidget* parent) const override
    {
        return new PDFAppEditContentStructureTab(context, qobject_cast<PDFAppEditContentStructureTabState*>(state), parent);
    }

    virtual bool isNodesDropTargetAt(const PDFAppEditContentContext* context, const QPoint& globalPosition) const override
    {
        return PDFAppEditContentStructureTab::isTreeAt(context, globalPosition);
    }

    virtual std::optional<PDFAppToolKeyGroup> getKeyGroup(const PDFAppEditContentContext* context) const override
    {
        PDFAppToolKeyGroup group = PDFAppEditContentStructureTab::getKeyGroup();
        const PDFAppEditContentOptions* options = context ? context->getOptions() : nullptr;
        const QString editingReason = PDFAppEditContentKeyboard::getEditingRefusalReason(context);
        if (!editingReason.isEmpty())
        {
            group.setUnavailable(editingReason);
        }
        else if (!options || options->getValue(QString::fromLatin1(PDFAppEditContentOptions::LEFT_TAB)).toString() != getId())
        {
            group.setUnavailable(PDFAppEditContentStructureTab::tr("Open the tab first"));
        }
        else if (!context->getStructureSelection().isElements())
        {
            group.setUnavailable(PDFAppEditContentStructureTab::tr("Select a tag first"));
        }
        return group;
    }
};

/// New Tag of the menu of a tag row (no frame; the decision of the coordinator, item 15) and the first action of the
/// empty state: the short list of the types of the menu Tag as, then More Types...
class PDFAppEditContentStructureNewTagEntry : public PDFAppEditContentDescribedActionEntry
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppEditContentStructureNewTagEntry)

public:
    using D = PDFAppEditContentActionDescriptor;

    PDFAppEditContentStructureNewTagEntry() :
        PDFAppEditContentDescribedActionEntry({ .id = PDFAppEditContentActionIds::TAG_NEW, .translate = &PDFAppEditContentStructureNewTagEntry::tr,
                                                .title = QT_TR_NOOP("New Tag"), .iconName = "structure-tag",
                                                .placements = { D::placement(PDFAppEditContentMenuIds::TAG_ROW, 100, 100) } })
    {
    }

    virtual bool isVisible(const PDFAppEditContentContext* context) const override
    {
        const PDFAppEditContentStructureTabService* service = PDFAppEditContentStructureTabService::find(context);
        return service && service->getModel();
    }

    virtual bool isEnabled(const PDFAppEditContentContext* context) const override
    {
        const PDFAppEditContentStructureTabService* service = PDFAppEditContentStructureTabService::find(context);
        const PDFContentStructureModelPointer model = service ? service->getModel() : nullptr;
        return context && context->isEditingAllowed() && model && model->isComplete();
    }

    virtual std::vector<PDFAppEditContentActionChoice> getChoices(const PDFAppEditContentContext* context) const override
    {
        Q_UNUSED(context);

        std::vector<PDFAppEditContentActionChoice> choices;
        for (const QByteArray& type : PDFContentStructureTypes::getMenuTypes())
        {
            PDFAppEditContentActionChoice choice;
            choice.id = QLatin1String(PDFAppEditContentTagCards::CHOICE_TYPE_PREFIX) + QString::fromLatin1(type);
            choice.title = PDFContentStructureTypes::getMenuText(type);
            choice.iconName = QStringLiteral("structure-tag");
            choices.push_back(std::move(choice));
        }

        PDFAppEditContentActionChoice more;
        more.id = QLatin1String(PDFAppEditContentTagCards::CHOICE_MORE);
        more.title = tr("More Types…");
        more.isSeparatorBefore = true;
        choices.push_back(std::move(more));
        return choices;
    }

    virtual void trigger(PDFAppEditContentContext* context) const override
    {
        // The action has choices: nothing without one
        Q_UNUSED(context);
    }

    virtual void triggerChoice(PDFAppEditContentContext* context, const QString& choiceId) const override
    {
        PDFAppEditContentStructureTabService* service = PDFAppEditContentStructureTabService::find(context);
        if (!service)
        {
            return;
        }

        const QString prefix = QLatin1String(PDFAppEditContentTagCards::CHOICE_TYPE_PREFIX);
        if (choiceId == QLatin1String(PDFAppEditContentTagCards::CHOICE_MORE))
        {
            service->showMoreTypesMenu(QCursor::pos());
        }
        else if (choiceId.startsWith(prefix))
        {
            // The last call: the command and the new selection may close the tool
            service->addTag(choiceId.mid(prefix.size()).toLatin1());
        }
    }
};

void PDFAppEditContentStructurePanel::registerParts(PDFAppEditContentRegistry* registry)
{
    registry->addService(std::make_unique<PDFAppEditContentStructureServiceEntry>());
    registry->addTab(std::make_unique<PDFAppEditContentStructureTabEntry>());
    registry->addAction(std::make_unique<PDFAppEditContentStructureNewTagEntry>());
}

QMimeData* PDFAppEditContentStructurePanel::createTagsMimeData(quint64 version, const std::vector<PDFContentStructureElementId>& elements)
{
    QByteArray bytes;
    QDataStream stream(&bytes, QIODevice::WriteOnly);
    stream << version << quint32(elements.size());
    for (const PDFContentStructureElementId element : elements)
    {
        stream << qint64(element);
    }

    QMimeData* data = new QMimeData();
    data->setData(QString::fromLatin1(TAGS_MIME_TYPE), bytes);
    return data;
}

bool PDFAppEditContentStructurePanel::decodeTagsMimeData(const QMimeData* data, quint64* version, std::vector<PDFContentStructureElementId>* elements)
{
    if (!data || !data->hasFormat(QString::fromLatin1(TAGS_MIME_TYPE)))
    {
        return false;
    }

    // The count is bounded by the bytes there are (a damaged or a foreign drag)
    const QByteArray bytes = data->data(QString::fromLatin1(TAGS_MIME_TYPE));
    QDataStream stream(bytes);
    quint32 count = 0;
    stream >> *version >> count;
    if (stream.status() != QDataStream::Ok || qsizetype(count) > bytes.size() / qsizetype(sizeof(qint64)))
    {
        return false;
    }

    elements->clear();
    for (quint32 i = 0; i < count; ++i)
    {
        qint64 element = 0;
        stream >> element;
        if (stream.status() != QDataStream::Ok)
        {
            return false;
        }
        elements->push_back(PDFContentStructureElementId(element));
    }
    return !elements->empty();
}

}   // namespace pdf

#include "moc_pdfappeditcontentpanels_structure.cpp"
