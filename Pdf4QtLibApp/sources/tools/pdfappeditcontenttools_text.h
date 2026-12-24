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

#ifndef PDFAPPEDITCONTENTTOOLS_TEXT_H
#define PDFAPPEDITCONTENTTOOLS_TEXT_H

#include "pdfappeditcontenttools.h"
#include "pdfappglobal.h"

#include <QCoreApplication>
#include <QPointF>

namespace pdf
{

class PDFAppEditContentRegistry;
class PDFAppEditContentTextEditor;
class PDFContentTextModel;

// Edit Content, stage E2, package P22 (text on the canvas). Plan: zadani_gui.md 4.16 (the tool
// Text), 4.17 (typing); pe2_packages.md, the note P22. The tools Text
// (PDFAppEditContentToolIds::TEXT, the key T) and typing (TEXT_EDIT, a mode; isEditorOf a text
// object, so the double click and Enter of Select reach it through the registry). The tool
// classes are private to the .cpp or declared here by the package.

/// Typing in a text (PDFAppEditContentToolIds::TEXT_EDIT, a mode): started by a double click or
/// Enter of Select on a text object (PDFAppEditContentToolEntry::isEditorOf), with the text as its
/// target. Its activation begins typing (PDFAppEditContentTextEditor::beginTyping, the caret at the
/// pointer when it is over the text, else at the end); a text, which cannot be edited, stays only
/// selected (the notice says why) and the tool returns to Select from the event loop. Esc ends
/// typing and returns to Select; the routed commands Select All, Copy, Cut, Paste and Delete act
/// on the characters (getApplicationCommandState). Mode label "Typing in the text".
///
/// Threads and ownership: a tool of the controller (GUI thread); it finds the controller of
/// typing by the context at every call (a service, PDFAppEditContentServiceIds::TEXT_EDITOR).
class PDF4QTLIBAPPSHARED_EXPORT PDFAppEditContentTextEditTool : public PDFAppEditContentTool
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppEditContentTextEditTool)

public:
    explicit PDFAppEditContentTextEditTool(PDFAppEditContentContext* context);
    virtual ~PDFAppEditContentTextEditTool() override;

    virtual void activate(const PDFAppEditContentToolRequest& request) override;
    virtual void deactivate() override;
    virtual bool keyPress(QKeyEvent* event) override;
    virtual bool cancel() override;
    virtual QString getStatusText() const override;
    virtual QString getModeLabel() const override;
    virtual QCursor getCursor(const QPointF& scenePoint) const override;
    virtual PDFAppToolCommandState getApplicationCommandState(const QString& commandId) const override;
    virtual void handleApplicationCommand(const QString& commandId) override;

    /// The status text of typing (shared by the tool Text while it types in a new text)
    static QString getTypingStatusText(const PDFAppEditContentTextEditor* editor);

    /// The font of an item with the name of its font resource (R11-16, frame -text-no-unicode:
    /// "Calibri (F2)"); the name alone without a resource, empty for an item out of the model
    static QString getGlyphFontName(const PDFContentTextModel& model, size_t item);

private:
    PDFAppEditContentTextEditor* getEditor() const;
};

/// The tool Text (T; zadani_gui.md 4.16, frame -text-new-box): a click begins a new line at the
/// point, a drag a block of the dragged width, whose lines wrap; the first typed character makes
/// the text object (AddText) and typing goes on in it (the tool stays shown in the toolbar, no mode
/// label). Enter without a new text begins a line in the middle of the visible part (zadani_gui.md
/// 4.23). Esc ends the text; the end of the text ends the gesture (Select, unless Multiple).
class PDF4QTLIBAPPSHARED_EXPORT PDFAppEditContentTextTool : public PDFAppEditContentTool
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppEditContentTextTool)

public:
    explicit PDFAppEditContentTextTool(PDFAppEditContentContext* context);
    virtual ~PDFAppEditContentTextTool() override;

    virtual void deactivate() override;
    virtual void mousePress(QMouseEvent* event, const QPointF& scenePoint) override;
    virtual void mouseMove(QMouseEvent* event, const QPointF& scenePoint) override;
    virtual void mouseRelease(QMouseEvent* event, const QPointF& scenePoint) override;
    virtual bool keyPress(QKeyEvent* event) override;
    virtual std::vector<PDFAppToolKey> getPageKeys() const override;
    virtual bool cancel() override;
    virtual bool isDragActive() const override;
    virtual QString getStatusText() const override;
    virtual QCursor getCursor(const QPointF& scenePoint) const override;
    virtual void paint(QPainter* painter, const PDFAppEditContentToolPaintContext& paintContext) const override;
    virtual QRectF getPreviewRectangle(qreal pixelSize) const override;
    virtual PDFAppToolCommandState getApplicationCommandState(const QString& commandId) const override;
    virtual void handleApplicationCommand(const QString& commandId) override;

    /// The rectangle of the drag in progress (empty = none)
    QRectF getDragRectangle() const;

private:
    PDFAppEditContentTextEditor* getEditor() const;

    bool m_isPressed = false;
    QPointF m_pressPoint;
    QPointF m_currentPoint;
};

/// The entries of this file for the registry
class PDF4QTLIBAPPSHARED_EXPORT PDFAppEditContentTextTools
{
public:
    PDFAppEditContentTextTools() = delete;

    /// The tools Text and typing, the actions Convert to Paths, Merge Texts and Split Text (the
    /// context menu, group PDFAppEditContentMenuIds::GROUP_CONVERT)
    static void registerParts(PDFAppEditContentRegistry* registry);
};

}   // namespace pdf

#endif // PDFAPPEDITCONTENTTOOLS_TEXT_H
