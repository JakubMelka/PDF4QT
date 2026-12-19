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

#ifndef PDFAPPOCRREVIEWFIELD_H
#define PDFAPPOCRREVIEWFIELD_H

#include "pdfappglobal.h"
#include "pdffluentwidgets.h"

#include <QString>

class QContextMenuEvent;
class QKeyEvent;
class QMouseEvent;

namespace pdf
{

/// A FIELD OF THE WORD OF THE REVIEW (the fields Text and Line of frames convert-ocr-review 59 and
/// -review-keyboard 60): a line edit of the library, which gives no recognized text away while the
/// document does not allow copying its content (PDFOCRReviewEdits::getCopyTextGuard, decision D of the
/// owner): Copy and Cut do nothing (the keys, the context menu - its items disabled with the reason as
/// their tooltip), no drag starts from it (dragEnabled stays off) and no selection reaches the selection
/// clipboard. The keys of the review (Enter, Ctrl+Right, ...) are handled by the part, which filters the
/// events of the field. The field writes nothing by itself: its text goes into the document only by an
/// explicit confirmation of the part (Enter or a button), never on a loss of the focus.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrReviewField : public PDFLineEdit
{
    Q_OBJECT

private:
    using BaseClass = PDFLineEdit;

public:
    explicit PDFAppOcrReviewField(QWidget* parent);
    virtual ~PDFAppOcrReviewField() override;

    /// The reason why no text may leave the field; empty = copying is allowed
    const QString& getCopyRefusal() const { return m_copyRefusal; }
    void setCopyRefusal(const QString& reason);

    bool isCopyAllowed() const { return m_copyRefusal.isEmpty(); }

    /// The tooltip of a refused Copy / Cut item: "Copy – not available: <reason>"
    static QString getRefusedItemText(const QString& item, const QString& reason);

protected:
    virtual void keyPressEvent(QKeyEvent* event) override;
    virtual void mouseReleaseEvent(QMouseEvent* event) override;
    virtual void mouseDoubleClickEvent(QMouseEvent* event) override;
    virtual void contextMenuEvent(QContextMenuEvent* event) override;
    virtual bool event(QEvent* event) override;

private:
    /// The platform copies a selection of the field into its selection clipboard (X11): taken back while
    /// copying is refused
    void clearSelectionClipboard();

    QString m_copyRefusal;
};

}   // namespace pdf

#endif // PDFAPPOCRREVIEWFIELD_H
