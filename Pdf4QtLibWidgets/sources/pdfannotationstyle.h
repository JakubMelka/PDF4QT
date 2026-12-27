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

#ifndef PDFANNOTATIONSTYLE_H
#define PDFANNOTATIONSTYLE_H

#include "pdfwidgetsglobal.h"
#include "pdfglobal.h"

#include <QColor>
#include <QObject>
#include <QString>

namespace pdf
{

/// Style of a newly created annotation. Not all items are used by all annotation
/// tools - for example a text markup annotation uses the stroke color only.
struct PDF4QTLIBWIDGETSSHARED_EXPORT PDFAnnotationStyle
{
    bool operator==(const PDFAnnotationStyle&) const = default;

    /// Color of the stroke (or the color of the text markup / redaction)
    QColor strokeColor = Qt::red;

    /// Color of the fill. Invalid color means, that the shape is not filled.
    QColor fillColor = QColor();

    /// Width of the pen used for the stroke
    PDFReal penWidth = 1.0;
};

/// Storage of the annotation styles. The application installs its storage by
/// PDFAnnotationStyleSettings::setStorage (it keeps the styles in its database);
/// without it nothing is stored. The storage is called in the thread of the
/// user interface only. Values returned by a storage are untrusted: the caller
/// (PDFAnnotationStyleSettings::getStyle) bounds them.
class PDF4QTLIBWIDGETSSHARED_EXPORT PDFAnnotationStyleStorage
{
public:
    virtual ~PDFAnnotationStyleStorage();

    /// Returns the style stored for the style id, or \p defaultStyle, when nothing
    /// is stored (also for a damaged stored value).
    /// \param styleId Style identifier
    /// \param defaultStyle Style used, when nothing is stored yet
    virtual PDFAnnotationStyle getStyle(const QString& styleId, const PDFAnnotationStyle& defaultStyle) const = 0;

    /// Stores the style for the style id
    /// \param styleId Style identifier
    /// \param style Style to be stored
    virtual void setStyle(const QString& styleId, const PDFAnnotationStyle& style) = 0;
};

/// Persistent storage of annotation styles. Each annotation tool (or a group of
/// tools, which logically share the style, such as the shape tools) uses
/// its own style identified by a style id. Styles are stored in the storage
/// installed by setStorage, so the user's
/// choice is remembered across the restarts of the application, and it is not
/// reset when the user switches between the tools.
class PDF4QTLIBWIDGETSSHARED_EXPORT PDFAnnotationStyleSettings
{
public:
    /// Identifiers of the persisted styles. Tools using the same identifier
    /// share the style.
    static constexpr QLatin1String STYLE_HIGHLIGHT = QLatin1String("Highlight");
    static constexpr QLatin1String STYLE_UNDERLINE = QLatin1String("Underline");
    static constexpr QLatin1String STYLE_SQUIGGLY = QLatin1String("Squiggly");
    static constexpr QLatin1String STYLE_STRIKEOUT = QLatin1String("StrikeOut");
    static constexpr QLatin1String STYLE_SHAPE = QLatin1String("Shape");
    static constexpr QLatin1String STYLE_FREEHAND = QLatin1String("Freehand");

    /// Returns the style stored for the given style id. If no style has been
    /// stored yet (or no storage is installed), then \p defaultStyle is returned.
    /// \param styleId Style identifier
    /// \param defaultStyle Style used, when nothing is stored yet
    static PDFAnnotationStyle getStyle(const QString& styleId, const PDFAnnotationStyle& defaultStyle);

    /// Stores the style for the given style id (nothing, if no storage is installed).
    /// \param styleId Style identifier
    /// \param style Style to be stored
    static void setStyle(const QString& styleId, const PDFAnnotationStyle& style);

    /// Installs the storage of the styles (not owned; the caller removes it by
    /// setStorage(nullptr) before it is destroyed).
    /// \param storage Storage, or nullptr
    static void setStorage(PDFAnnotationStyleStorage* storage);

    /// Returns the installed storage, nullptr when none is installed
    static PDFAnnotationStyleStorage* getStorage();

    /// Bounds a style read from a storage: an invalid stroke color is replaced by the
    /// stroke color of \p defaultStyle, the pen width is bounded to 0 - 100 (a non finite
    /// width is the width of \p defaultStyle), the colors are made opaque.
    /// \param style Style read from a storage
    /// \param defaultStyle Default style
    static PDFAnnotationStyle boundStyle(PDFAnnotationStyle style, const PDFAnnotationStyle& defaultStyle);

    /// Maximal pen width of a style
    static constexpr PDFReal MAXIMUM_PEN_WIDTH = 100.0;

private:
    static PDFAnnotationStyleStorage* s_storage;
};

/// Manages the annotation style of a single tool - it loads and stores the style
/// in the storage of the application (PDFAnnotationStyleSettings). All annotation
/// tools use this class; the application shows the style in its tool bar and sets
/// it by setStyle.
class PDF4QTLIBWIDGETSSHARED_EXPORT PDFAnnotationStyleManager : public QObject
{
    Q_OBJECT

private:
    using BaseClass = QObject;

public:
    /// Creates the style manager.
    /// \param parent Parent object (the tool)
    /// \param defaultStyle Style used, when nothing is stored yet
    /// \param styleId Identifier of the persisted style
    explicit PDFAnnotationStyleManager(QObject* parent,
                                       PDFAnnotationStyle defaultStyle,
                                       QString styleId);

    const PDFAnnotationStyle& getStyle() const { return m_style; }

    /// Sets the style and stores it.
    /// \param style New style
    void setStyle(PDFAnnotationStyle style);

    /// Reloads the style from the storage. Several tools can share
    /// the same style id (all shape tools), and each of
    /// them has its own style manager with its own cached copy of the style. The
    /// cached copy must be refreshed before it is used, otherwise a tool would
    /// create annotations using an outdated style and it would eventually store
    /// that outdated style back over the choice made by the user in another tool.
    void reloadStyle();

signals:
    void styleChanged(const pdf::PDFAnnotationStyle& style);

private:
    PDFAnnotationStyle m_defaultStyle;
    QString m_styleId;
    PDFAnnotationStyle m_style;
};

}   // namespace pdf

#endif // PDFANNOTATIONSTYLE_H
