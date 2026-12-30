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

#ifndef RASTERTESTDRAWER_H
#define RASTERTESTDRAWER_H

// The new transparency renderer behind the interface of the test base: the page is recorded to a scene (PDFRasterSceneRecorder), prepared
// (PDFRasterDrawList) and drawn by tiles (PDFTileRenderer).

#include "pdfrasterdrawlist.h"
#include "pdfrasterscene.h"
#include "rastertestpages.h"

#include <QString>
#include <QStringList>

#include <functional>

namespace pdftest
{

/// The new renderer in one of the two kinds of pictures
class RasterTestTileDrawer : public RasterTestDrawer
{
public:
    explicit RasterTestTileDrawer(RasterTestImage::Kind kind,
                                  pdf::PDFRasterDrawListSettings::Shortcuts shortcuts = pdf::PDFRasterDrawListSettings::AllShortcuts,
                                  pdf::RenderingIntent pageIntent = pdf::RenderingIntent::RelativeColorimetric,
                                  pdf::PDFRasterContentFilter filter = pdf::PDFRasterContentFilter()) :
        m_kind(kind),
        m_shortcuts(shortcuts),
        m_pageIntent(pageIntent),
        m_filter(filter)
    {

    }

    virtual QString getName() const override { return m_kind == RasterTestImage::Kind::Paper ? "Tile renderer, paper" : "Tile renderer, page group"; }
    virtual RasterTestImage::Kind getKind() const override { return m_kind; }
    virtual RasterTestImage draw(const pdf::PDFDocument& document, pdf::PDFInteger pageIndex, const RasterTestDrawOptions& options) const override;

    /// What the renderer needs for the page and does not have yet (by the content of the page, never by the result). Empty = the page has to
    /// be drawn right.
    QStringList getMissingFeatures(const pdf::PDFDocument& document, pdf::PDFInteger pageIndex, const RasterTestDrawOptions& options) const;

    /// Prepared page. The settings of the list keep the color management.
    struct Page
    {
        pdf::PDFRasterScenePointer scene;
        QList<pdf::PDFRenderError> errors;
        std::unique_ptr<pdf::PDFRasterDrawList> drawList;
    };

    Page createPage(const pdf::PDFDocument& document, pdf::PDFInteger pageIndex, const RasterTestDrawOptions& options) const;

    /// Changes the settings of every draw list
    void setSettingsFunction(std::function<void(pdf::PDFRasterDrawListSettings&)> function) { m_settingsFunction = std::move(function); }

private:
    RasterTestImage::Kind m_kind;
    pdf::PDFRasterDrawListSettings::Shortcuts m_shortcuts;
    pdf::RenderingIntent m_pageIntent;
    pdf::PDFRasterContentFilter m_filter;
    std::function<void(pdf::PDFRasterDrawListSettings&)> m_settingsFunction;
};

}   // namespace pdftest

#endif // RASTERTESTDRAWER_H
