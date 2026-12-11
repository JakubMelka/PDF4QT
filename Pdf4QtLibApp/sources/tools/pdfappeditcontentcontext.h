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

#ifndef PDFAPPEDITCONTENTCONTEXT_H
#define PDFAPPEDITCONTENTCONTEXT_H

#include "pdfappeditcontentview.h"
#include "pdfappglobal.h"
#include "pdfcms.h"
#include "pdfcontentcommands.h"
#include "pdfcontenteditsession.h"
#include "pdfcontentstructure.h"
#include "pdfcontenttagging.h"
#include "pdfdeferreddeletion.h"
#include "pdfdocument.h"
#include "pdfdocumenttoolgui.h"

#include <QList>
#include <QMetaType>
#include <QObject>
#include <QPixmap>
#include <QPoint>
#include <QPointer>
#include <QRectF>
#include <QSet>
#include <QSize>
#include <QString>
#include <QTransform>
#include <QVariant>
#include <QVariantMap>

#include <map>
#include <optional>
#include <utility>
#include <vector>

namespace pdf
{

class PDFAppEditContentCanvas;
class PDFAppEditContentPreview;
class PDFAppEditContentRegistry;
class PDFAppEditContentScene;
class PDFAppEditContentSelection;
class PDFAppEditContentToolController;
class PDFAppEditContentView;
class PDFAppToolParameterModel;
class PDFDocumentToolGUI;
struct PDFContentDisplayCounts;

// Edit Content, stage E1, skeleton. Plan: zadani_gui.md 4.14 (classes and ownership), 4.19
// (pending values of the cards), 4.26 (stored options), 4.27 (edge situations); zadani.md KE.28,
// 12.2 (QE.2); zadani_overeni.md 6.3. Notes: pe1_skeleton_notes.md sections 1 - 3. Real code of
// the skeleton; changed only by the coordinator.

/// A notice of the tool (zadani_gui.md 4.15 "Notices"; KE.28): one place at the bottom edge of
/// the canvas, one notice at a time. A value; who wants a notice gives it to
/// PDFAppEditContentContext::showNotice, the notices of P14 (pdfappeditcontentnotices.*) decide
/// what is shown.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppEditContentNoticeRequest
{
public:
    /// When the notice leaves by itself
    enum class Kind
    {
        State,  ///< A state of the tool (Preview, a scanned page, a complex page, a read-only page): shown until hideNotice of its id; closed by the user it comes back, when the state is entered again
        Event   ///< Something has just happened (a fallback font, a converted color, a click on a locked object): it leaves with the next change of the selection
    };

    enum class Severity
    {
        Information,
        Warning,
        Error       ///< The red notice (edit-content-v2-text-missing-glyph)
    };

    QString id;                 ///< Identifier of the kind of the notice ("preview", "conformance", "locked-object"); a notice shown again replaces the one of the same id
    Kind kind = Kind::Event;
    Severity severity = Severity::Information;
    QString title;              ///< Translated; may be empty
    QString text;               ///< Translated; wrapped by the widget
    QString actionId;           ///< An action of the registry offered as the button of the notice (its title is the text of the button); empty = none
    bool isOncePerSession = false;  ///< Closed by the user it is not shown again until the tool closes (QE.2: the notice of PDF/A and PDF/UA)

    bool isValid() const { return !id.isEmpty() && !text.isEmpty(); }
    bool operator==(const PDFAppEditContentNoticeRequest&) const = default;
};

/// A level of the editing inside of a group (zadani_gui.md 4.15 "bar of the group", 4.16; the
/// frames -isolation and -group-isolation): the content of a form XObject, of a pattern cell, or
/// of a plain or clipping group of the same container. The levels are the path of the bar from
/// the page to the innermost one. Stage E4 (P43) enters and leaves; the type is declared now, so
/// the canvas, the tree and the cards of E1 read one "edited root" from the start.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppEditContentIsolationLevel
{
public:
    PDFContentNodeReference root;       ///< The node, whose children are edited: the root of a form or of a pattern cell, or a Group / MarkedContent node
    PDFContentNodeReference entry;      ///< The node, through which the level was entered (the form use, the object with the pattern); not valid for a group of the same container
    QString title;                      ///< The name of the segment of the bar ("Chart area"; data or a translated kind)

    bool operator==(const PDFAppEditContentIsolationLevel&) const = default;
};

/// A row of the choice, which "Pattern..." of a paint row opens (stage E4; zadani.md KE.27): a pattern or a shading
/// of the document, or a new shading
class PDF4QTLIBAPPSHARED_EXPORT PDFAppEditContentPatternChoice
{
public:
    QString id;             ///< What PDFAppEditContentPatternService::choose gets
    QString title;          ///< Translated ("Tiling pattern 2", "Axial shading 1", "New axial shading")
    QString iconName;       ///< Icon of the Fluent set; empty = none
    bool isSeparated = false;   ///< A divider stands in front of the row (the new shadings after the patterns of the document)
    bool isCurrent = false;     ///< The pattern the paint of the selection has now
};

/// The service of the patterns and shadings (stage E4, package P43; PDFAppEditContentServiceIds::PATTERNS): what
/// a paint row of the card Fill and stroke (package P41) asks, so that neither package edits a file of the other.
/// The row of P41 shows the color space of a fill or a stroke; when the paint is a pattern, or the user opens
/// "Pattern..." at the end of the menu of the spaces, it asks this service:
///
///     auto* patterns = qobject_cast<PDFAppEditContentPatternService*>(context->getService(PDFAppEditContentServiceIds::PATTERNS));
///
/// Without the service (the file of P43 is not registered, or a test registry) the row shows the kind "Pattern"
/// for a pattern paint with a plain placeholder swatch and its menu has NO row "Pattern..." - today's behavior.
/// With it: the label and the swatch come from the service, the menu ends with "Pattern...", which shows the
/// rows of getChoices in a popup of the row (P41 builds the popup as its other menus - opened by popup(), no nested
/// event loop - and calls choose from its triggered slot through the event loop, as every menu slot of the tool).
///
/// Rules for the implementation: every function is called in the GUI thread, inside of a slot of a card - it shows
/// no dialog and runs no nested event loop; choose executes ONE command (PDFAppEditContentContext::execute:
/// SetPatternFill of the selection) and nothing else; the const functions change nothing and emit nothing.
///
/// Threads and ownership: a QObject of the GUI thread, a child of the context (PDFAppEditContentServiceEntry).
/// A card reaches it through the context at the moment of use, or holds it by QPointer.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppEditContentPatternService : public QObject
{
    Q_OBJECT

private:
    using BaseClass = QObject;

public:
    explicit PDFAppEditContentPatternService(QObject* parent);
    virtual ~PDFAppEditContentPatternService() override;

    /// The rows of the choice for the fill (\p isStroking false) or the stroke of the selection: the patterns and
    /// shadings of the loaded containers (PDFContentPatterns::list), then "New axial shading" and "New radial
    /// shading". Empty, when the selection has no object, which takes a pattern.
    virtual std::vector<PDFAppEditContentPatternChoice> getChoices(bool isStroking) const = 0;

    /// The user chose a row: one SetPatternFill command for the selection. An unknown identifier does nothing.
    virtual void choose(const QString& choiceId, bool isStroking) = 0;

    /// The translated kind of the pattern of the fill or of the stroke of a node ("Tiling pattern", "Axial shading",
    /// "Radial shading", "Mesh shading"); empty for a paint, which is no pattern
    virtual QString getPaintLabel(const PDFContentNodeReference& node, bool isStroking) const = 0;

    /// A picture of the pattern for the swatch of the row (the size in device independent pixels); a null pixmap,
    /// when there is none (the row then draws its placeholder)
    virtual QPixmap getPaintSwatch(const PDFContentNodeReference& node, bool isStroking, const QSize& size, qreal devicePixelRatio) const = 0;

Q_SIGNALS:
    /// The rows of getChoices or the answers about a node may have changed (a container was loaded, the model or
    /// the session changed)
    void choicesChanged();
};

/// Stage E5 (the skeleton): what is selected in the tab Structure - the ONE place of "the selected structure
/// element" (PDFAppEditContentContext::getStructureSelection). A plain value.
///
/// Elements: one or more elements of the structure model of the session (never the root), in the order they were
/// selected - the last one is the current one. Artifacts: the row Artifacts of the tab. The row Not tagged is NO
/// kind: a click on it makes its objects the selection of content objects (the frame -structure-tag-selection is a
/// plain selection of an object, which is not tagged).
class PDF4QTLIBAPPSHARED_EXPORT PDFAppEditContentStructureSelection
{
public:
    enum class Kind
    {
        None,
        Elements,
        Artifacts
    };

    Kind kind = Kind::None;
    std::vector<PDFContentStructureElementId> elements;     ///< Elements only; empty otherwise

    bool isEmpty() const { return kind == Kind::None; }
    bool isElements() const { return kind == Kind::Elements; }
    bool isArtifacts() const { return kind == Kind::Artifacts; }

    /// The current element (the last one selected); -1 without elements
    PDFContentStructureElementId getCurrentElement() const { return elements.empty() ? PDFContentStructureElementId(-1) : elements.back(); }

    static PDFAppEditContentStructureSelection createElements(std::vector<PDFContentStructureElementId> elements);
    static PDFAppEditContentStructureSelection createArtifacts();

    bool operator==(const PDFAppEditContentStructureSelection&) const = default;
};

/// Stage E5 (the skeleton): what the cards (P52b) and the numbers of the reading order (P52b) ask the tab Structure
/// (P52a) - the service PDFAppEditContentServiceIds::STRUCTURE, registered by pdfappeditcontentpanels_structure.cpp.
/// P52b reaches it through the context at the moment of use:
///
///     auto* structure = qobject_cast<PDFAppEditContentStructureService*>(context->getService(PDFAppEditContentServiceIds::STRUCTURE));
///
/// Without the service (the file of P52a is not registered, or a test registry) a caller uses
/// PDFAppEditContentStructureService::getPageContentOf(context), which classifies in place - so P52b never waits for
/// P52a, and its tests run with a registry of its own entries only.
///
/// What the service does (the contract 8 in pdfappeditcontentpanels_structure.h has the whole text): it asks the
/// session for the structure model (PDFContentEditSession::requestStructure - nobody else in the GUI does) when the
/// tab Structure is shown for the first time, when the reading order is switched on or when a part asks
/// ensureModel; it keeps the classified content of the shown container (PDFContentTagging::classifyLoaded, or its
/// job for a container above PDFContentTagging::MAXIMUM_DIRECT_NODES) and computes it again from the event loop
/// after modelChanged, structureLoaded, containerChanged and pageChanged - never inside of the slot.
///
/// Rules for the implementation: every function is called in the GUI thread; the const functions change nothing and
/// emit nothing; the signals are emitted last, from the event loop.
///
/// Threads and ownership: a QObject of the GUI thread, a child of the context (PDFAppEditContentServiceEntry). A
/// part reaches it through the context at the moment of use, or holds it by QPointer.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppEditContentStructureService : public QObject
{
    Q_OBJECT

private:
    using BaseClass = QObject;

public:
    explicit PDFAppEditContentStructureService(QObject* parent);
    virtual ~PDFAppEditContentStructureService() override;

    /// Asks for the structure model of the session, when it is not read and not being read (modelAvailableChanged
    /// follows from the event loop). Cheap, when there is nothing to do.
    virtual void ensureModel() = 0;

    /// The structure model of the session (PDFContentEditSession::getStructure); nullptr while it is not read
    virtual PDFContentStructureModelPointer getModel() const = 0;

    /// The classified content of the container the context shows, for getModel of now; nullptr while it is not
    /// known (the container is not loaded, the classification runs, the model is not read)
    virtual PDFContentTaggedPagePointer getPageContent() const = 0;

    /// getPageContent of the service of the context; without the service (or while it has none): the direct
    /// classification of the shown container with the model the session has (PDFContentTagging::classifyLoaded:
    /// nullptr for a container, which is not loaded or is above PDFContentTagging::MAXIMUM_DIRECT_NODES)
    static PDFContentTaggedPagePointer getPageContentOf(const PDFAppEditContentContext* context);

Q_SIGNALS:
    /// getModel changed between nullptr and a model (a change of the model by a command is told by the session:
    /// modelChanged with isStructureChanged)
    void modelAvailableChanged();

    /// getPageContent is another object (or nullptr) now
    void pageContentChanged();
};

/// The options of the display of the tool, which are no work and no undo step (zadani_gui.md
/// 4.26): what the menu View, the card Grid and units, the card Preview and the left panel set.
/// A value is read from the stored parameter of the tool of the same name, when the tool has it
/// (PDFAppToolParameterModel of the shell, written without an undo step), otherwise it is kept
/// here until the tool closes - so the packages use the names below from the start and the
/// storage begins to work when the core tool declares the parameters (pe1_skeleton_notes.md
/// section 9).
///
/// Threads and ownership: a child of the context, GUI thread. The parameter model is not owned
/// (QPointer; the shell deletes the GUI with the context before the model). changed is emitted
/// last.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppEditContentOptions : public QObject
{
    Q_OBJECT

private:
    using BaseClass = QObject;

public:
    /// Names of the options (= names of the stored parameters). Bool unless said otherwise.
    static constexpr const char* SHOW_RULERS = "showRulers";                    ///< Default false
    static constexpr const char* SHOW_GRID = "showGrid";                        ///< Default false
    static constexpr const char* SHOW_GUIDES = "showGuides";                    ///< Default true
    static constexpr const char* SHOW_CLIPPING_PATHS = "showClippingPaths";     ///< Default false
    static constexpr const char* SHOW_INVISIBLE_TEXT = "showInvisibleText";     ///< Default false
    static constexpr const char* SHOW_ANNOTATIONS = "showAnnotations";          ///< Default true (the dimmed underlay)
    static constexpr const char* SHOW_READING_ORDER = "showReadingOrder";       ///< Default false
    static constexpr const char* SNAP_TO_OBJECTS = "snapToObjects";             ///< Default true
    static constexpr const char* SNAP_TO_GRID = "snapToGrid";                   ///< Default true (the grid; stage E3: the guides have SNAP_TO_GUIDES)
    static constexpr const char* UNITS = "units";                               ///< String "pt", "mm", "in"; default "pt"
    static constexpr const char* GRID_SPACING = "gridSpacing";                  ///< Real, points; default 36
    static constexpr const char* GRID_ORIGIN = "gridOrigin";                    ///< String "bottom-left", "top-left"; default "bottom-left"
    static constexpr const char* PREVIEW_OVERPRINT = "previewOverprint";        ///< Default true
    static constexpr const char* PREVIEW_ANNOTATIONS = "previewAnnotations";    ///< Default true
    static constexpr const char* PREVIEW_PAPER_COLOR = "previewPaperColor";     ///< String "#rrggbb"; default "#ffffff"
    static constexpr const char* LEFT_TAB = "leftTab";                          ///< String, the id of the tab; default "objects"

    // Stage E3. Stored (parameters of the core tool of the same names, zadani_gui.md 4.26):
    static constexpr const char* SNAP_TO_GUIDES = "snapToGuides";               ///< Default true (the frame -grid-rulers: two check boxes; the row Grid and guides of View is checked when this and SNAP_TO_GRID are on, and sets both)
    static constexpr const char* NEXT_SHAPE_FILL = "nextShapeFill";             ///< The next shape is filled; default false (the frame -menus-shape)
    static constexpr const char* NEXT_SHAPE_FILL_COLOR = "nextShapeFillColor";  ///< String: the compact JSON of PDFContentJson::writeColor of a device color; default {"space":"DeviceCMYK","values":[0,0,0,0]}
    static constexpr const char* NEXT_SHAPE_STROKE = "nextShapeStroke";         ///< The next shape is stroked; default true
    static constexpr const char* NEXT_SHAPE_STROKE_COLOR = "nextShapeStrokeColor";  ///< String, as the fill color; default {"space":"DeviceCMYK","values":[0,0,0,1]}
    static constexpr const char* NEXT_SHAPE_LINE_WIDTH = "nextShapeLineWidth";  ///< Real, points; default 1
    static constexpr const char* NEXT_SHAPE_DASH = "nextShapeDash";             ///< String: the lengths of the dash array separated by a space, empty = a solid line; default empty
    static constexpr const char* NEXT_SHAPE_LINE_CAP = "nextShapeLineCap";      ///< Integer 0 (butt), 1 (round), 2 (projecting square); default 0
    static constexpr const char* NEXT_SHAPE_LINE_JOIN = "nextShapeLineJoin";    ///< Integer 0 (miter), 1 (round), 2 (bevel); default 0
    static constexpr const char* NEXT_SHAPE_MITER_LIMIT = "nextShapeMiterLimit";    ///< Real >= 1; default 10

    // Stage E3. Kept until the tool closes (no stored parameter: zadani_gui.md 4.26 does not list them):
    static constexpr const char* LAST_SHAPE = "lastShape";                      ///< String: the PDFAppEditContentToolIds of the shape tool used last (the button Shape, the keys); default "shape.rectangle"
    static constexpr const char* CLIPPING_SHAPE = "clippingShape";              ///< String "rectangle", "ellipse": the row Shape of the card Clipping (the tool Clipping Path); default "rectangle"
    static constexpr const char* CLIPPING_EVEN_ODD = "clippingEvenOdd";         ///< The row Rule of the card Clipping for a new clipping path; default false (Nonzero winding)
    static constexpr const char* IMAGE_SMOOTH = "imageSmooth";                  ///< Smooth when enlarged of the next placed image (the card Placing); default true

    // Stage E5. Kept until the tool closes (no stored parameter):
    static constexpr const char* STRUCTURE_SCOPE = "structureScope";            ///< String "page", "document": the switch This page / Whole document of the tab Structure; default "page"

    explicit PDFAppEditContentOptions(QObject* parent);
    virtual ~PDFAppEditContentOptions() override;

    /// The stored parameters (nullptr = none: every value is kept here). The values kept here
    /// until now are not copied into the model.
    void setModel(PDFAppToolParameterModel* model);

    /// The value of the option: the parameter of the model, when it has one of the name; else the
    /// value kept here; else getDefaultValue. A name of a later stage (the appearance of the
    /// next shape, the options of Find) works the same way without being listed above.
    QVariant getValue(const QString& name) const;
    bool getBool(const QString& name) const;

    /// Sets the value; emits changed(name) last, only when the value changed
    void setValue(const QString& name, const QVariant& value);

    /// The default of a name listed above; an invalid value for another name
    static QVariant getDefaultValue(const QString& name);

Q_SIGNALS:
    /// The value of the option changed (also by the model: Undo of the parameters does not
    /// exist in this tool, but a restore of the stored values does)
    void changed(const QString& name);

private:
    void onModelChanged(const QString& name);
    bool hasModelParameter(const QString& name) const;

    QPointer<PDFAppToolParameterModel> m_model;
    QVariantMap m_values;
};

/// The one object, which the parts of Edit Content share (pe1_skeleton_notes.md section 1): it
/// owns what lives as long as the tool, holds the state the packages read from each other, and
/// is the only way of a command into the model.
///
/// Ownership: a child of the GUI of the tool (PDFAppToolGUIContent creates it in ensureContext,
/// at the latest when the shell asks getOwnUndoTarget - in PDFDocumentToolShell::enter after
/// attach, before the mode is entered). Its children, created in its constructor in this order:
/// the session (core), the options, the selection, the tool controller, the preview, the state
/// object of each tab entry of the registry, the object of each service entry of the registry
/// (PDFAppEditContentServiceEntry, stage E2; in the order of their registration); the last step
/// of the constructor creates the tools (PDFAppEditContentToolController::createTools), so a
/// tool finds every other child in its constructor; a tab state finds the session, the options,
/// the selection, the controller (without tools yet) and the preview, a service also the tab
/// states and the services registered before it. The destructor of the context deletes
/// them explicitly in the reverse order - the services (in the reverse order of their
/// registration), the tab states (in the reverse order of the tabs), the preview, the controller
/// with the tools, the selection, the options, the session last - while the context is still
/// whole (Qt alone would delete the children in the order of their creation, the session first):
/// in its destructor a service may read the session, the options, the selection, the controller
/// with its tools, the preview, the tab states and the services registered before it; a tab
/// state the session, the options, the selection, the controller and the preview; a tool
/// (deleted with the controller) the session, the options and the selection; the getters of the
/// children deleted already return nullptr then. No package parents another object to the
/// context (Qt would delete it after the session): an object, which lives as long as the tool,
/// is a tab state, the object of a service entry or a child of the GUI. Not owned,
/// held by QPointer: the GUI (setGUI), the canvas (setCanvas; a part - it dies with the view of
/// the document, possibly before the context, and is created once per entry of the tool).
///
/// The three orders of destruction (zadani_gui.md 4.14): (1) the shell deletes the parts, then
/// the GUI with this context - the parts never touch the context in their destructors; (2) the
/// view of the document dies first - the parts go, getCanvas / getScene / getView return nullptr
/// and every user checks them; (3) a change of the language - the actions and the panels are
/// built again while this context and its children stay, so a part keeps nothing the user would
/// lose. PDFDeferredDeletion::retire of the shell retires the GUI and this context with it: the
/// hook retire() drops the queued commands and actions, emits nothing; the session cancels its
/// builds in its destructor.
///
/// Threads: GUI thread only (the session too). A worker (the preview, a build) gets plain copies
/// and shared pointers of immutable data and returns by a queued call to its own object.
///
/// Signals: every signal is emitted last; a slot may close the tool (the context is retired or
/// deleted when the emission returns - the functions guard themselves and say so).
class PDF4QTLIBAPPSHARED_EXPORT PDFAppEditContentContext : public QObject, public PDFRetirable
{
    Q_OBJECT

private:
    using BaseClass = QObject;

public:
    /// \param document The document being edited (held by the session)
    /// \param cms Color management (may be nullptr)
    /// \param registry The parts of the tool; nullptr = PDFAppEditContentRegistry::getInstance.
    ///        It must outlive the context (a test passes its own one).
    /// \param parent The GUI of the tool (a test: any object)
    explicit PDFAppEditContentContext(PDFDocumentPointer document, PDFCMSPointer cms, const PDFAppEditContentRegistry* registry, QObject* parent);
    virtual ~PDFAppEditContentContext() override;

    // ------------------------------------------------------------- objects, which live as long as the tool (never nullptr,
    //                                                               also in the constructors of the tools and of the tab states)

    const PDFAppEditContentRegistry* getRegistry() const { return m_registry; }
    PDFContentEditSession* getSession() const { return m_session; }

    /// The document being edited as the shared pointer the context was made with (the document of
    /// getSession; never nullptr). For a job in another thread, which must keep the document alive
    /// (the decoding of an image, the rendering of Preview): the job holds the pointer, the GUI
    /// thread reads the document through the session as before.
    const PDFDocumentPointer& getDocumentPointer() const { return m_document; }
    PDFAppEditContentOptions* getOptions() const { return m_options; }
    PDFAppEditContentSelection* getSelection() const { return m_selection; }
    PDFAppEditContentToolController* getToolController() const { return m_toolController; }
    PDFAppEditContentPreview* getPreview() const { return m_preview; }

    /// The state object of a left tab (PDFAppEditContentTabEntry::createState), nullptr = the tab
    /// has none or is not registered
    QObject* getTabState(const QString& tabId) const;

    /// The service of a package (PDFAppEditContentServiceEntry::createService; the identifiers
    /// more files name: PDFAppEditContentServiceIds), which lives as long as the tool. nullptr =
    /// no entry of the identifier is registered, its entry has created no object, or the object
    /// is deleted already (inside of the destructor of the context: the services go first, in the
    /// reverse order of their registration, and a service is not found from the moment its own
    /// destruction begins). The caller casts it to the class of the package (qobject_cast) and
    /// keeps it only by QPointer.
    QObject* getService(const QString& serviceId) const;

    // ------------------------------------------------------------- the GUI and the parts (not owned; nullptr = none or gone)

    /// The GUI of the tool: its host (the window of a dialog, the key widget), its shell, its
    /// parameter model. Set by the GUI after it was attached; it also gives the model to the
    /// options. A test may leave it unset.
    void setGUI(PDFDocumentToolGUI* gui);
    PDFDocumentToolGUI* getGUI() const { return m_gui.data(); }

    /// The widget, to whose window the dialogs of the tool belong (the key widget of the host),
    /// nullptr without a GUI
    QWidget* getDialogParent() const;

    /// The canvas registers itself in its constructor; a second canvas replaces the first
    void setCanvas(PDFAppEditContentCanvas* canvas);
    PDFAppEditContentCanvas* getCanvas() const { return m_canvas.data(); }
    PDFAppEditContentScene* getScene() const;
    PDFAppEditContentView* getView() const;

    // ------------------------------------------------------------- page and edited container

    PDFInteger getPageCount() const;

    /// The page shown on the canvas, -1 before the first setPage
    PDFInteger getPageIndex() const { return m_pageIndex; }

    /// The key of the page shown (not valid before the first setPage)
    PDFContentContainerKey getPageKey() const;

    /// The node, whose children are edited now: the root of the page container, or the root of
    /// the innermost level of getIsolationPath. The tab Objects shows its subtree, the canvas
    /// dims the rest. Not valid before the first setPage; its node is not valid, while the
    /// container is not loaded yet (the root identifier is taken from the loaded container).
    PDFContentNodeReference getEditedRoot() const;

    /// The container being edited (of getEditedRoot) and its current version, nullptr while it
    /// loads or after it failed
    PDFContentContainerKey getContainerKey() const;
    PDFContentContainerPointer getContainer() const;

    /// The levels of the editing inside of groups, from the outermost; empty = the page itself
    const std::vector<PDFAppEditContentIsolationLevel>& getIsolationPath() const { return m_isolationPath; }

    /// Asks for another page (the tab Pages, an application command, the status bar): only emits
    /// pageRequested. The GUI of the tool (P14) applies the rules of zadani_gui.md 4.27 (typing
    /// ends, pending values are committed, the group is left, the selection cleared) and calls
    /// setPage. An index out of range is ignored.
    void requestPage(PDFInteger pageIndex);

    /// Shows the page: the state only (the isolation path is cleared, the container requested
    /// from the session when it is not loaded); emits pageChanged last. Called by P14 after its
    /// rules; nothing for the page shown already or an index out of range.
    void setPage(PDFInteger pageIndex);

    /// Replaces the levels (P43, stage E4, after its rules); emits containerChanged last
    void setIsolationPath(std::vector<PDFAppEditContentIsolationLevel> path);

    /// Asks to enter the node (a group, a form use, an object with a pattern cell: a double
    /// click, Enter, Enter Group of a card) / to leave \p levelCount levels (Leave, Esc, a
    /// double click on the dimmed page, a segment of the bar): only emits isolationRequested /
    /// leaveIsolationRequested (P43). Before stage E4 nobody listens: nothing happens.
    void requestIsolation(const PDFContentNodeReference& node);
    void requestLeaveIsolation(int levelCount);

    // ------------------------------------------------------------- status message of a part (stage E4)

    /// A part of a package (a tab, a service, an overlay) says what the status bar shows for its state - "Layer
    /// "Figures" · its 2 objects on this page are outlined", "Inside the form XObject "Revenue chart" · the rest of
    /// the page is dimmed · Esc leaves" - without a change of the GUI of the tool. One text per \p partId; an empty
    /// \p text takes the text of the part away. Of more parts with a text the one, which set its text last, is
    /// shown. \p isShownOverTools: the text is shown also while a tool other than Select is active or a drag of the
    /// tool Select runs (a drag of an object onto a layer); else only while the tool Select is idle - the text then
    /// stands in place of the text of the selection, and typing, a drag and the other tools say what they do. A
    /// part takes its text away, when its state ends (the level is left, the row loses the selection); the texts do
    /// not survive reloadDocument. Emits partStatusTextChanged last, when the shown texts may have changed.
    void setPartStatusText(const QString& partId, const QString& text, bool isShownOverTools);

    /// The text of the parts for the status bar: of the part, which set its text last, among those shown for the state
    /// of the tools (\p isSelectIdle: the tool Select is active and no drag of it runs); empty, when there is none
    QString getPartStatusText(bool isSelectIdle) const;

    // ------------------------------------------------------------- commands

    /// The model may be changed now: a page is shown, its container is loaded and not read-only,
    /// the preview is off, no run of the tool is in progress (setRunning), the session is not
    /// inside of a change and no operation blocks the document of the tab (PDFAppDocument::
    /// isBlockedByOperation of the document of the GUI: an operation, which blocks changes - the
    /// write of an overwrite of an assistant, a run of a tool, the marking of search results; a save
    /// never blocks - R32-1, R36-6; editingAllowedChanged follows its operationsChanged). The
    /// tools, the cards and the actions are disabled otherwise.
    bool isEditingAllowed() const;

    /// The one rule of the lock (R7-4; QE.8, RE-16): the selected nodes, which a command of the
    /// user may change - a command of a card, a drag of a row of the tree, an action of a menu and
    /// a gesture of the canvas all take their nodes from here, so a locked object is left alone
    /// everywhere. A node passes isNodeChangeable; the nodes keep the order of the selection (the
    /// key object of PDFAppEditContentSelection::getKeyNode is in the list exactly when it passes).
    /// The whole selection is taken (never a part of it: a cap of a card is a cap of what it shows,
    /// never of what its command changes, R7-1). Cost: the selection x the depth of the nodes
    /// (PDFContentContainer::MAXIMUM_DEPTH at most), one lookup of the lock per level.
    std::vector<PDFContentNodeReference> getChangeableSelection() const;

    /// The node may be changed by a command of the user: a node of the edited container
    /// (getContainer), inside of the edited root and not the root itself, not of the kind Opaque
    /// (its content is kept byte for byte), and neither the node nor one of its ancestors up to
    /// the edited root is locked (PDFContentEditSession::isNodeLocked: a locked group locks what
    /// it holds). False while the container is not loaded. The descendants are not asked: a lock
    /// protects an object from a direct selection and a direct command; a command on an unlocked
    /// group changes the group as a whole with a locked object inside of it (owner 2026-11-28).
    bool isNodeChangeable(const PDFContentNodeReference& node) const;

    /// The one policy of the complex page (zadani.md QE.10, 12.1; integration row 27): the
    /// container is complex above PDFAppEditContentScene::COMPLEX_PAGE_OBJECTS nodes or above
    /// PDFAppEditContentScene::COMPLEX_PAGE_PATH_SEGMENTS segments of its paths (the counts of
    /// PDFContentDisplay::getCounts, which the core keeps per version). The canvas (a drag shows
    /// the common outline) and the notice of the tool GUI both ask this.
    static bool isComplexPage(const PDFContentDisplayCounts& counts);

    // ------------------------------------------------------------- a new version of the document (zadani_gui.md 4.21)

    /// Loads the session again over \p document, a new version of the document of the tab, while
    /// the tool has no work ("a session without work is loaded again"; the GUI of the tool calls
    /// it from onDocumentChanged when the undo stack is clean and no value of a card is pending -
    /// with work the stale-document notice stays). Nothing for a retired context, a null document
    /// or the document of the session.
    ///
    /// In this order: the queued commands and actions are dropped, an open macro is closed; the
    /// selection and the node of the card Locked object are cleared, the active tool goes back to
    /// Select (its gesture and mode end); a new session over \p document replaces the old one
    /// (getSession, getDocumentPointer follow; a clean undo stack; the locks and hidden flags of
    /// the old session are gone - they belong to the nodes of the old version); the old session
    /// is disconnected and deleted from the event loop (its builds and their late results die
    /// with it - a build of the old session never reaches a holder of the new one). The page
    /// index stays (clamped to the pages of the new version), the isolation path is cleared, the
    /// container of the page is requested again. Then, each emission guarded (a slot may close the
    /// tool): sessionReplaced (every holder of a connection to the session connects to the new
    /// one), pageChanged (every part reads the page again: the scene, the tabs, the cards, the
    /// preview start over with new request numbers), editingAllowedChanged.
    void reloadDocument(PDFDocumentPointer document);

    /// Executes the command now (PDFContentEditSession::execute: one undo step, or a part of the
    /// open macro). \returns true = applied. A refused command leaves the model unchanged; its
    /// text is kept (getLastRefusalText) and commandRefused is emitted last (P14 shows the
    /// notice). Refused without calling the session: a null command, !isEditingAllowed(). Never
    /// call it from a slot of PDFContentEditSession::modelChanged, of QMenu::triggered, of an item
    /// view or from dropMimeData - use requestExecute there. The slots of the session run inside
    /// of the call: the tool may be closed when it returns (the caller guards itself).
    bool execute(const PDFContentCommandPointer& command);

    /// Executes the command from the event loop (in the order of the requests); a request of a
    /// context retired meanwhile is dropped. The result is told by the signals of the session or
    /// by commandRefused.
    void requestExecute(const PDFContentCommandPointer& command);

    /// The commands executed between the two calls are one undo step of the text (one gesture:
    /// a drag with a copy, a value given to the leaves of a multiple selection). Nested calls
    /// count; a macro left open is closed by retire.
    void beginMacro(const QString& text);
    void endMacro();

    /// The translated reason of the last refused command (empty after a command, which was applied)
    const QString& getLastRefusalText() const { return m_lastRefusalText; }

    /// Commits / discards the value of a field of a card, which the user has typed and not
    /// confirmed yet (zadani_gui.md 4.19): emits pendingEditsCommitRequested /
    /// pendingEditsDiscardRequested; a card with such a value executes its command in the slot
    /// (commit) or forgets the value (discard). Commit is called by P14 before Undo / Redo, a
    /// switch of the page, Apply and in retranslate (before the shell builds the parts again), by
    /// the tool controller before a switch of the tool. Discard is for a package, which drops the
    /// typed values deliberately (none in stage E1); at the end of the tool nobody discards - the
    /// connections of the retired cards are cut before the hooks run, each card forgets its value
    /// in its own retire hook (R3-9). Never called inside of a command.
    void commitPendingEdits();
    void discardPendingEdits();

    // ------------------------------------------------------------- modes

    /// Preview is on (zadani_gui.md 4.15): the editing is paused (isEditingAllowed is false), the
    /// canvas shows the picture of PDFAppEditContentPreview. Set by the action of the toolbar
    /// toggle and of the key P (P14) after commitPendingEdits; emits previewActiveChanged last.
    bool isPreviewActive() const { return m_isPreviewActive; }
    void setPreviewActive(bool isActive);

    /// A run of the tool is in progress (Apply Changes; PDFDocumentToolGUI::setContentEnabled
    /// of P14): the editing is paused; emits editingAllowedChanged last
    bool isRunning() const { return m_isRunning; }
    void setRunning(bool isRunning);

    /// The editing is about to stop: emits editingAboutToStop while the editing is still allowed
    /// (nothing otherwise). setPreviewActive(true) and setRunning(true) call it first; the GUI of
    /// the tool calls it before it takes the snapshot of the session for a run (the run reads the
    /// session before setRunning). A slot may execute a command (the editing is allowed) and may
    /// close the tool: the caller guards itself.
    void notifyEditingAboutToStop();

    // ------------------------------------------------------------- cards

    /// A card, which is shown on request (PDFAppEditContentCardIds: Keyboard, Grid and units,
    /// Locked object): the entry of the card reads it in isShown. Emits cardsChanged last.
    bool isCardRequested(const QString& cardId) const { return m_requestedCards.contains(cardId); }
    void setCardRequested(const QString& cardId, bool isRequested);

    /// The expanded state of a card section (not stored, zadani_gui.md 4.26; it survives the
    /// rebuild of the stack and of the panel). \p sectionId is the id of the card, or
    /// "<card>/<section>" of a card of more sections. No signal: the section itself changes it.
    bool isSectionExpanded(const QString& sectionId) const { return m_expandedSections.contains(sectionId); }
    void setSectionExpanded(const QString& sectionId, bool isExpanded);

    /// The node the card Locked object speaks about (a click on a locked object, zadani_gui.md
    /// 4.15 "-locked-click"); not valid = none. Set by the tool Select together with the request
    /// of the card; cleared by the next change of the selection (P11).
    const PDFContentNodeReference& getLockedClickNode() const { return m_lockedClickNode; }
    void setLockedClickNode(const PDFContentNodeReference& node);

    // ------------------------------------------------------------- the selection of the tab Structure (stage E5)

    /// What is selected in the tab Structure (PDFAppEditContentStructureSelection). It lives BESIDE the selection of
    /// content objects, and only one of the two is not empty:
    ///   - setStructureSelection of elements or of the artifacts first clears the selection of content objects (the
    ///     cards of the tag stand instead of the cards of the selection, the tab Objects and the canvas show no
    ///     selected object; the canvas outlines the content of the tag - PDFContentTagging::getNodesOfElement - by
    ///     an overlay of P52b, which is no selection);
    ///   - a change of the selection of content objects to one, which is not empty (a click on the canvas, the tab
    ///     Objects, Select on Page of a card), clears the structure selection.
    /// Who forgets it: the context itself - an element, which the structure model of the session does not have any
    /// more or has removed (Undo of AddTag, DeleteTag, a model replaced by structureLoaded), leaves the selection
    /// when the session tells modelChanged with isStructureChanged or structureLoaded; reloadDocument clears it
    /// before the session is replaced. The tab (P52a) and the cards (P52b) only read it and follow
    /// structureSelectionChanged; a card, which removed or added a tag by a command, sets the new selection itself
    /// after the command (PDFContentStructureCommands::getAddedTag).
    const PDFAppEditContentStructureSelection& getStructureSelection() const { return m_structureSelection; }

    /// Sets the structure selection. The elements, which the model of the session does not have (no model, out of
    /// range, removed, the root), and the repeated ones are dropped; elements without any left are None. Nothing
    /// happens for an equal selection. Emits structureSelectionChanged and then cardsChanged, last (the caller
    /// guards itself: a slot may close the tool).
    void setStructureSelection(const PDFAppEditContentStructureSelection& selection);

    /// A tab of the left panel takes a drop of content objects at the global position
    /// (PDFAppEditContentTabEntry::isNodesDropTargetAt of every tab entry of the registry). The tool Select asks
    /// while it moves the selection: over such a place the move becomes a drag of the objects.
    bool isNodesDropTargetAt(const QPoint& globalPosition) const;

    // ------------------------------------------------------------- requests, which another package answers

    /// Shows / hides a notice: only emits noticeRequested / noticeHideRequested (P14)
    void showNotice(const PDFAppEditContentNoticeRequest& request);
    void hideNotice(const QString& noticeId);

    /// Opens the menu \p menuId of the registry (PDFAppEditContentMenuIds: CONTEXT for the
    /// selection on the canvas and in the tab Objects, LAYER_ROW of the tab Layers, TAG_ROW of the
    /// tab Structure) at the global position: only emits contextMenuRequested (P12,
    /// pdfappeditcontentmenus.*, opens it). Nothing for an empty menu id.
    void requestContextMenu(const QString& menuId, const QPoint& globalPosition);

    /// Runs an action of the registry from the event loop: PDFAppEditContentActionEntry::trigger
    /// (or triggerChoice with \p choiceId) is called by a queued slot, when the action is still
    /// visible and enabled then and the context is not retired. \returns false for an unknown
    /// action (nothing is queued). The one way a menu row, a shortcut, a canvas key and a button
    /// of a card start an action.
    bool triggerAction(const QString& actionId, const QString& choiceId = QString());

    // ------------------------------------------------------------- commands of the application routed to the tool (zadani_gui.md 4.20, way 2)
    //
    // While the canvas of the tool is shown, the window asks the tool about its commands (the
    // menu, the shortcuts of the scopes Window and Document, the status bar, MCP):
    // PDFAppDocumentTab -> PDFAppToolDocumentPage -> PDFDocumentToolShell -> the GUI of the tool,
    // whose getDocumentCommandState / handleDocumentCommand only call these two functions. The
    // shortcuts of the scope Canvas (Ctrl+A / C / X / V, Delete) never reach the tool canvas: the
    // view of the tool (P11) turns such a key press into handleApplicationCommand of the same
    // command (pe1_skeleton_notes.md 8.2). Undo, Redo, Save and Save As stay with the shell
    // (PDFAppEditContentKeyTable::getShellCommandIds: NotHandled here).

    /// The state of the command of the application for the tool: the active tool is asked first
    /// (PDFAppEditContentTool::getApplicationCommandState: typing answers Select All, Copy, ...),
    /// then the action entry, which answers the command (PDFAppEditContentRegistry::
    /// findActionByApplicationCommand): Enabled when it is visible and enabled now, Disabled
    /// otherwise (the default isEnabled of an entry is isEditingAllowed, so the command is disabled
    /// during Preview and a run; an entry like the zoom, which acts in Preview, says so in its own
    /// isEnabled). An answer of the tool is Disabled while !isEditingAllowed(). NotHandled when
    /// neither answers - the application acts as without the tool ("hidden, not disabled") - and
    /// for the commands of the shell. Cheap, no side effects (asked about every command of the
    /// application at each change of the state of the shell).
    PDFAppToolCommandState getApplicationCommandState(const QString& commandId) const;

    /// Handles the command, when getApplicationCommandState is Enabled now: it is queued like
    /// triggerAction and runs from the event loop - the state is asked again then, the active tool
    /// takes it (PDFAppEditContentTool::handleApplicationCommand) when it answers Enabled, else the
    /// entry is triggered. \returns the command was taken (queued); false = it is not the tool's
    /// now (nothing is queued).
    bool handleApplicationCommand(const QString& commandId);

Q_SIGNALS:
    /// requestPage
    void pageRequested(pdf::PDFInteger pageIndex);

    /// The shown page changed (setPage); the edited root changed with it (no containerChanged).
    /// Also emitted by reloadDocument for the same page index (the page of a new version).
    void pageChanged(pdf::PDFInteger pageIndex);

    /// reloadDocument has replaced the session (getSession is another object now; the old one is
    /// disconnected and deleted from the event loop): an object, which connected to the signals
    /// of the session (modelChanged, editorStateChanged, containerLoaded, ...), connects to the
    /// new getSession() in its slot; pageChanged follows right after it. A new signal, because no
    /// existing one can tell a holder of a connection to the old session.
    void sessionReplaced();

    /// The edited root changed without a change of the page (setIsolationPath), or the container
    /// of the edited root was loaded or failed to load (getContainer changed between nullptr and a
    /// container). A new version of the loaded container by a command is told by the session
    /// (modelChanged), not here.
    void containerChanged();

    /// requestIsolation / requestLeaveIsolation
    void isolationRequested(const pdf::PDFContentNodeReference& node);
    void leaveIsolationRequested(int levelCount);

    /// Stage E4: the status message of a part was set or taken away (setPartStatusText)
    void partStatusTextChanged();

    /// A command was refused (execute, requestExecute); the text is translated
    void commandRefused(const QString& text);

    /// isEditingAllowed may have changed (the preview, a run, the container, the page)
    void editingAllowedChanged();

    /// commitPendingEdits / discardPendingEdits (the cards connect by PDFDeferredDeletion::connect)
    void pendingEditsCommitRequested();
    void pendingEditsDiscardRequested();

    /// notifyEditingAboutToStop: Preview or a run follows, the editing is still allowed in the
    /// slot. Unlike pendingEditsCommitRequested (before Undo, a switch of the tool or of the page,
    /// a change of the language - steps, which do not stop the editing) it says that nothing can
    /// be edited afterwards: a typed text left empty is deleted here.
    void editingAboutToStop();

    /// setPreviewActive
    void previewActiveChanged(bool isActive);

    /// The set of the requested cards or the node of the card Locked object changed; stage E5: also the structure
    /// selection (right after structureSelectionChanged) - the stack asks the entries again
    void cardsChanged();

    /// Stage E5: getStructureSelection changed (setStructureSelection, or the context dropped elements the model
    /// has no more)
    void structureSelectionChanged();

    /// showNotice / hideNotice
    void noticeRequested(const pdf::PDFAppEditContentNoticeRequest& request);
    void noticeHideRequested(const QString& noticeId);

    /// requestContextMenu: the menu of the registry and the global position
    void contextMenuRequested(const QString& menuId, const QPoint& globalPosition);

protected:
    /// The hook of PDFDeferredDeletion::retire: the queued commands and actions are dropped, an
    /// open macro is closed, the builds of the session are left to its destructor. Emits nothing.
    virtual void retire() override;

private:
    /// A queued action (triggerAction) or a queued command of the application
    /// (handleApplicationCommand: \p actionId is the id of the command then)
    struct QueuedAction
    {
        QString actionId;
        QString choiceId;
        bool isApplicationCommand = false;
    };

    void runApplicationCommand(const QString& commandId);

    void onQueuedCommands();
    void onQueuedActions();

    /// An operation of the document of the tab started or ended: isEditingAllowed reads it (R32-1)
    void onDocumentOperationsChanged();
    void onContainerLoaded(const pdf::PDFContentContainerKey& key);
    void onContainerFailed(const pdf::PDFContentContainerKey& key, const QString& errorText);

    /// Stage E5, the structure selection: the selection of content objects changed (one, which is not empty, clears
    /// the structure selection); the session changed its structure model (the elements it has no more are dropped)
    void onObjectSelectionChanged();
    void onSessionModelChanged(const pdf::PDFContentChange& change);
    void onSessionStructureLoaded();

    /// The elements of \p selection the structure model of the session has (not removed, not the root, each once)
    PDFAppEditContentStructureSelection getValidStructureSelection(const PDFAppEditContentStructureSelection& selection) const;

    /// Stores the selection, when it differs, and emits structureSelectionChanged and cardsChanged last
    void applyStructureSelection(PDFAppEditContentStructureSelection selection);

    /// The connections of the context to the session (the constructor, reloadDocument)
    void connectSession();

    const PDFAppEditContentRegistry* m_registry = nullptr;
    PDFDocumentPointer m_document;                              ///< The document of the session
    PDFCMSPointer m_cms;                                        ///< The color management of the session (reloadDocument)
    PDFContentEditSession* m_session = nullptr;                 ///< A child
    PDFAppEditContentOptions* m_options = nullptr;              ///< A child
    PDFAppEditContentSelection* m_selection = nullptr;          ///< A child
    PDFAppEditContentToolController* m_toolController = nullptr;    ///< A child
    PDFAppEditContentPreview* m_preview = nullptr;              ///< A child
    std::map<QString, QPointer<QObject>> m_tabStates;           ///< Children (the tab entries created them)
    std::vector<std::pair<QString, QPointer<QObject>>> m_services;  ///< Children (the service entries created them), in the order of their creation
    QPointer<PDFDocumentToolGUI> m_gui;
    QPointer<PDFAppEditContentCanvas> m_canvas;
    PDFInteger m_pageIndex = -1;
    std::vector<PDFAppEditContentIsolationLevel> m_isolationPath;

    /// A status message of a part (setPartStatusText); in the order, in which the parts set them
    struct PartStatus
    {
        QString partId;
        QString text;
        bool isShownOverTools = false;
    };
    std::vector<PartStatus> m_partStatuses;

    std::vector<PDFContentCommandPointer> m_queuedCommands;
    std::vector<QueuedAction> m_queuedActions;
    QString m_lastRefusalText;
    QSet<QString> m_requestedCards;
    QSet<QString> m_expandedSections;
    PDFContentNodeReference m_lockedClickNode;
    PDFAppEditContentStructureSelection m_structureSelection;  ///< Stage E5 (getStructureSelection)
    int m_macroDepth = 0;
    bool m_isPreviewActive = false;
    bool m_isRunning = false;
    bool m_isCommandsQueued = false;    ///< onQueuedCommands is posted
    bool m_isActionsQueued = false;     ///< onQueuedActions is posted
};

/// The geometry of the nodes as the written content draws them now (pe1_skeleton_notes.md 11,
/// R3-2): the one policy, by which the frame of the selection and the hit test of the canvas
/// (P11), the card Position and size and the alignment of Arrange (P13) get the box of a node, so
/// that they never disagree. getNodeBoundingBox is the query of the core
/// (PDFContentContainer::getDrawnBoundingBox, R12-4: one place for the box of a node under its
/// override, the cover check of Merge Texts uses it too); the policy below is that of the core.
///
/// The box of the tree builder (PDFContentNode::getBoundingBox) is the box of the node in the
/// default space of its container as it was read: a command, which moves the node (Transform),
/// changes only its override, never that box. So a leaf is mapped by its effective override
/// (PDFContentContainer::getEffectiveOverride: its own override and the overrides of its
/// ancestors, composed by the core): a Path exactly (its path under the matrix of the override and
/// of its state), every other leaf (an image, a shading, a form use = its /BBox under its /Matrix,
/// a text object as a whole, an opaque node with a known box) by mapping its box. A Root, a Group
/// and a MarkedContent are the union of their children. A node without a box (a state run, a
/// marked point, an opaque node the builder could not measure, a path without points) adds
/// nothing. Boxes of the stroke width and of the glyph outlines beyond their advance are not
/// added (the box of the builder neither).
///
/// Bounds (hostile input): the walk over the children of a group is limited by
/// PDFContentContainer::MAXIMUM_DEPTH + 2 levels (deeper content adds the box of the builder of
/// the node at the limit) and visits every node once (a tree); each leaf asks the core for its
/// effective override, which costs the depth of the leaf. The walk over the isolation path visits
/// each level once.
///
/// Threads: any thread for getNodeBoundingBox (the container is immutable); the others read the
/// session and the context, GUI thread.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppEditContentGeometryHelper
{
public:
    PDFAppEditContentGeometryHelper() = delete;

    /// The box of the node in the default space of its container, as the content draws it now (see
    /// the class). \returns an empty (null) rectangle for an unknown node and for a node without a
    /// box
    static QRectF getNodeBoundingBox(const PDFContentContainer& container, PDFContentNodeId nodeId);

    /// The matrix from the default space of the container of \p key to the default space of the
    /// page, through the levels of the isolation path from the innermost one (zadani_gui.md 4.16):
    /// a level of a form maps by the /Matrix of the form (PDFContentContainer::getMatrix), then by
    /// the matrix, with which the content draws its use (the effective override and the state of
    /// the entry node); a level of a pattern cell maps by the /Matrix of the pattern only (pattern
    /// space -> the default space of the content, which uses it; ISO 32000-2, 8.7.3.1); a group of
    /// the same container changes nothing. Identity for the page itself. \returns no value, when
    /// the container is not on the path, or a container on the way is not loaded or has no entry
    /// node any more
    static std::optional<QTransform> getContainerToPageMatrix(const PDFContentEditSession& session,
                                                              const PDFContentContainerKey& key,
                                                              const std::vector<PDFAppEditContentIsolationLevel>& isolationPath);

    /// The box of the node in the default space of the page shown by the context (through its
    /// isolation path); empty (null) for no context, a container not loaded, an unknown node, a
    /// node without a box and a container off the path. PDFAppEditContentSelection::getBoundingBox
    /// is the union of these boxes.
    static QRectF getPageBoundingBox(const PDFAppEditContentContext* context, const PDFContentNodeReference& node);
};

}   // namespace pdf

Q_DECLARE_METATYPE(pdf::PDFAppEditContentNoticeRequest)

#endif // PDFAPPEDITCONTENTCONTEXT_H
