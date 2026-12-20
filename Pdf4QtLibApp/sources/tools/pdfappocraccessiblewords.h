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

#ifndef PDFAPPOCRACCESSIBLEWORDS_H
#define PDFAPPOCRACCESSIBLEWORDS_H

#include "pdfappglobal.h"
#include "pdfglobal.h"

#include <QObject>
#include <QPointer>
#include <QtGlobal>

#include <compare>
#include <map>
#include <unordered_map>
#include <vector>

class QAccessibleInterface;

namespace pdf
{

class PDFAppOcrCanvasPart;
class PDFAppOcrCanvasView;
struct PDFAppOcrAccessibleObject;

/// THE WORDS OF THE CANVAS FOR A SCREEN READER (stage O3, build B6; the contract of PDFAppOcrAccessibleSource in
/// pdfappocrcanvas.h). Written for this tool after the model of the canvas of Edit Content (stage E6.5), much smaller:
///
///  - THE CANVAS: the view of the canvas (PDFAppOcrCanvasView) has an accessible interface of its own (the factory
///    of this file, installFactory), Qt's interface of the widget whose children are first the regions (stage O4) and
///    the words of the shown page - the objects 1 .. n of the source of the canvas part (PDFAppOcrCanvasPart::
///    getObject; the object 0 is the page itself, the canvas) in the reading order, at most PDFAppOcrAccessibleSource::
///    MAXIMUM_OBJECTS - 1 of them - then the child widgets Qt lists (the popup at the word while it is open). childAt
///    finds the word under a point of the screen, else the smallest region; focusChild is the selected region, else
///    the current word of the review cursor, while the view has the focus.
///  - A WORD: role StaticText; the name is its text - ALSO without the permission CopyContent: ISO 32000-2 Table 22,
///    bit 5 says that for the limited purpose of providing the content to assistive technology a reader should
///    behave as if the bit was set, and bit 10 (extraction for accessibility) is not used any more (a reader ignores
///    it); the accessible objects of Edit Content give the text of the document to a client with no check of the
///    permission either. The description is its confidence and state in words (PDFAppOcrCanvasPart::
///    getWordDescription). The rectangle is its box on the screen (each edge rounded, at least 1 pixel). The states:
///    focusable, selected (the current word of the cursor), focused (selected and the view has the focus), editable
///    (the page may be edited: PDFOCRReviewEdits::getPageEditGuard) or readOnly, offscreen outside of the viewport.
///    No action, no text interface (the review panel and the popup edit the word).
///  - IDENTITY: the page, the revision of the state and the word id. An interface is valid while the canvas is live
///    (the view and the part exist, the part is not retired) and its word is in the list of now; a correction of the
///    word keeps it, a new page, a new revision or the word gone ends it.
///  - EVENTS (only while QAccessible::isActive(), from ONE queued turn, never inside of a slot or a call of a
///    client): ONE ObjectReorder of the canvas after the list changed (a page, a result, a revision - not one per
///    word), ONE Focus of the child of the current word when it changed while the view has the focus.
///  - LIFETIME: an interface of a word is created when a client asks for it and registered (Qt's cache owns it); it
///    is deleted at the end of a turn when its identity is not valid any more, and every one of them in the
///    destructor of the holder - a child of the view, so NO INTERFACE OF A WORD OUTLIVES ITS CANVAS. An interface
///    holds the holder by QPointer and its identity only.
///
/// Bounds: the list is the source's (2 000 objects at most); the index of a word by its id is a table made once per
/// list (linear in the words of the page); childAt walks the list once. GUI thread.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrAccessibleWords : public QObject
{
    Q_OBJECT

private:
    using BaseClass = QObject;

public:
    /// The holder of the view (a child of it); the part is the source of the objects
    explicit PDFAppOcrAccessibleWords(PDFAppOcrCanvasPart* part, PDFAppOcrCanvasView* view);
    virtual ~PDFAppOcrAccessibleWords() override;

    /// Installs the factory of the interface of the view once for the application (nothing without accessibility)
    static void installFactory();

    /// The holder of a view (nullptr = none)
    static PDFAppOcrAccessibleWords* get(const QObject* view);

    /// The canvas is live: the view and the part exist, the part is not retired, the holder is not being destroyed
    bool isLive() const;

    // ------------------------------------------------------------------ the list (the canvas interface asks)

    /// The words of the shown page (0 when the canvas is not live)
    int getWordCount() const;

    /// The index of the word in the list (-1 = not in it)
    int getWordIndex(PDFInteger pageIndex, quint64 revision, int wordId) const;

    /// The object of the source of the index of the list
    PDFAppOcrAccessibleObject getWordObject(int index) const;

    /// The interface of the word of the index (created at the first question; nullptr out of range)
    QAccessibleInterface* getChild(int index);

    /// The index of the current word of the cursor in the list (-1 = none)
    int getCurrentWordIndex() const;

    // ------------------------------------------------------------------ the regions (stage O4)

    /// THE REGIONS OF THE SHOWN PAGE (the objects 1 .. getRegionObjectCount() of the source, before the words): the
    /// first children of the canvas. A region: role Grouping, the name of the region, the description of its type and
    /// own settings, its rectangle, Selected (the selected region of the regions part) and Focused (selected and the
    /// view has the focus) - the selected region is the focused child of the canvas. Identity: the page, the revision
    /// and the region id; a change of the region keeps it, the region gone ends it.
    int getRegionCount() const;
    int getRegionIndex(PDFInteger pageIndex, quint64 revision, int regionId) const;
    PDFAppOcrAccessibleObject getRegionObject(int index) const;
    QAccessibleInterface* getRegionChild(int index);

    /// The index of the selected region in the list (-1 = none)
    int getSelectedRegionIndex() const;

    /// The selected region changed: a turn is queued (ONE Focus event of its child while the view has the focus)
    void regionSelectionChanged();

    PDFAppOcrCanvasPart* getPart() const { return m_part.data(); }
    PDFAppOcrCanvasView* getView() const { return m_view.data(); }

    /// The page and the revision of the list of now
    PDFInteger getPageIndex() const;
    quint64 getRevision() const;

    // ------------------------------------------------------------------ from the canvas part

    /// The words of the page changed (a page, a result, a revision): a turn is queued
    void listChanged();

    /// The current word of the cursor changed: a turn is queued
    void currentWordChanged();

    // ------------------------------------------------------------------ the seams of the tests

    int getCreatedInterfaceCount() const { return m_createdInterfaceCount; }
    int getLiveInterfaceCount() const { return int(m_records.size()); }
    int getReorderEventCount() const { return m_reorderEventCount; }
    int getFocusEventCount() const { return m_focusEventCount; }

private:
    struct Identity
    {
        PDFInteger pageIndex = -1;
        quint64 revision = 0;
        int wordId = 0;             ///< The word, or the region of a region
        bool isRegion = false;

        auto operator<=>(const Identity&) const = default;
    };

    void queueTurn();
    void onTurn();

    /// The tables word id -> index and region id -> index of the lists of now (made again when the lists changed)
    void updateIndex() const;

    /// The interfaces of identities that are not valid any more are deleted (all when \p isAll)
    void deleteDeadInterfaces(bool isAll);

    /// The interface of an identity (created at the first question and registered)
    QAccessibleInterface* getInterface(const Identity& identity);

    QPointer<PDFAppOcrCanvasPart> m_part;
    QPointer<PDFAppOcrCanvasView> m_view;
    std::map<Identity, unsigned int> m_records;                 ///< Identity -> QAccessible::Id (bounded by the asked objects)
    mutable std::unordered_map<int, int> m_indexOfWord;         ///< Word id -> index (bounded by the list)
    mutable std::unordered_map<int, int> m_indexOfRegion;       ///< Region id -> index (bounded by the list)
    bool m_isRegionSelectionChanged = false;
    mutable PDFInteger m_indexPage = -1;
    mutable quint64 m_indexRevision = 0;
    mutable quint64 m_indexVersion = 0;
    mutable bool m_isIndexValid = false;
    bool m_isTurnQueued = false;
    bool m_isListChanged = false;
    bool m_isCurrentWordChanged = false;
    bool m_isDestroying = false;
    int m_createdInterfaceCount = 0;
    int m_reorderEventCount = 0;
    int m_focusEventCount = 0;

    friend class PDFAppOcrAccessibleWord;
};

}   // namespace pdf

#endif // PDFAPPOCRACCESSIBLEWORDS_H
