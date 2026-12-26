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

#ifndef PDFDOCUMENTCOLORSPACELIST_H
#define PDFDOCUMENTCOLORSPACELIST_H

#include "pdfglobal.h"
#include "pdfcms.h"

#include <QByteArray>
#include <QColor>
#include <QString>
#include <QStringList>

#include <array>
#include <memory>
#include <optional>
#include <vector>

namespace pdf
{
class PDFDocument;
class PDFOperationControl;

/// Kind of a color space (ISO 32000-2, 8.6)
enum class PDFDocumentColorSpaceKind
{
    DeviceGray,
    DeviceRGB,
    DeviceCMYK,
    CalGray,
    CalRGB,
    Lab,
    IccBased,
    Indexed,
    Separation,
    DeviceN,
    NChannel,           ///< A DeviceN space with /Subtype /NChannel of its attributes (8.6.6.5, Table 70)
    Pattern,
    Jpeg2000,           ///< An image of JPXDecode without /ColorSpace: the space is in the data of the image (7.4.9)
    OutputCondition,    ///< An output intent without a profile: only the name of a printing condition (14.11.5, Table 401)
    Unknown             ///< A color space, which cannot be read (a damaged one, a wrong name)
};

/// One color space of a document (a value)
class PDF4QTLIBCORESHARED_EXPORT PDFDocumentColorSpace
{
public:
    /// What uses the color space
    enum Use : quint32
    {
        UseNone = 0,
        UseImage = 0x0001,                  ///< An image, also an inline one
        UseContent = 0x0002,                ///< The content of a page, a form, a pattern, a glyph or an appearance of an annotation paints with it
        UseShading = 0x0004,                ///< A shading (the operator sh or a shading pattern)
        UseTransparencyGroup = 0x0008,      ///< The blending space of a transparency group (/CS of /Group, 11.6.6)
        UseDefaultGray = 0x0010,            ///< DefaultGray of the resources (8.6.5.6): the space, by which DeviceGray is drawn
        UseDefaultRGB = 0x0020,
        UseDefaultCMYK = 0x0040,
        UseOutputIntent = 0x0080,           ///< The profile of an output intent of the document or of a page
        UseResourceOnly = 0x0100            ///< In the resources, but nothing drawn uses it
    };

    /// A colorant of Separation, DeviceN
    class Colorant
    {
    public:
        QString name;       ///< Its name
        QColor color;       ///< Its color at the full tint in RGB; invalid = not known (All, None, a damaged function)
    };

    PDFDocumentColorSpaceKind kind = PDFDocumentColorSpaceKind::Unknown;
    int componentCount = 0;                                     ///< Number of the components; 0 = none (a pattern) or not known
    std::optional<PDFICCProfileInfo> profile;                   ///< ICC based: the profile
    std::optional<std::array<PDFReal, 3>> whitePoint;           ///< CalGray, CalRGB, Lab: the white point (X, Y, Z)
    std::shared_ptr<const PDFDocumentColorSpace> base;          ///< Indexed: the base; Separation, DeviceN: the alternate space; Pattern: the space of the uncolored patterns (may be null)
    int colorCount = 0;                                         ///< Indexed: the number of its colors
    std::vector<Colorant> colorants;                            ///< Separation, DeviceN: the colorants, at most MAXIMUM_COLORANTS of them (componentCount is the count of all)
    QString model;                                              ///< JPEG 2000: the color space of the data ("sRGB", "Gray", "sYCC", "CMYK", "ICC"), empty = not known

    quint32 uses = UseNone;                                     ///< What uses it (Use)
    QStringList outputIntents;                                  ///< The output intents: "<subtype>: <printing condition>" ("PDF/X: FOGRA39")
    std::vector<PDFInteger> pageIndices;                        ///< The pages (from 0, sorted); empty for an output intent of the document
};

/// The color spaces of a document (Document Report, section Color spaces; owner 2026-12-24): every different
/// space once - the same object, and also another object with the same content -, what uses it and on which
/// pages.
///
/// What is a use. The content of every page, form, tiling pattern, Type 3 glyph, soft mask and appearance
/// stream is read by its operators: a space counts when something is painted with it - so DeviceRGB of a page
/// with "rg" is there without any resource, and DeviceGray of a text drawn by the initial color (8.4.2, Table
/// 51) too; a color set and never used, or an invisible text (the rendering mode 3 of a recognized page)
/// counts not. A content is read as the renderer reads it: what is no token is skipped, the rest counts. The
/// current color a form or a glyph of a Type 3 font inherits is a use of its caller. Images, shadings and
/// forms count on the pages, whose content draws them, not on every page with a shared resource dictionary.
/// What only stands in the resources is listed too (UseResourceOnly). The masks of images have no color (they
/// are always DeviceGray, 11.6.5.3) and are left out. The base of an Indexed space and the alternate space of
/// a Separation are a part of their space (base), not a space of their own. All layers and all annotations
/// count.
///
/// Limits (an untrusted input): one walk over the resources (PDFResourceWalk: a visited set, a depth limit, a
/// budget), MAXIMUM_COLOR_SPACES spaces, MAXIMUM_CONTENT_SIZE decoded bytes of one owner - a content over it
/// and a content, which cannot be decoded, count as if they used everything of their resources (the other
/// streams of such a page are read) -, and the bounds of the whole document. isLimitReached says that something
/// was not read.
///
/// Threads: reentrant, the document is read only; the contents are read in parallel (PDFExecutionPolicy).
class PDF4QTLIBCORESHARED_EXPORT PDFDocumentColorSpaceList
{
public:
    /// Most color spaces of a document
    static constexpr int MAXIMUM_COLOR_SPACES = 10000;

    /// Most colorants of one space, which are described
    static constexpr int MAXIMUM_COLORANTS = 256;

    /// Most decoded bytes of the content of one page, form, pattern or font
    static constexpr qint64 MAXIMUM_CONTENT_SIZE = qint64(128) * 1024 * 1024;

    /// Most different names (of images, forms, spaces, ...) used by one content
    static constexpr size_t MAXIMUM_CONTENT_NAMES = 100000;

    /// Most decoded bytes of the contents of the whole document (pages, which share a content, read it each)
    static constexpr qint64 MAXIMUM_DOCUMENT_CONTENT_SIZE = qint64(16) * 1024 * 1024 * 1024;

    /// Most names used by all contents of the document
    static constexpr qint64 MAXIMUM_DOCUMENT_NAMES = 4000000;

    /// Most entries of shared resources counted for their owners (each owner of a dictionary counts all of it)
    static constexpr qint64 MAXIMUM_RESOURCE_ENTRIES = 4000000;

    std::vector<PDFDocumentColorSpace> spaces;  ///< Sorted by the kind, then by the first use in the document
    bool isLimitReached = false;                ///< Not everything was read (see the class)
    bool isCanceled = false;                    ///< The reading was canceled: the list is empty

    /// Reads the color spaces of the whole document
    /// \param document The document (nullptr = an empty list)
    /// \param control Cancellation (optional)
    static PDFDocumentColorSpaceList read(const PDFDocument* document, const PDFOperationControl* control);

    /// The document has at least one color space (it stops at the first page, which uses one)
    static bool hasColorSpace(const PDFDocument* document, const PDFOperationControl* control);
};

}   // namespace pdf

#endif // PDFDOCUMENTCOLORSPACELIST_H
