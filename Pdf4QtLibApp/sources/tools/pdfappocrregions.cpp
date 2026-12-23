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

#include "pdfappocrregions.h"
#include "pdfappleaveflow.h"
#include "pdfapplocale.h"
#include "pdfappocraccessiblewords.h"
#include "pdfappocrannouncer.h"
#include "pdfappocrfeatures.h"
#include "pdfappocrlanguagesmenu.h"
#include "pdfappocrpagemenu.h"
#include "pdfappocrpagesettings.h"
#include "pdfappocrregionmodes.h"
#include "pdfappocrregionpanel.h"
#include "pdfappocrviewmenu.h"
#include "pdfappocrwordmarks.h"
#include "pdfappocrworkspace.h"
#include "pdfapptoolhost.h"
#include "pdfdocument.h"
#include "pdfocrdocumentstate.h"
#include "pdfocrenvironment.h"
#include "pdfocrlanguages.h"
#include "pdfocrruntime.h"
#include "pdfocrsession.h"
#include "pdfpage.h"
#include "pdfpainterutils.h"
#include "pdfstylepainter.h"
#include "pdfthemecolors.h"
#include "pdfthemefonts.h"
#include "pdfthemeiconengine.h"

#include <QAccessible>
#include <QAction>
#include <QApplication>
#include <QDialog>
#include <QFontMetricsF>
#include <QKeyEvent>
#include <QMenu>
#include <QPainter>
#include <QPen>
#include <QPolygonF>
#include <QTimer>

#include <array>
#include <cmath>

namespace pdf
{

/// The pure functions of the regions of the canvas
class PDFAppOcrRegionsHelper
{
public:
    PDFAppOcrRegionsHelper() = delete;

    /// The properties of a menu item (the command and its target)
    static constexpr const char* COMMAND_PROPERTY = "ocrRegionsCommand";
    static constexpr const char* PAGE_PROPERTY = "ocrRegionsPage";
    static constexpr const char* REGION_PROPERTY = "ocrRegionsRegion";

    /// The fills of the regions over the page (the page shows through)
    static constexpr int REGION_FILL_ALPHA = 20;
    static constexpr int EXCLUDED_FILL_ALPHA = 30;
    static constexpr int OVERLAP_FILL_ALPHA = 50;

    /// The corners of a rectangle of the page space in the order of PDFOCRQuad: bottom-left, bottom-right, top-right,
    /// top-left (the y axis of the page grows upwards)
    static std::array<QPointF, 4> getCorners(const QRectF& rect)
    {
        const QRectF normalized = rect.normalized();
        return { QPointF(normalized.left(), normalized.top()), QPointF(normalized.right(), normalized.top()),
                 QPointF(normalized.right(), normalized.bottom()), QPointF(normalized.left(), normalized.bottom()) };
    }

    /// The translation limited so that the rectangle does not leave the bounds (a rectangle partly outside only moves
    /// towards the inside, one larger than the bounds does not move in that direction)
    static QPointF limitTranslation(const QRectF& rect, const QPointF& delta, const QRectF& bounds)
    {
        if (bounds.isEmpty())
        {
            return delta;
        }

        const QRectF box = rect.normalized();
        const qreal lowX = qMin<qreal>(bounds.left() - box.left(), 0.0);
        const qreal highX = qMax<qreal>(bounds.right() - box.right(), 0.0);
        const qreal lowY = qMin<qreal>(bounds.top() - box.top(), 0.0);
        const qreal highY = qMax<qreal>(bounds.bottom() - box.bottom(), 0.0);
        return QPointF(qBound(lowX, delta.x(), highX), qBound(lowY, delta.y(), highY));
    }

    /// The point inside of the bounds
    static QPointF limitPoint(const QPointF& point, const QRectF& bounds)
    {
        return bounds.isEmpty() ? point : QPointF(qBound(bounds.left(), point.x(), bounds.right()), qBound(bounds.top(), point.y(), bounds.bottom()));
    }

    /// A color of a token with an alpha
    static QColor getColor(PDFThemeColors::Color token, int alpha)
    {
        QColor color = PDFStylePainter::color(token);
        color.setAlpha(alpha);
        return color;
    }

    static QFont getCaptionFont() { return PDFThemeFonts::getFont(QFont::Medium, 11); }

    /// The area of a rectangle (the smaller region wins a hit)
    static qreal getArea(const QRectF& rect)
    {
        const QRectF normalized = rect.normalized();
        return normalized.width() * normalized.height();
    }
};

// -------------------------------------------------------------------------
// PDFAppOcrRegionTexts
// -------------------------------------------------------------------------

QString PDFAppOcrRegionTexts::getAddRegionText()
{
    return tr("Add region");
}

QString PDFAppOcrRegionTexts::getAddRegionDescription()
{
    return tr("Drag a rectangle of the area to recognize");
}

QString PDFAppOcrRegionTexts::getAddExcludedText()
{
    return tr("Add excluded region");
}

QString PDFAppOcrRegionTexts::getAddExcludedDescription()
{
    return tr("Drag a rectangle of an area that is not recognized");
}

QString PDFAppOcrRegionTexts::getFromBlocksText()
{
    return tr("Regions from blocks");
}

QString PDFAppOcrRegionTexts::getFromBlocksDescription()
{
    return tr("A region for every block of the recognized text");
}

QString PDFAppOcrRegionTexts::getPropertiesText()
{
    return tr("Region properties…");
}

QString PDFAppOcrRegionTexts::getPropertiesDescription()
{
    return tr("Name, type, reading order, languages and layout");
}

QString PDFAppOcrRegionTexts::getRemoveText()
{
    return tr("Remove region");
}

QString PDFAppOcrRegionTexts::getRemoveDescription()
{
    return tr("The Delete key removes it too");
}

QString PDFAppOcrRegionTexts::getSelectFirstText()
{
    return tr("Select a region first");
}

QString PDFAppOcrRegionTexts::getSelectedStatus(const QString& name)
{
    return tr("Region “%1” selected · drag to move, drag a corner to resize · Delete removes it").arg(name);
}

QString PDFAppOcrRegionTexts::getDrawHint(PDFOCRRegionType type)
{
    return type == PDFOCRRegionType::Exclude ? tr("Add excluded region: drag the rectangle of an area that is not recognized · Esc cancels")
                                             : tr("Add region: drag the rectangle of the area to recognize · Esc cancels");
}

QString PDFAppOcrRegionTexts::getDrawHelp(PDFOCRRegionType type)
{
    return type == PDFOCRRegionType::Exclude ? tr("Drag a rectangle around the area to leave out, or press an arrow key to draw it by the keyboard. Esc cancels.")
                                             : tr("Drag a rectangle around the area to recognize, or press an arrow key to draw it by the keyboard. Esc cancels.");
}

QString PDFAppOcrRegionTexts::getKeyboardFirstCornerHelp()
{
    return tr("Arrow keys move the first corner, with Shift or Ctrl faster. Enter sets it, Backspace goes back, Esc cancels.");
}

QString PDFAppOcrRegionTexts::getKeyboardOppositeCornerHelp()
{
    return tr("Arrow keys move the opposite corner, with Shift or Ctrl faster. Enter adds the region, Backspace goes back, Esc cancels.");
}

QString PDFAppOcrRegionTexts::getFirstCornerSetText()
{
    return tr("The first corner is set.");
}

QString PDFAppOcrRegionTexts::getBandTooSmallText()
{
    return tr("The rectangle is too small. Move the opposite corner further from the first one.");
}

QString PDFAppOcrRegionTexts::getCornerPlaceText(int percentFromLeft, int percentFromTop)
{
    return tr("%1 % from the left, %2 % from the top").arg(PDFAppLocale::formatNumber(percentFromLeft), PDFAppLocale::formatNumber(percentFromTop));
}

QString PDFAppOcrRegionTexts::getRegionAddedText()
{
    return tr("Region added");
}

QString PDFAppOcrRegionTexts::getNewRegionName(int number)
{
    return tr("Region %1").arg(PDFAppLocale::formatNumber(number));
}

QString PDFAppOcrRegionTexts::getDisplayName(const PDFOCRRegion& region)
{
    if (!region.name.isEmpty())
    {
        return region.name;
    }
    return region.type == PDFOCRRegionType::Exclude ? tr("Excluded region") : tr("Region");
}

QString PDFAppOcrRegionTexts::joinLanguageNames(const QStringList& names)
{
    // As the button of the toolbar says it ("Czech + English", "Czech + 2 more")
    return PDFAppOcrLanguagesPanel::getButtonText(names);
}

QString PDFAppOcrRegionTexts::getCaption(const PDFOCRRegion& region, const QStringList& languageNames)
{
    // Frame 23: "Excluded · Chart"
    if (region.type == PDFOCRRegionType::Exclude)
    {
        return region.name.isEmpty() ? tr("Excluded") : tr("Excluded · %1").arg(region.name);
    }

    // Frame 45: "Paragraph · German" - own languages (an own layout or rotation is in the dialog and the description;
    // the mark " *" of the frames 24 - 28 is the selection's, painted by paintRegions - C-2)
    QString caption = getDisplayName(region);
    if (!region.configuration.languages.isEmpty() && !languageNames.isEmpty())
    {
        caption = tr("%1 · %2").arg(caption, joinLanguageNames(languageNames));
    }
    return caption;
}

QString PDFAppOcrRegionTexts::getSelectedCaption(const QString& caption)
{
    // Frames 24 - 28: "Text block *" on the selected region
    return tr("%1 *").arg(caption);
}

QString PDFAppOcrRegionTexts::getDialogClosedText(const QString& reason)
{
    return tr("The region dialog was closed without a change: %1").arg(reason);
}

QString PDFAppOcrRegionTexts::getDescription(const PDFOCRRegion& region, const QStringList& languageNames)
{
    if (region.type == PDFOCRRegionType::Exclude)
    {
        return tr("Leave out");
    }

    QStringList parts;
    parts << tr("Recognize text");
    if (region.configuration.isEmpty())
    {
        parts << tr("common settings");
    }
    if (!region.configuration.languages.isEmpty())
    {
        parts << joinLanguageNames(languageNames);
    }
    if (region.configuration.segmentation != -1)
    {
        parts << getLayoutTitle(PDFOCRLayout(region.configuration.segmentation));
    }
    if (region.configuration.rotation != -1)
    {
        parts << tr("%1°").arg(PDFAppLocale::formatNumber(region.configuration.rotation));
    }
    return parts.join(QStringLiteral(", "));
}

QString PDFAppOcrRegionTexts::getLayoutTitle(PDFOCRLayout layout)
{
    // The names of frame 28 are the names of the layouts of the engine
    return PDFOCRConfiguration::getLayoutName(layout);
}

// -------------------------------------------------------------------------
// PDFAppOcrRegionHitProvider
// -------------------------------------------------------------------------

PDFAppOcrRegionHitProvider::PDFAppOcrRegionHitProvider(PDFAppOcrCanvasRegions* regions) :
    m_regions(regions),
    m_arbiter(regions ? regions->getArbiter() : nullptr)
{

}

PDFAppOcrRegionHitProvider::~PDFAppOcrRegionHitProvider()
{
    // The rule of the two sides: the arbiter forgets the provider while it is there
    if (PDFAppOcrCanvasArbiter* arbiter = m_arbiter.data())
    {
        arbiter->removeHitProvider(this);
    }
}

PDFAppOcrCanvasHit PDFAppOcrRegionHitProvider::hitTest(PDFInteger pageIndex, const QPointF& pagePoint) const
{
    return hitTestNear(pageIndex, pagePoint, 0.0);
}

PDFAppOcrCanvasHit PDFAppOcrRegionHitProvider::hitTestNear(PDFInteger pageIndex, const QPointF& pagePoint, qreal tolerance) const
{
    return m_regions->hitRegion(pageIndex, pagePoint, tolerance);
}

void PDFAppOcrRegionHitProvider::pointerPressed(const PDFAppOcrCanvasHit& hit)
{
    Q_UNUSED(hit);
}

bool PDFAppOcrRegionHitProvider::pressObject(const PDFAppOcrCanvasHit& hit, const PDFAppOcrCanvasPointer& pointer)
{
    if (hit.kind != PDFAppOcrHitKind::Region || PDFDeferredDeletion::isRetired(m_regions))
    {
        return false;
    }

    // A double click on the selected region opens its dialog (from the event loop)
    const PDFAppOcrRegionSelection& selection = m_regions->getSelectedRegion();
    if (pointer.isDoubleClick && selection.pageIndex == hit.pageIndex && selection.regionId == hit.id)
    {
        m_regions->queueCommand(PDFAppOcrCanvasRegions::Command::Properties, PDFAppOcrMenuTarget{ hit.pageIndex, 0, 0, hit.id });
        return true;
    }

    // A click selects the region; the press drags it (a move, written at the release)
    QPointer<PDFAppOcrCanvasRegions> regions(m_regions);
    if (!m_regions->selectRegion(hit.pageIndex, hit.id) || !regions)
    {
        return false;
    }
    regions->beginDrag(pointer, -1);
    return true;
}

void PDFAppOcrRegionHitProvider::moveObject(const PDFAppOcrCanvasPointer& pointer)
{
    m_regions->dragTo(pointer);
}

void PDFAppOcrRegionHitProvider::releaseObject(const PDFAppOcrCanvasPointer& pointer)
{
    m_regions->finishDrag(pointer);
}

void PDFAppOcrRegionHitProvider::cancelPointer()
{
    m_regions->cancelDrag();
}

bool PDFAppOcrRegionHitProvider::isKeyWanted(const QKeyEvent* event) const
{
    return PDFAppOcrCanvasRegions::getWalkStep(event) != 0 && m_regions->canWalkRegions();
}

bool PDFAppOcrRegionHitProvider::keyPress(QKeyEvent* event)
{
    if (!isKeyWanted(event) || PDFDeferredDeletion::isRetired(m_regions))
    {
        return false;
    }

    // The last call: the next region is selected from the event loop
    m_regions->walkRegions(PDFAppOcrCanvasRegions::getWalkStep(event));
    return true;
}

// -------------------------------------------------------------------------
// PDFAppOcrCanvasRegions
// -------------------------------------------------------------------------

PDFAppOcrCanvasRegions::PDFAppOcrCanvasRegions(PDFAppOcrCanvasPart* canvas, PDFAppOcrWorkspace* workspace) :
    BaseClass(canvas),
    PDFRetirable(this),
    m_canvas(canvas),
    m_workspace(workspace)
{
    setObjectName(QStringLiteral("ocrCanvasRegions"));

    if (workspace && !workspace->isShutDown())
    {
        m_arbiter = workspace->getArbiter();
        m_state = workspace->getState();
        m_options = PDFAppOcrViewOptions::get(workspace);
    }

    // The provider and the modes (they hold the arbiter themselves)
    m_regionProvider = std::make_unique<PDFAppOcrRegionHitProvider>(this);
    m_drawMode = std::make_unique<PDFAppOcrRegionDrawMode>(this);
    m_selectMode = std::make_unique<PDFAppOcrRegionSelectMode>(this);

    // The place of a corner moved by the keyboard waits for the end of the moves
    m_cornerTimer = new QTimer(this);
    m_cornerTimer->setObjectName(QStringLiteral("ocrRegionCornerTimer"));
    m_cornerTimer->setSingleShot(true);
    m_cornerTimer->setInterval(PDFAppOcrRegionDrawMode::KEYBOARD_ANNOUNCE_DELAY);
    connect(m_cornerTimer, &QTimer::timeout, this, &PDFAppOcrCanvasRegions::onCornerTimer);
    if (PDFAppOcrCanvasArbiter* arbiter = m_arbiter.data())
    {
        arbiter->setHitProvider(PDFAppOcrHitKind::Region, m_regionProvider.get());
        PDFDeferredDeletion::connect(arbiter, &PDFAppOcrCanvasArbiter::activeModeChanged, this, &PDFAppOcrCanvasRegions::onActiveModeChanged);
    }

    // The workspace, the state, the options and the runtime are outside of the subtree
    if (workspace)
    {
        PDFDeferredDeletion::connect(workspace, &PDFAppOcrWorkspace::currentPageChanged, this, &PDFAppOcrCanvasRegions::onCurrentPageChanged);
        if (PDFOCRRuntime* runtime = workspace->getRuntime())
        {
            PDFDeferredDeletion::connect(runtime, &PDFOCRRuntime::modelsRefreshed, this, &PDFAppOcrCanvasRegions::onModelsRefreshed);
        }
    }
    if (PDFOCRDocumentState* state = m_state.data())
    {
        PDFDeferredDeletion::connect(state, &PDFOCRDocumentState::revisionChanged, this, &PDFAppOcrCanvasRegions::onRevisionChanged);
        PDFDeferredDeletion::connect(state, &PDFOCRDocumentState::pageChanged, this, &PDFAppOcrCanvasRegions::onStatePageChanged);
        PDFDeferredDeletion::connect(state, &PDFOCRDocumentState::pagesChanged, this, &PDFAppOcrCanvasRegions::onStatePagesChanged);
    }
    if (PDFAppOcrViewOptions* options = m_options.data())
    {
        PDFDeferredDeletion::connect(options, &PDFAppOcrViewOptions::changed, this, &PDFAppOcrCanvasRegions::onOptionsChanged);
    }
}

PDFAppOcrCanvasRegions::~PDFAppOcrCanvasRegions()
{
    // The modes and the provider leave the arbiter in their destructors (the rule of the two sides)
    m_selectMode.reset();
    m_drawMode.reset();
    m_regionProvider.reset();
}

void PDFAppOcrCanvasRegions::registerPart()
{
    // Stage O4, package REGIONS: a regions part for each canvas, the panel of the button Regions, the menu of a region
    PDFAppOcrContributions::addTool(std::make_shared<PDFAppOcrRegionsContribution>());
    PDFAppOcrContributions::addToolbar(std::make_shared<PDFAppOcrRegionsToolbarContribution>());
    PDFAppOcrContributions::addMenu(PDFAppOcrMenuPoint::Region, std::make_shared<PDFAppOcrRegionMenuItems>());
}

PDFAppOcrCanvasRegions* PDFAppOcrCanvasRegions::get(PDFAppOcrWorkspace* workspace)
{
    // The region provider of the arbiter is the one of the regions part of the canvas
    const PDFAppOcrCanvasArbiter* arbiter = workspace && !workspace->isShutDown() ? workspace->getArbiter() : nullptr;
    const PDFAppOcrRegionHitProvider* provider = arbiter ? dynamic_cast<const PDFAppOcrRegionHitProvider*>(arbiter->getHitProvider(PDFAppOcrHitKind::Region)) : nullptr;
    PDFAppOcrCanvasRegions* regions = provider ? provider->getRegions() : nullptr;
    return regions && !PDFDeferredDeletion::isRetired(regions) ? regions : nullptr;
}

PDFAppOcrCanvasPart* PDFAppOcrCanvasRegions::getCanvas() const
{
    return m_canvas.data();
}

PDFAppOcrWorkspace* PDFAppOcrCanvasRegions::getWorkspace() const
{
    PDFAppOcrWorkspace* workspace = m_workspace.data();
    return workspace && !workspace->isShutDown() ? workspace : nullptr;
}

PDFAppOcrCanvasArbiter* PDFAppOcrCanvasRegions::getArbiter() const
{
    return getWorkspace() ? m_arbiter.data() : nullptr;
}

PDFOCRDocumentState* PDFAppOcrCanvasRegions::getState() const
{
    return getWorkspace() ? m_state.data() : nullptr;
}

bool PDFAppOcrCanvasRegions::isShown() const
{
    const PDFAppOcrViewOptions* options = m_options.data();
    return !options || options->isShowRegions();
}

bool PDFAppOcrCanvasRegions::isShownPage(PDFInteger pageIndex) const
{
    const PDFAppOcrCanvasPart* canvas = m_canvas.data();
    return canvas && pageIndex >= 0 && canvas->getShownPage() == pageIndex;
}

const PDFOCRPageResult* PDFAppOcrCanvasRegions::getShownRecord() const
{
    const PDFOCRDocumentState* state = getState();
    const PDFAppOcrCanvasPart* canvas = m_canvas.data();
    const PDFInteger pageIndex = canvas ? canvas->getShownPage() : -1;
    if (!state || pageIndex < 0 || !isShown() || PDFDeferredDeletion::isRetired(this))
    {
        return nullptr;
    }

    // The regions belong to the record: shown while it matches this content of the page
    const PDFOCRPageResult* record = state->getSession()->getPage(pageIndex);
    if (!record || record->regions.empty() || state->getResultMatch(pageIndex) != PDFOCRDocumentState::ResultMatch::Matching)
    {
        return nullptr;
    }
    return record;
}

const PDFOCRRegion* PDFAppOcrCanvasRegions::getShownRegion(int regionId) const
{
    const PDFOCRPageResult* record = getShownRecord();
    return record && regionId > 0 ? record->findRegion(regionId) : nullptr;
}

QRectF PDFAppOcrCanvasRegions::getPageBounds(PDFInteger pageIndex) const
{
    const PDFOCRDocumentState* state = getState();
    const PDFOCRRevisionEnvironment* environment = state ? state->getEnvironment().get() : nullptr;
    const PDFDocument* document = environment ? environment->getDocument() : nullptr;
    const PDFPage* page = document && pageIndex >= 0 ? document->getCatalog()->getPage(size_t(pageIndex)) : nullptr;
    return page ? page->getCropBox().normalized() : QRectF();
}

PDFAppOcrCanvasHit PDFAppOcrCanvasRegions::hitRegion(PDFInteger pageIndex, const QPointF& pagePoint, qreal tolerance) const
{
    PDFAppOcrCanvasHit hit;
    hit.pageIndex = pageIndex;
    const PDFOCRPageResult* record = isShownPage(pageIndex) ? getShownRecord() : nullptr;
    if (!record)
    {
        return hit;
    }

    // Linear in the regions of the page: of the regions containing the point the smallest one (an inner region of an
    // outer one), of equal ones the later one (drawn on top)
    const qreal grow = qMax<qreal>(0.0, std::isfinite(tolerance) ? tolerance : 0.0);
    qreal bestArea = 0.0;
    for (const PDFOCRRegion& region : record->regions)
    {
        const QRectF rect = region.rect.normalized().adjusted(-grow, -grow, grow, grow);
        if (!rect.contains(pagePoint))
        {
            continue;
        }

        const qreal area = PDFAppOcrRegionsHelper::getArea(region.rect);
        if (hit.kind == PDFAppOcrHitKind::None || area <= bestArea)
        {
            hit.kind = PDFAppOcrHitKind::Region;
            hit.id = region.id;
            bestArea = area;
        }
    }
    return hit;
}

int PDFAppOcrCanvasRegions::hitHandle(const PDFAppOcrCanvasPointer& pointer) const
{
    if (!m_selection.isValid() || pointer.pageIndex != m_selection.pageIndex)
    {
        return -1;
    }

    const PDFOCRRegion* region = getShownRegion(m_selection.regionId);
    if (!region)
    {
        return -1;
    }

    // The handles are squares of the view around the corners (the transform of the pane of the pointer)
    const qreal reach = HANDLE_SIZE * 0.5 + PDFAppOcrCanvasPart::HIT_TOLERANCE;
    const std::array<QPointF, 4> corners = PDFAppOcrRegionsHelper::getCorners(region->rect);
    for (int corner = 0; corner < 4; ++corner)
    {
        const QPointF viewCorner = pointer.pageToView.map(corners[size_t(corner)]);
        if (std::abs(viewCorner.x() - pointer.viewPoint.x()) <= reach && std::abs(viewCorner.y() - pointer.viewPoint.y()) <= reach)
        {
            return corner;
        }
    }
    return -1;
}

bool PDFAppOcrCanvasRegions::selectRegion(PDFInteger pageIndex, int regionId)
{
    PDFAppOcrCanvasArbiter* arbiter = getArbiter();
    if (!arbiter || PDFDeferredDeletion::isRetired(this) || !isShownPage(pageIndex) || !getShownRegion(regionId))
    {
        return false;
    }

    // The selection is the mode of the selection: it becomes the active mode (another mode ends)
    const PDFAppOcrRegionSelection selection{ pageIndex, regionId };
    const bool isChanged = !(m_selection == selection);
    m_selection = selection;
    cancelDrag();

    QPointer<PDFAppOcrCanvasRegions> self(this);
    if (arbiter->getActiveMode() != m_selectMode.get())
    {
        arbiter->setActiveMode(m_selectMode.get());
        if (!self)
        {
            return false;
        }
    }
    if (arbiter->getActiveMode() != m_selectMode.get() || !(m_selection == selection))
    {
        return false;
    }

    if (PDFAppOcrCanvasPart* canvas = m_canvas.data(); canvas && canvas->getCanvasView())
    {
        canvas->getCanvasView()->update();
    }
    if (isChanged)
    {
        setSelection(selection);
    }
    return self && m_selection == selection;
}

void PDFAppOcrCanvasRegions::clearSelection()
{
    if (!m_selection.isValid())
    {
        return;
    }

    m_selection = PDFAppOcrRegionSelection();
    cancelDrag();

    // The mode of the selection ends (its slot of activeModeChanged finds no selection any more)
    QPointer<PDFAppOcrCanvasRegions> self(this);
    if (PDFAppOcrCanvasArbiter* arbiter = getArbiter(); arbiter && arbiter->getActiveMode() == m_selectMode.get())
    {
        arbiter->setActiveMode(nullptr);
    }
    if (self)
    {
        setSelection(PDFAppOcrRegionSelection());
    }
}

void PDFAppOcrCanvasRegions::setSelection(const PDFAppOcrRegionSelection& selection)
{
    m_selection = selection;
    if (PDFAppOcrCanvasPart* canvas = m_canvas.data())
    {
        if (canvas->getCanvasView())
        {
            canvas->getCanvasView()->update();
        }

        // The screen reader hears of the selected region from the event loop
        if (PDFAppOcrAccessibleWords* accessible = canvas->getAccessibleWords())
        {
            accessible->regionSelectionChanged();
        }
    }

    // The last call
    if (!PDFDeferredDeletion::isRetired(this))
    {
        Q_EMIT selectedRegionChanged();
    }
}

QString PDFAppOcrCanvasRegions::getStatusText() const
{
    const PDFOCRRegion* region = m_selection.isValid() ? getShownRegion(m_selection.regionId) : nullptr;
    return region ? PDFAppOcrRegionTexts::getSelectedStatus(PDFAppOcrRegionTexts::getDisplayName(*region)) : QString();
}

int PDFAppOcrCanvasRegions::getWalkStep(const QKeyEvent* event)
{
    // R and Shift+R; the keypad does not matter, any other modifier is a shortcut of the application
    if (!event || event->key() != Qt::Key_R)
    {
        return 0;
    }

    const Qt::KeyboardModifiers modifiers = event->modifiers() & ~Qt::KeypadModifier;
    if (modifiers == Qt::NoModifier)
    {
        return 1;
    }
    return modifiers == Qt::ShiftModifier ? -1 : 0;
}

bool PDFAppOcrCanvasRegions::canWalkRegions() const
{
    // No other mode is active (Add region, Edit box, the corners keep their keys); the selection of a region may be
    const PDFAppOcrCanvasArbiter* arbiter = getArbiter();
    const PDFAppOcrCanvasPart* canvas = m_canvas.data();
    if (!arbiter || !canvas || PDFDeferredDeletion::isRetired(this) || arbiter->hasPointerGrab())
    {
        return false;
    }

    const PDFAppOcrCanvasMode* mode = arbiter->getActiveMode();
    return (!mode || mode == m_selectMode.get()) && canvas->getRegionObjectCount() > 0;
}

void PDFAppOcrCanvasRegions::walkRegions(int step)
{
    const PDFAppOcrCanvasPart* canvas = m_canvas.data();
    if (step == 0 || !canWalkRegions() || !canvas)
    {
        return;
    }

    // The reading order of the canvas (its accessible regions); one walk over the regions of the page
    const int count = canvas->getRegionObjectCount();
    int current = -1;
    if (m_selection.isValid() && isShownPage(m_selection.pageIndex))
    {
        for (int i = 0; i < count; ++i)
        {
            if (canvas->getRegionId(i) == m_selection.regionId)
            {
                current = i;
                break;
            }
        }
    }

    int next = 0;
    if (current < 0)
    {
        next = step > 0 ? 0 : count - 1;
    }
    else
    {
        next = ((current + step) % count + count) % count;
    }
    requestSelection(canvas->getShownPage(), canvas->getRegionId(next));
}

void PDFAppOcrCanvasRegions::requestSelection(PDFInteger pageIndex, int regionId)
{
    if (pageIndex < 0 || regionId <= 0 || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    // From the event loop (the same queue as a drawn region)
    m_pendingSelection = PDFAppOcrRegionSelection{ pageIndex, regionId };
    if (!m_isSelectionQueued)
    {
        m_isSelectionQueued = true;
        QMetaObject::invokeMethod(this, &PDFAppOcrCanvasRegions::onSelectionQueued, Qt::QueuedConnection);
    }
}

PDFOCRPartOutcome PDFAppOcrCanvasRegions::startDrawing(PDFOCRRegionType type)
{
    PDFAppOcrCanvasArbiter* arbiter = getArbiter();
    PDFOCRDocumentState* state = getState();
    const PDFAppOcrCanvasPart* canvas = m_canvas.data();
    const PDFInteger pageIndex = canvas ? canvas->getShownPage() : -1;
    if (!arbiter || !state || PDFDeferredDeletion::isRetired(this))
    {
        return PDFOCRPartOutcome::refused(PDFOCRRegionEdits::getRefusalText(PDFOCRPageEditRefusal::NoRevision, pageIndex));
    }

    // The guard of the regions BEFORE the mode starts: a refusal is shown, nothing starts
    const PDFOCRPartOutcome guard = PDFOCRRegionEdits(state).getRegionEditGuard(pageIndex);
    if (!guard.isDone())
    {
        showRefusal(guard.reason);
        return guard;
    }

    // The new region is drawn and selected among the shown regions
    QPointer<PDFAppOcrCanvasRegions> self(this);
    if (PDFAppOcrViewOptions* options = m_options.data(); options && !options->isShowRegions())
    {
        options->setShowRegions(true);
        if (!self)
        {
            return PDFOCRPartOutcome::refused(QString());
        }
    }

    m_drawMode->setTarget(pageIndex, type);
    arbiter->setActiveMode(m_drawMode.get());
    if (!self || arbiter->getActiveMode() != m_drawMode.get())
    {
        return PDFOCRPartOutcome::refused(PDFOCRRegionEdits::getRefusalText(PDFOCRPageEditRefusal::NoPage, pageIndex));
    }
    return PDFOCRPartOutcome::done();
}

PDFOCRPartOutcome PDFAppOcrCanvasRegions::checkDrawnRect(PDFInteger pageIndex, const QRectF& pageRect) const
{
    PDFOCRDocumentState* state = getState();
    if (!state)
    {
        return PDFOCRPartOutcome::refused(PDFOCRRegionEdits::getRefusalText(PDFOCRPageEditRefusal::NoRevision, pageIndex));
    }

    PDFOCRRegion region;
    region.rect = pageRect.normalized();
    return PDFOCRRegionEdits(state).checkRegion(pageIndex, region, nullptr);
}

PDFOCRPartOutcome PDFAppOcrCanvasRegions::checkEditedRegion(PDFInteger pageIndex, const PDFOCRRegion& region) const
{
    PDFOCRDocumentState* state = getState();
    if (!state || PDFDeferredDeletion::isRetired(this))
    {
        return PDFOCRPartOutcome::refused(PDFOCRRegionEdits::getRefusalText(PDFOCRPageEditRefusal::NoRevision, pageIndex));
    }

    // The guard, the region still there, then the rule of a region
    const PDFOCRRegionEdits edits(state);
    const PDFOCRPartOutcome guard = edits.getRegionEditGuard(pageIndex);
    if (!guard.isDone())
    {
        return guard;
    }

    const PDFOCRPageResult* record = state->getSession()->getPage(pageIndex);
    if (!record || !record->findRegion(region.id))
    {
        return PDFOCRPartOutcome::refused(PDFOCRRegionEdits::getNoRegionText());
    }
    return edits.checkRegion(pageIndex, region, nullptr);
}

PDFOCRPartOutcome PDFAppOcrCanvasRegions::finishDrawing(PDFInteger pageIndex, PDFOCRRegionType type, const QRectF& pageRect)
{
    PDFOCRDocumentState* state = getState();
    if (!state || PDFDeferredDeletion::isRetired(this))
    {
        return PDFOCRPartOutcome::refused(PDFOCRRegionEdits::getRefusalText(PDFOCRPageEditRefusal::NoRevision, pageIndex));
    }

    // The name after the regions of the page; ONE undo step (the guard and the check are PDFOCRRegionEdits')
    const PDFOCRPageResult* record = state->getSession()->getPage(pageIndex);
    PDFOCRRegion region;
    region.type = type;
    region.rect = pageRect.normalized();
    region.name = PDFAppOcrRegionTexts::getNewRegionName(int(record ? record->regions.size() : 0) + 1);

    int regionId = 0;
    QPointer<PDFAppOcrCanvasRegions> self(this);
    const PDFOCRPartOutcome outcome = PDFOCRRegionEdits(state).addRegion(pageIndex, region, &regionId);
    if (!self)
    {
        return outcome;
    }
    if (!outcome.isDone())
    {
        showRefusal(outcome.reason);
        return outcome;
    }

    // The new region is selected from the event loop (a mode never starts another one)
    requestSelection(pageIndex, regionId);
    return outcome;
}

bool PDFAppOcrCanvasRegions::beginDrag(const PDFAppOcrCanvasPointer& pointer, int corner)
{
    const PDFOCRRegion* region = m_selection.isValid() && pointer.pageIndex == m_selection.pageIndex ? getShownRegion(m_selection.regionId) : nullptr;
    if (!region || corner < -1 || corner > 3 || PDFDeferredDeletion::isRetired(this))
    {
        return false;
    }

    Drag drag;
    drag.region = m_selection;
    drag.startRect = region->rect.normalized();
    drag.rect = drag.startRect;
    drag.pressPoint = pointer.pagePoint;
    drag.pressViewPoint = pointer.viewPoint;
    drag.corner = corner;
    m_drag = drag;
    return true;
}

std::optional<QRectF> PDFAppOcrCanvasRegions::getDragRect() const
{
    return m_drag ? std::optional<QRectF>(m_drag->rect) : std::nullopt;
}

void PDFAppOcrCanvasRegions::dragTo(const PDFAppOcrCanvasPointer& pointer)
{
    if (!m_drag || pointer.pageIndex != m_drag->region.pageIndex)
    {
        return;
    }

    // A move stops at the edge of the page; a corner is held inside of the page, the opposite one stays
    const QRectF bounds = getPageBounds(m_drag->region.pageIndex);
    const QRectF oldRect = m_drag->rect;
    if (m_drag->corner < 0)
    {
        const QPointF delta = PDFAppOcrRegionsHelper::limitTranslation(m_drag->startRect, pointer.pagePoint - m_drag->pressPoint, bounds);
        m_drag->rect = m_drag->startRect.translated(delta);
    }
    else
    {
        const std::array<QPointF, 4> corners = PDFAppOcrRegionsHelper::getCorners(m_drag->startRect);
        const QPointF opposite = corners[size_t((m_drag->corner + 2) % 4)];
        m_drag->rect = QRectF(opposite, PDFAppOcrRegionsHelper::limitPoint(pointer.pagePoint, bounds)).normalized();
    }

    // Only what the drag changes is painted again (R12b-13): the old and the new rectangle in every pane
    updateDragArea(oldRect, m_drag->rect);
}

void PDFAppOcrCanvasRegions::updateDragArea(const QRectF& oldRect, const QRectF& newRect)
{
    PDFAppOcrCanvasPart* canvas = m_canvas.data();
    QWidget* view = canvas ? canvas->getCanvasView() : nullptr;
    if (!view || oldRect == newRect)
    {
        return;
    }

    // The outline with its handles, the caption chip above it (elided to the region, but at least "…" and the mark
    // of the selection wide - at either side for a right-to-left layout)
    const QFontMetricsF metrics(PDFAppOcrRegionsHelper::getCaptionFont());
    const qreal side = HANDLE_SIZE + 2 * CAPTION_PADDING + metrics.horizontalAdvance(QString(QChar(0x2026))) + metrics.horizontalAdvance(PDFAppOcrRegionTexts::getSelectedCaption(QString()));
    const qreal top = CAPTION_HEIGHT + HANDLE_SIZE;
    QRectF area;
    for (const PDFAppOcrCanvasPart::ImageKind kind : canvas->getShownKinds())
    {
        if (const std::optional<QTransform> pageToView = canvas->getPageToView(kind))
        {
            area = area.united(pageToView->mapRect(oldRect.normalized())).united(pageToView->mapRect(newRect.normalized()));
        }
    }
    if (area.isEmpty())
    {
        view->update();
        m_lastDragUpdate = view->rect();
        return;
    }

    m_lastDragUpdate = area.adjusted(-side, -top - 1.0, side, HANDLE_SIZE + 1.0).toAlignedRect();
    view->update(m_lastDragUpdate);
}

void PDFAppOcrCanvasRegions::finishDrag(const PDFAppOcrCanvasPointer& pointer)
{
    if (!m_drag)
    {
        return;
    }

    // The rectangle of the release; the drag ends before the write (the write runs the slots of the state)
    dragTo(pointer);
    const Drag drag = *m_drag;
    m_drag.reset();
    if (PDFAppOcrCanvasPart* canvas = m_canvas.data(); canvas && canvas->getCanvasView())
    {
        canvas->getCanvasView()->update();
    }

    // A release within the drag distance moved nothing; a rectangle back at its start writes nothing either
    const bool isMoved = (pointer.viewPoint - drag.pressViewPoint).manhattanLength() >= QApplication::startDragDistance();
    PDFOCRDocumentState* state = getState();
    const PDFOCRRegion* region = getShownRegion(drag.region.regionId);
    if (!isMoved || !state || pointer.pageIndex != drag.region.pageIndex || !region || drag.rect == drag.startRect)
    {
        return;
    }

    PDFOCRRegion changed = *region;
    changed.rect = drag.rect;
    QPointer<PDFAppOcrCanvasRegions> self(this);
    const PDFOCRPartOutcome outcome = PDFOCRRegionEdits(state).changeRegion(drag.region.pageIndex, changed);
    if (!self)
    {
        return;
    }
    if (outcome.isDone())
    {
        ++m_dragWriteCount;
    }
    else
    {
        // The last call
        showRefusal(outcome.reason);
    }
}

void PDFAppOcrCanvasRegions::cancelDrag()
{
    if (!m_drag)
    {
        return;
    }

    m_drag.reset();
    if (PDFAppOcrCanvasPart* canvas = m_canvas.data(); canvas && canvas->getCanvasView())
    {
        canvas->getCanvasView()->update();
    }
}

void PDFAppOcrCanvasRegions::endMode()
{
    PDFAppOcrCanvasArbiter* arbiter = getArbiter();
    const PDFAppOcrCanvasMode* mode = arbiter ? arbiter->getActiveMode() : nullptr;
    if (mode && (mode == m_drawMode.get() || mode == m_selectMode.get()))
    {
        // The last call: the arbiter tells the GUI (the status) that the mode ended
        arbiter->setActiveMode(nullptr);
    }
}

PDFOCRPartOutcome PDFAppOcrCanvasRegions::getCommandGuard(Command command, const PDFAppOcrMenuTarget& target) const
{
    PDFOCRDocumentState* state = getState();
    if (!state || target.pageIndex < 0)
    {
        return PDFOCRPartOutcome::refused(PDFOCRRegionEdits::getRefusalText(state ? PDFOCRPageEditRefusal::NoPage : PDFOCRPageEditRefusal::NoRevision, target.pageIndex));
    }

    const PDFOCRRegionEdits edits(state);
    switch (command)
    {
        case Command::AddRegion:
        case Command::AddExcluded:
            return edits.getRegionEditGuard(target.pageIndex);

        case Command::FromBlocks:
            return edits.getRegionsFromBlocksGuard(target.pageIndex);

        case Command::Properties:
        case Command::Remove:
        {
            // The region of the target, else the selected one of its page
            const int regionId = target.regionId > 0 ? target.regionId : (m_selection.pageIndex == target.pageIndex ? m_selection.regionId : 0);
            if (regionId <= 0)
            {
                return PDFOCRPartOutcome::refused(PDFAppOcrRegionTexts::getSelectFirstText());
            }

            const PDFOCRPartOutcome guard = edits.getRegionEditGuard(target.pageIndex);
            if (!guard.isDone())
            {
                return guard;
            }

            const PDFOCRPageResult* record = state->getSession()->getPage(target.pageIndex);
            return record && record->findRegion(regionId) ? PDFOCRPartOutcome::done() : PDFOCRPartOutcome::refused(PDFOCRRegionEdits::getNoRegionText());
        }

        case Command::None:
            break;
    }
    return PDFOCRPartOutcome::refused(QString());
}

PDFAppOcrMenuTarget PDFAppOcrCanvasRegions::getPanelTarget() const
{
    PDFAppOcrMenuTarget target;
    const PDFAppOcrCanvasPart* canvas = m_canvas.data();
    target.pageIndex = canvas ? canvas->getShownPage() : -1;
    target.regionId = m_selection.pageIndex == target.pageIndex ? m_selection.regionId : 0;
    return target;
}

PDFOCRPartOutcome PDFAppOcrCanvasRegions::executeCommand(Command command, const PDFAppOcrMenuTarget& target)
{
    if (PDFDeferredDeletion::isRetired(this))
    {
        return PDFOCRPartOutcome::refused(QString());
    }

    // The guard first: a refusal is shown with its reason
    const PDFOCRPartOutcome guard = getCommandGuard(command, target);
    if (!guard.isDone())
    {
        showRefusal(guard.reason);
        return guard;
    }

    PDFOCRDocumentState* state = getState();
    const int regionId = target.regionId > 0 ? target.regionId : m_selection.regionId;
    switch (command)
    {
        case Command::AddRegion:
        case Command::AddExcluded:
        {
            // The drawing is on the page of the target, which the canvas shows
            QPointer<PDFAppOcrCanvasRegions> self(this);
            PDFAppOcrWorkspace* workspace = getWorkspace();
            if (workspace && workspace->getCurrentPage() != target.pageIndex)
            {
                workspace->setCurrentPage(target.pageIndex);
            }
            if (!self || !isShownPage(target.pageIndex))
            {
                return PDFOCRPartOutcome::refused(PDFOCRRegionEdits::getRefusalText(PDFOCRPageEditRefusal::NoPage, target.pageIndex));
            }

            // The canvas gets the focus with the mode: its keys draw the region (K1)
            const PDFOCRPartOutcome outcome = startDrawing(command == Command::AddExcluded ? PDFOCRRegionType::Exclude : PDFOCRRegionType::Recognize);
            PDFAppOcrCanvasPart* canvas = self ? m_canvas.data() : nullptr;
            if (outcome.isDone() && canvas && canvas->getCanvasView())
            {
                // The last call: a field, which loses the focus, may write its value
                canvas->getCanvasView()->setFocus(Qt::OtherFocusReason);
            }
            return outcome;
        }

        case Command::FromBlocks:
        {
            int count = 0;
            QPointer<PDFAppOcrCanvasRegions> self(this);
            const PDFOCRPartOutcome outcome = PDFOCRRegionEdits(state).createRegionsFromBlocks(target.pageIndex, &count);
            if (self && !outcome.isDone())
            {
                showRefusal(outcome.reason);
            }
            return outcome;
        }

        case Command::Properties:
            return openDialog(target.pageIndex, regionId);

        case Command::Remove:
        {
            QPointer<PDFAppOcrCanvasRegions> self(this);
            const PDFOCRPartOutcome outcome = PDFOCRRegionEdits(state).removeRegion(target.pageIndex, regionId);
            if (self && !outcome.isDone())
            {
                showRefusal(outcome.reason);
            }
            return outcome;
        }

        case Command::None:
            break;
    }
    return PDFOCRPartOutcome::refused(QString());
}

void PDFAppOcrCanvasRegions::queueCommand(Command command, const PDFAppOcrMenuTarget& target)
{
    if (PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    // The last command wins; it runs from the event loop
    m_pendingCommand = command;
    m_pendingTarget = target;
    if (!m_isCommandQueued)
    {
        m_isCommandQueued = true;
        QMetaObject::invokeMethod(this, &PDFAppOcrCanvasRegions::onCommandQueued, Qt::QueuedConnection);
    }
}

int PDFAppOcrCanvasRegions::populateMenu(QMenu* menu, const PDFAppOcrMenuTarget& target)
{
    // The items of a region only while the regions are built
    if (!menu || !getState() || PDFDeferredDeletion::isRetired(this) || !PDFAppOcrFeatures::isBuilt(PDFAppOcrFeature::RegionsMenu) || target.pageIndex < 0 || target.regionId <= 0)
    {
        return 0;
    }

    struct Item
    {
        Command command;
        QString text;
        QString description;
        QString iconName;
        QString objectName;
    };
    const Item items[] = {
        { Command::Properties, PDFAppOcrRegionTexts::getPropertiesText(), PDFAppOcrRegionTexts::getPropertiesDescription(), QStringLiteral("region-properties"), QStringLiteral("ocrRegionProperties") },
        { Command::Remove, PDFAppOcrRegionTexts::getRemoveText(), PDFAppOcrRegionTexts::getRemoveDescription(), QStringLiteral("trash"), QStringLiteral("ocrRegionRemove") },
    };

    int count = 0;
    for (const Item& item : items)
    {
        // The two lines of the frame: the text, and the description as its tooltip; a disabled item says why
        QAction* action = new QAction(PDFThemeIcons::getIcon(item.iconName), item.text, menu);
        action->setObjectName(item.objectName);
        action->setProperty(PDFAppOcrRegionsHelper::COMMAND_PROPERTY, int(item.command));
        action->setProperty(PDFAppOcrRegionsHelper::PAGE_PROPERTY, qlonglong(target.pageIndex));
        action->setProperty(PDFAppOcrRegionsHelper::REGION_PROPERTY, target.regionId);
        const PDFOCRPartOutcome guard = getCommandGuard(item.command, target);
        action->setEnabled(guard.isDone());
        action->setToolTip(guard.isDone() ? item.description : guard.reason);
        action->setStatusTip(action->toolTip());
        menu->addAction(action);
        ++count;

        // The menu belongs to the workspace: its action is a foreign sender; its slot queues the command
        PDFDeferredDeletion::connect(action, &QAction::triggered, this, &PDFAppOcrCanvasRegions::onMenuActionTriggered);
    }
    menu->setToolTipsVisible(true);
    return count;
}

QDialog* PDFAppOcrCanvasRegions::getDialog() const
{
    return m_dialog.data();
}

void PDFAppOcrCanvasRegions::showRefusal(const QString& reason)
{
    m_lastRefusal = reason;
    if (reason.isEmpty())
    {
        return;
    }

    // As the commands of the page tell it: a transient message of the host of the tool, which tells it to a screen
    // reader too (the last call)
    if (PDFAppToolHost* host = PDFAppOcrPageCommands::getHost(getWorkspace()))
    {
        host->showTransientMessage(reason);
    }
}

void PDFAppOcrCanvasRegions::announce(const QString& text) const
{
    const PDFAppOcrCanvasPart* canvas = m_canvas.data();
    if (PDFAppOcrAnnouncer* announcer = PDFAppOcrAnnouncer::get(canvas ? canvas->getCanvasView() : nullptr))
    {
        announcer->announce(text);
    }
}

void PDFAppOcrCanvasRegions::queueCornerAnnouncement()
{
    // Started again by every move: one announcement after the last one; nothing without a screen reader
    if (QAccessible::isActive() && !PDFDeferredDeletion::isRetired(this))
    {
        m_cornerTimer->start();
    }
}

void PDFAppOcrCanvasRegions::cancelCornerAnnouncement()
{
    m_cornerTimer->stop();
}

void PDFAppOcrCanvasRegions::onCornerTimer()
{
    if (!PDFDeferredDeletion::isRetired(this))
    {
        announce(m_drawMode->getCornerText());
    }
}

PDFOCRPartOutcome PDFAppOcrCanvasRegions::openDialog(PDFInteger pageIndex, int regionId)
{
    PDFOCRDocumentState* state = getState();
    PDFAppOcrCanvasPart* canvas = m_canvas.data();
    const PDFOCRPageResult* record = state ? state->getSession()->getPage(pageIndex) : nullptr;
    const PDFOCRRegion* region = record ? record->findRegion(regionId) : nullptr;
    if (!canvas || !region || PDFDeferredDeletion::isRetired(this))
    {
        const PDFOCRPartOutcome refusal = PDFOCRPartOutcome::refused(PDFOCRRegionEdits::getNoRegionText());
        showRefusal(refusal.reason);
        return refusal;
    }

    // One dialog at a time (a replaced one answers nobody); parented to the window, it belongs to this part (its end
    // closes it unanswered)
    closeDialog(QString());
    const PDFOCRConfiguration& configuration = state->getSession()->getConfiguration();
    PDFAppOcrRegionDialog* dialog = new PDFAppOcrRegionDialog(this, pageIndex, *region, configuration.layout, canvas->window());
    PDFDeferredDeletion::setOwner(dialog, this);
    m_dialog = dialog;
    m_dialogRegion = PDFAppOcrRegionSelection{ pageIndex, regionId };
    m_dialogRevision = state->getRevision();
    if (PDFAppDialogAnswer* answer = PDFAppDialogAnswer::show(dialog, this, &PDFAppOcrCanvasRegions::onDialogAnswered))
    {
        answer->setDeleteDialog(true);
        m_answer = answer;
    }
    return PDFOCRPartOutcome::done();
}

void PDFAppOcrCanvasRegions::closeDialog(const QString& reason)
{
    // Without a write: the answer of the closed dialog reaches nobody (C-5); the last call tells why
    m_dialogRegion = PDFAppOcrRegionSelection();
    m_answer = nullptr;
    if (QDialog* dialog = m_dialog.data())
    {
        m_dialog = nullptr;
        PDFDeferredDeletion::retire(dialog);
        if (!reason.isEmpty())
        {
            showRefusal(PDFAppOcrRegionTexts::getDialogClosedText(reason));
        }
    }
}

void PDFAppOcrCanvasRegions::onDialogAnswered(int code)
{
    // Only the answer of the open dialog counts: a replaced or closed dialog answers Rejected later, from the event
    // loop - it must not forget the dialog open now (C-5, R12b-8)
    if (!sender() || sender() != m_answer.data())
    {
        return;
    }

    m_answer = nullptr;
    const PDFAppOcrRegionDialog* dialog = qobject_cast<const PDFAppOcrRegionDialog*>(m_dialog.data());
    const PDFOCRRegion region = dialog ? dialog->getRegion() : PDFOCRRegion();
    const PDFAppOcrRegionSelection target = m_dialogRegion;
    const quint64 revision = m_dialogRevision;
    m_dialog = nullptr;
    m_dialogRegion = PDFAppOcrRegionSelection();

    PDFOCRDocumentState* state = getState();
    if (code != QDialog::Accepted || !dialog || !target.isValid() || !state || state->getRevision() != revision || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    // The guard and the check again (the page may have changed while the dialog was open), then ONE edit
    QPointer<PDFAppOcrCanvasRegions> self(this);
    const PDFOCRPartOutcome outcome = PDFOCRRegionEdits(state).changeRegion(target.pageIndex, region);
    if (self && !outcome.isDone())
    {
        showRefusal(outcome.reason);
    }
}

void PDFAppOcrCanvasRegions::paintRegions(QPainter* painter, PDFInteger pageIndex, const QTransform& pageToView, const QRectF& clip) const
{
    const PDFOCRPageResult* record = isShownPage(pageIndex) ? getShownRecord() : nullptr;
    const PDFAppOcrCanvasPart* canvas = m_canvas.data();
    if (!painter || !record || !canvas)
    {
        return;
    }

    PDFPainterStateGuard guard(painter);
    painter->setRenderHint(QPainter::Antialiasing, true);

    using H = PDFAppOcrRegionsHelper;
    const int selectedId = m_selection.pageIndex == pageIndex ? m_selection.regionId : 0;
    const bool isRightToLeft = canvas->layoutDirection() == Qt::RightToLeft;
    const QFont captionFont = H::getCaptionFont();

    // The outlines, then the overlaps, then the captions and the handles over them; linear in the regions of the page,
    // a region outside of the painted rectangle (with the room of its caption) is skipped
    struct Shown
    {
        const PDFOCRRegion* region = nullptr;
        QPolygonF polygon;
    };
    std::vector<Shown> shown;
    shown.reserve(record->regions.size());
    for (const PDFOCRRegion& region : record->regions)
    {
        const bool isDragged = m_drag && m_drag->region.regionId == region.id && m_drag->region.pageIndex == pageIndex;
        const QRectF rect = isDragged ? m_drag->rect : region.rect.normalized();
        const QPolygonF polygon = pageToView.map(QPolygonF(rect));
        const QRectF bounds = polygon.boundingRect().adjusted(-HANDLE_SIZE, -CAPTION_HEIGHT - HANDLE_SIZE, HANDLE_SIZE, HANDLE_SIZE);
        if (!clip.isEmpty() && !bounds.intersects(clip))
        {
            continue;
        }

        const bool isExcluded = region.type == PDFOCRRegionType::Exclude;
        QPen pen = PDFAppOcrWordMarks::getRegionPen(isExcluded);
        if (region.id == selectedId)
        {
            pen.setWidthF(2.0);
        }
        painter->setPen(pen);
        painter->setBrush(H::getColor(isExcluded ? PDFThemeColors::AccentRedIcon : PDFThemeColors::AccentBlueIcon, isExcluded ? H::EXCLUDED_FILL_ALPHA : H::REGION_FILL_ALPHA));
        painter->drawPolygon(polygon);
        shown.push_back(Shown{ &region, polygon });
    }

    // Frame 45: the common area of two regions, which stop a run (at most PDFOCRRegionEdits::MaximumOverlaps)
    QPen overlapPen(PDFStylePainter::color(PDFThemeColors::AccentRedIcon), 1.5, Qt::DashLine);
    overlapPen.setCosmetic(true);
    painter->setPen(overlapPen);
    painter->setBrush(H::getColor(PDFThemeColors::AccentRedIcon, H::OVERLAP_FILL_ALPHA));
    for (const PDFOCRRegionOverlap& overlap : getOverlaps())
    {
        painter->drawPolygon(pageToView.map(QPolygonF(overlap.rect.normalized())));
    }

    // The captions above the regions (at the leading side), the handles of the selected region. A caption is elided to
    // the width of its region (never below the width of "…"); a region smaller on the screen than
    // CAPTION_MINIMUM_REGION_SIZE has no caption (R12b-13). The selected one carries the mark " *" (C-2).
    const QFontMetricsF metrics(captionFont);
    m_paintedCaptionCount = 0;
    m_paintedSelectedCaption.clear();
    for (const Shown& item : shown)
    {
        const bool isExcluded = item.region->type == PDFOCRRegionType::Exclude;
        const bool isSelected = item.region->id == selectedId;
        const QRectF box = item.polygon.boundingRect();
        if (box.width() >= CAPTION_MINIMUM_REGION_SIZE && box.height() >= CAPTION_MINIMUM_REGION_SIZE)
        {
            const QString caption = elideCaption(metrics, getCaption(*item.region), isSelected, box.width());
            const qreal width = metrics.horizontalAdvance(caption) + 2 * CAPTION_PADDING;
            const QPointF corner = isRightToLeft ? QPointF(box.right() - width, box.top() - CAPTION_HEIGHT) : QPointF(box.left(), box.top() - CAPTION_HEIGHT);
            const QRectF chip(corner, QSizeF(width, CAPTION_HEIGHT));
            PDFStylePainter::fill(painter, chip, PDFStylePainter::Radii(3), isExcluded ? PDFThemeColors::AccentRedIcon : PDFThemeColors::AccentBlueIcon);
            PDFStylePainter::text(painter, chip, Qt::AlignCenter, caption, captionFont, PDFStylePainter::color(PDFThemeColors::IconOnAccent));
            ++m_paintedCaptionCount;
            if (isSelected)
            {
                m_paintedSelectedCaption = caption;
            }
        }

        if (isSelected)
        {
            const qreal half = HANDLE_SIZE * 0.5;
            for (const QPointF& point : item.polygon)
            {
                const QRectF handle(point.x() - half, point.y() - half, HANDLE_SIZE, HANDLE_SIZE);
                PDFStylePainter::fill(painter, handle, PDFStylePainter::Radii(1), PDFThemeColors::BgSurface);
                PDFStylePainter::strokeInside(painter, handle, PDFStylePainter::Radii(1), PDFThemeColors::BorderFocus, 1.5);
            }
        }
    }
}

const std::vector<PDFOCRRegionOverlap>& PDFAppOcrCanvasRegions::getOverlaps() const
{
    // Computed once per change of the shown page (PDFOCRRegionEdits: the sweep of the planner, at most MaximumOverlaps)
    const PDFAppOcrCanvasPart* canvas = m_canvas.data();
    const PDFInteger pageIndex = canvas ? canvas->getShownPage() : -1;
    if (m_areOverlapsValid && m_overlapsPage == pageIndex)
    {
        return m_overlaps;
    }

    m_overlaps.clear();
    m_overlapsPage = pageIndex;
    m_areOverlapsValid = true;
    if (getShownRecord())
    {
        m_overlaps = PDFOCRRegionEdits(getState()).getRegionOverlaps(pageIndex);
    }
    return m_overlaps;
}

QString PDFAppOcrCanvasRegions::elideCaption(const QFontMetricsF& metrics, const QString& caption, bool isSelected, qreal regionWidth)
{
    // The name is elided so that the chip with its padding (and the mark of the selection) fits the width of the
    // region - but at least "…" stays
    const QString mark = PDFAppOcrRegionTexts::getSelectedCaption(QString());
    const qreal ellipsisWidth = metrics.horizontalAdvance(QString(QChar(0x2026)));
    const qreal available = qMax(regionWidth - 2 * CAPTION_PADDING - (isSelected ? metrics.horizontalAdvance(mark) : 0.0), ellipsisWidth);
    QString name = metrics.elidedText(caption, Qt::ElideRight, available);
    if (name.isEmpty() && !caption.isEmpty())
    {
        name = QString(QChar(0x2026));
    }
    return isSelected ? PDFAppOcrRegionTexts::getSelectedCaption(name) : name;
}

QString PDFAppOcrCanvasRegions::getCaption(const PDFOCRRegion& region) const
{
    return PDFAppOcrRegionTexts::getCaption(region, getLanguageNames(region.configuration.languages));
}

QString PDFAppOcrCanvasRegions::getDescription(const PDFOCRRegion& region) const
{
    return PDFAppOcrRegionTexts::getDescription(region, getLanguageNames(region.configuration.languages));
}

const std::map<QString, QString>& PDFAppOcrCanvasRegions::getLanguageNameTable() const
{
    if (m_areLanguageNamesValid)
    {
        return m_languageNames;
    }

    // Once per change of the models: the names of the list of the toolbar (linear in the catalog)
    m_areLanguageNamesValid = true;
    m_languageNames.clear();
    const PDFAppOcrWorkspace* workspace = getWorkspace();
    const PDFOCRRuntime* runtime = workspace ? workspace->getRuntime() : nullptr;
    const PDFOCRDocumentState* state = getState();
    if (!runtime || !state)
    {
        return m_languageNames;
    }

    const PDFOCRLanguageListData listData = PDFOCRLanguageList::create(runtime->getModelManager(), state->getSession()->getConfiguration());
    if (listData.outcome.isDone())
    {
        for (const PDFOCRLanguageEntry& entry : listData.languages)
        {
            m_languageNames[entry.modelId] = entry.name.isEmpty() ? entry.modelId : entry.name;
        }
    }
    return m_languageNames;
}

QStringList PDFAppOcrCanvasRegions::getLanguageNames(const QStringList& codes) const
{
    // At most PDFOCRConfiguration::MaximumLanguageCount codes of a checked region
    QStringList names;
    if (codes.isEmpty())
    {
        return names;
    }

    const std::map<QString, QString>& table = getLanguageNameTable();
    for (const QString& code : codes)
    {
        auto it = table.find(code);
        names << (it != table.cend() ? it->second : code);
    }
    return names;
}

void PDFAppOcrCanvasRegions::retire()
{
    // Nothing of this part is asked any more: the provider leaves the arbiter, a mode of this part ends (its drag is
    // dropped, nothing is written); nothing of this part is emitted
    m_drag.reset();
    m_isCommandQueued = false;
    m_pendingCommand = Command::None;
    PDFAppOcrCanvasArbiter* arbiter = m_arbiter.data();
    if (!arbiter)
    {
        return;
    }

    arbiter->removeHitProvider(m_regionProvider.get());
    for (PDFAppOcrCanvasMode* mode : { static_cast<PDFAppOcrCanvasMode*>(m_drawMode.get()), static_cast<PDFAppOcrCanvasMode*>(m_selectMode.get()) })
    {
        if (mode && arbiter->getActiveMode() == mode)
        {
            arbiter->removeMode(mode);
            mode->deactivate();
        }
    }
}

void PDFAppOcrCanvasRegions::followState()
{
    // The overlaps are computed again at the next paint; a drag of a region, which changed or went meanwhile (Undo),
    // ends without a write
    m_areOverlapsValid = false;
    m_overlaps.clear();
    if (m_drag)
    {
        const PDFOCRRegion* dragged = getShownRegion(m_drag->region.regionId);
        if (!dragged || !isShownPage(m_drag->region.pageIndex) || dragged->rect.normalized() != m_drag->startRect)
        {
            cancelDrag();
        }
    }

    // The dialog of a region that is gone closes without a write
    PDFOCRDocumentState* state = getState();
    if (m_dialog && m_dialogRegion.isValid())
    {
        const PDFOCRPageResult* record = state ? state->getSession()->getPage(m_dialogRegion.pageIndex) : nullptr;
        if (!record || !record->findRegion(m_dialogRegion.regionId) || state->getResultMatch(m_dialogRegion.pageIndex) != PDFOCRDocumentState::ResultMatch::Matching)
        {
            closeDialog(PDFOCRRegionEdits::getNoRegionText());
        }
    }

    // The selection of a region that is gone (the last call)
    if (m_selection.isValid() && (!isShownPage(m_selection.pageIndex) || !getShownRegion(m_selection.regionId)))
    {
        clearSelection();
    }
}

void PDFAppOcrCanvasRegions::onCurrentPageChanged()
{
    if (PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    // Another page: a drawing of the old page ends (a band writes nothing), the selection is forgotten
    m_areOverlapsValid = false;
    m_overlaps.clear();
    cancelDrag();
    QPointer<PDFAppOcrCanvasRegions> self(this);
    const PDFAppOcrCanvasArbiter* arbiter = getArbiter();
    if (arbiter && arbiter->getActiveMode() == m_drawMode.get() && !isShownPage(m_drawMode->getPageIndex()))
    {
        endMode();
        if (!self)
        {
            return;
        }
    }
    clearSelection();
}

void PDFAppOcrCanvasRegions::onRevisionChanged()
{
    if (PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    // A new revision: the mode ends (a band or a drag writes nothing), the dialog closes without a write, the
    // selection is forgotten
    m_areOverlapsValid = false;
    m_overlaps.clear();
    cancelDrag();
    closeDialog(PDFAppOcrPageSettingsTexts::getDocumentChangedText());
    QPointer<PDFAppOcrCanvasRegions> self(this);
    endMode();
    if (self)
    {
        clearSelection();
    }
}

void PDFAppOcrCanvasRegions::onStatePageChanged(qint64 pageIndex)
{
    if (PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    if (isShownPage(pageIndex) || pageIndex == m_dialogRegion.pageIndex)
    {
        followState();
    }
}

void PDFAppOcrCanvasRegions::onStatePagesChanged()
{
    if (!PDFDeferredDeletion::isRetired(this))
    {
        followState();
    }
}

void PDFAppOcrCanvasRegions::onOptionsChanged()
{
    if (PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    // Hidden regions are neither drawn, nor selected, nor drawn new
    m_areOverlapsValid = false;
    if (!isShown())
    {
        QPointer<PDFAppOcrCanvasRegions> self(this);
        const PDFAppOcrCanvasArbiter* arbiter = getArbiter();
        if (arbiter && arbiter->getActiveMode() == m_drawMode.get())
        {
            endMode();
        }
        if (self)
        {
            clearSelection();
        }
    }
}

void PDFAppOcrCanvasRegions::onActiveModeChanged()
{
    if (PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    // Another mode took over (Edit box, a drawing, Esc): the selection ends with its mode
    const PDFAppOcrCanvasArbiter* arbiter = getArbiter();
    if (m_selection.isValid() && (!arbiter || arbiter->getActiveMode() != m_selectMode.get()))
    {
        cancelDrag();
        setSelection(PDFAppOcrRegionSelection());
    }
}

void PDFAppOcrCanvasRegions::onModelsRefreshed()
{
    // The names of the languages are made again at the next need
    m_areLanguageNamesValid = false;
    if (PDFAppOcrCanvasPart* canvas = m_canvas.data(); canvas && canvas->getCanvasView() && !PDFDeferredDeletion::isRetired(this))
    {
        canvas->getCanvasView()->update();
    }
}

void PDFAppOcrCanvasRegions::onMenuActionTriggered()
{
    // A slot of a menu queues its work (the menu is read by Qt after the emission)
    const QAction* action = qobject_cast<const QAction*>(sender());
    if (!action || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    PDFAppOcrMenuTarget target;
    target.pageIndex = PDFInteger(action->property(PDFAppOcrRegionsHelper::PAGE_PROPERTY).toLongLong());
    target.regionId = action->property(PDFAppOcrRegionsHelper::REGION_PROPERTY).toInt();
    queueCommand(Command(action->property(PDFAppOcrRegionsHelper::COMMAND_PROPERTY).toInt()), target);
}

void PDFAppOcrCanvasRegions::onCommandQueued()
{
    m_isCommandQueued = false;
    const Command command = m_pendingCommand;
    const PDFAppOcrMenuTarget target = m_pendingTarget;
    m_pendingCommand = Command::None;
    m_pendingTarget = PDFAppOcrMenuTarget();
    if (command != Command::None && !PDFDeferredDeletion::isRetired(this))
    {
        // The last call
        executeCommand(command, target);
    }
}

void PDFAppOcrCanvasRegions::onSelectionQueued()
{
    m_isSelectionQueued = false;
    const PDFAppOcrRegionSelection selection = m_pendingSelection;
    m_pendingSelection = PDFAppOcrRegionSelection();
    if (selection.isValid() && !PDFDeferredDeletion::isRetired(this))
    {
        // The last call: the drawing ends, the new region is the selected one
        selectRegion(selection.pageIndex, selection.regionId);
    }
}

// -------------------------------------------------------------------------
// PDFAppOcrRegionsContribution, PDFAppOcrRegionMenuItems
// -------------------------------------------------------------------------

PDFAppOcrRegionsContribution::~PDFAppOcrRegionsContribution() = default;

void PDFAppOcrRegionsContribution::attach(const PDFAppOcrToolParts& parts) const
{
    // A regions part for the canvas of the tool (none while the canvas of the tool is not built)
    PDFAppOcrCanvasPart* canvas = qobject_cast<PDFAppOcrCanvasPart*>(parts.canvas);
    if (canvas && parts.workspace && !parts.workspace->isShutDown() && !canvas->findChild<PDFAppOcrCanvasRegions*>(QString(), Qt::FindDirectChildrenOnly))
    {
        new PDFAppOcrCanvasRegions(canvas, parts.workspace);
    }
}

PDFAppOcrRegionMenuItems::~PDFAppOcrRegionMenuItems() = default;

int PDFAppOcrRegionMenuItems::populate(QMenu* menu, PDFAppOcrWorkspace* workspace, const PDFAppOcrMenuTarget& target) const
{
    // The regions part of the canvas of the workspace adds the items (none without a canvas)
    PDFAppOcrCanvasRegions* regions = PDFAppOcrCanvasRegions::get(workspace);
    return regions ? regions->populateMenu(menu, target) : 0;
}

}   // namespace pdf

#include "moc_pdfappocrregions.cpp"
