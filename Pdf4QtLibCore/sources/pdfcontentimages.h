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

#ifndef PDFCONTENTIMAGES_H
#define PDFCONTENTIMAGES_H

#include "pdfcontentnode.h"
#include "pdfglobal.h"
#include "pdfobject.h"

#include <QByteArray>
#include <QCoreApplication>
#include <QImage>
#include <QRectF>
#include <QSize>
#include <QSizeF>
#include <QString>
#include <QTransform>

#include <memory>

namespace pdf
{

// Edit Content, stage E3, package P33 (images). Plan: zadani_jadro.md 4.9, zadani_gui.md 4.16 (the tool Image: the
// file is read at once), 4.22 (a picture of the clipboard), zadani_overeni.md 6.2 (limits), 6.3 (threads). The
// source of a new image: read once, immutable, held by the commands and by the session; the commands are
// pdfcontentcommands_images.h, the SVG import pdfcontentpaintdevice.h.
//
// The declarations and the comments are the contract of the package (the skeleton of the stage, 2026-12-01); the
// bodies are the package's. A body, which is not written yet, returns the failure its function documents.
//
// =====================================================================================================================
// CONTRACT 3 (source) - A FILE OF AN IMAGE IS HOSTILE INPUT
// =====================================================================================================================
//
// 1. One read. An image comes from the bytes of a file (the dialog of the tool Image, Replace, a dropped file, a
//    file of a script: PDFContentEditSession::getScriptFile) or from a decoded picture (the clipboard, a dropped
//    picture). readFile opens the file ONCE, at the placement, and nothing opens it again: the result
//    (PDFContentImageSource) holds everything the document will get - the coded streams - as immutable PDF objects.
//    The commands co-own the source; applied, its objects are new objects of the session
//    (PDFContentEditSession::addNewObject), which the document writer writes, when a written container reaches
//    them. The write never touches a file. A file, which changes or vanishes after the placement, changes nothing.
//
// 2. Limits, checked BEFORE anything is allocated or decoded (named constants; a refusal has a translated text and
//    no partial result):
//      MAXIMUM_FILE_SIZE     256 MiB: readFile asks the size of the open file (QFile::size) first and refuses a
//                            larger one without reading a byte; it reads at most that many bytes (a file, which
//                            grows meanwhile, is cut and then fails its format); read(data) refuses longer data.
//      pixels                the header (PDFImagePageFactory::readInfo, QImageReader::size) must give a size with
//                            width >= 1, height >= 1 and width x height <= PDFImagePageFactory::MAXIMUM_PIXEL_COUNT
//                            (64 megapixels = the allocation limit of Qt of 256 MB at 4 bytes a pixel), computed in
//                            64 bits: width x height x 4 never overflows (both are below 2^31, the product is
//                            compared in qint64 before any multiplication by the components). A format, whose header
//                            gives no size, is decoded by Qt under its own allocation limit
//                            (QImageReader::allocationLimit, never changed here: it is one value of the process).
//      a decoded picture     create(QImage): the same pixel limit (PDFImagePageFactory::createFrame).
//      frames                only the first frame of a file (an animated image, a multi-page TIFF).
//    What the display decodes is not this file: the canvas decodes the image XObject of the node by
//    PDFContentDisplay::decodeImage under its own limits (4 megapixels a picture, 2^31 refused; zadani_overeni.md
//    6.2).
//
// 3. What the source holds - the image XObject of ISO 32000-2, 8.9.5 (Table 87), key by key:
//      /Type /XObject, /Subtype /Image
//      /Width, /Height        the samples as they are stored (a JPEG: of its frame header, before the orientation
//                             of EXIF - the orientation is a matrix of the placement, getOrientationMatrix)
//      /BitsPerComponent 8    (16-bit samples of a decoded picture become 8; not written for JPXDecode)
//      /ColorSpace            /DeviceGray, /DeviceRGB or /DeviceCMYK by the components of the samples; with an ICC
//                             profile of the file, whose color model has the same number of components
//                             (QColorSpace::fromIccProfile), [/ICCBased <the profile stream with /N>] (8.6.5.5) - the
//                             profile is a second object of the source (iccProfile), named by a reference;
//                             not written for JPXDecode (8.9.5.1: the color space of the JPEG 2000 data is used)
//      /Decode [1 0 1 0 1 0 1 0]   only for a JPEG of four components with the Adobe marker APP14 (inverted CMYK)
//      /Filter /DCTDecode     a JPEG (baseline or progressive, 1, 3 or 4 components): the bytes of the file
//                             UNCHANGED as the stream data (7.4.8) - never decoded for the document
//      /Filter /JPXDecode     a JPEG 2000 file of the JP2 format (the signature box, then ftyp; 7.4.9): the bytes
//                             unchanged, under the conditions of item 4
//      /Filter /FlateDecode   every other image: decoded by QImageReader (the orientation of EXIF applied to the
//                             pixels) and coded losslessly (PDFImage::createStreamFromImage: the PNG predictor)
//      /SMask                 the alpha channel of a decoded picture, which has one with a pixel, which is not
//                             opaque: a soft-mask image (11.6.5.3: /Subtype /Image, /ColorSpace /DeviceGray,
//                             /BitsPerComponent 8, the same /Width and /Height, no /SMask, no /Matte: the colors
//                             are not premultiplied - a premultiplied picture is converted first), a third object
//                             of the source (softMask), named by a reference
//      /Interpolate           not in the source: AddImage and ReplaceImage write it from their argument
//                             ("Smooth when enlarged"), true only (false is the default of Table 87 and is left out)
//      /Length                the length of the data
//    Nothing else. No /Mask, /Intent, /ImageMask, /Alternates, /Metadata, /OC, /StructParent, /Name.
//    The three objects name each other by PLACEHOLDER references the source defines (SOFT_MASK_PLACEHOLDER,
//    ICC_PROFILE_PLACEHOLDER: object numbers 1 and 2 of the generation PDFContentEditSession::NEW_OBJECT_GENERATION
//    inside of the source); the command replaces them by the provisional references addNewObject returns, in the
//    order profile, mask, image (PDFContentImageFactory::addToSession does it; one image added twice is two sets of
//    objects).
//
// 4. JPEG 2000 unchanged. Only a file, which begins with the JP2 signature box (the 12 bytes 00 00 00 0C 6A 50 20
//    20 0D 0A 87 0A) and whose boxes are walked with these bounds: at most MAXIMUM_JP2_BOXES boxes of the top level
//    and of jp2h together, each box length checked against the rest of the data before it is entered (a length 0 =
//    to the end of the file, a length 1 = the 64-bit length follows), no recursion (the superbox res of jp2h is the
//    one more level). /Width and /Height are those of the ihdr box (both >= 1, their product within the pixel limit).
//    It is passed through only when its packaging agrees with what is written (ISO 32000-2, 7.4.9): ftyp lists "jp2 "
//    among its compatible brands (I.5.2); ihdr has 1, 3 or 4 components of one bit depth of 1 ... 38 bits and the
//    compression type 7 (I.5.3.1); the first colr box is the enumerated sRGB (16) of 3 components, greyscale (17)
//    of 1 or CMYK (12) of 4 (METH 1, I.5.3.3) - the color spaces THIS program draws: PDFImage decodes /JPXDecode
//    without /ColorSpace by the color space OpenJPEG reports, which is set from the enumerated color space of METH 1
//    only, and draws sRGB, greyscale and CMYK (pdfimage.cpp: anything else is "Unknown color space for JPEG 2000
//    image."). 7.4.9 allows more (the baseline color spaces of JPX with sYCC 18, CIEJab 19, an ICC profile of METH 2),
//    but such a file would show an error here, so it is not passed through; exactly one jp2c
//    box after jp2h, whose marker SIZ (A.5.1) has Xsiz - XOsiz = /Width, Ysiz - YOsiz = /Height, Csiz = the
//    components and each Ssiz = the bit depth of ihdr; no fragment table (ftbl). It is NOT passed through - and is
//    then decoded by QImageReader, when the installation reads the format, else refused ("The JPEG 2000 file cannot
//    be placed as it is, and this installation cannot decode it.") - otherwise, and when it has a palette (pclr), a
//    channel definition with an opacity channel (cdef with a type 1 or 2: /SMaskInData would be needed), or is a raw
//    codestream (FF 4F FF 51).
//
// 5. Placement (the size the tool offers): getSize = the pixels as shown / the resolution of the file x 72 (of a
//    JPEG 2000 file passed through: its box resd, else resc), by the
//    rules of PDFImagePageFactory (a resolution, which is missing, 0, negative, not finite or out of 72 ... 2400 dpi,
//    is DEFAULT_RESOLUTION = 72 dpi here - one pixel is one point, zadani_jadro.md 4.9; NOT the 300 dpi of the
//    image pages). The image is drawn in its unit square (8.9.5: the image space is 1 x 1, the first row of the
//    samples at the top): the matrix of a placement into the rectangle (x, y, w, h) of the default space is
//    getOrientationMatrix() x [w 0 0 h x y] - the first factor turns a JPEG stored unrotated inside of the unit
//    square (the identity for every other source).
//
// 6. Refusals of read (a text; isValid false): an empty file; too large; a format QImageReader does not know; an
//    SVG (the caller asks PDFContentPaintDevice instead: isSvg tells it before) - every data, which the image plugin
//    of Qt would render (isSvg is at least as wide as its detector), is refused BEFORE QImageReader opens it, so an
//    SVG never reaches the plugin without the check pass of pdfcontentpaintdevice.h - and a PDF (the image filter of the
//    dialogs may list both: pe1_skeleton_notes.md 11.4); a header without a size, which then decodes to nothing;
//    pixels over the limit; a JPEG with another number of components than 1, 3, 4.
//
// 7. What exists and what the package adds to pdfimagepagefactory.* (the one place, which turns an image file into
//    PDF objects; no second copy of its coding). Today: readInfo, readFrame, createFrame (the limits of item 2, the
//    JPEG header, the ICC profile, the resolution) and createImageXObject(PDFDocumentBuilder*, const Frame&), which
//    adds the profile, the mask and the image to a BUILDER and returns a reference. A session has no builder. The
//    package adds one public function there, which returns the three objects of a frame without a builder (the
//    image naming the two others by the placeholders of this header, or by references the caller passes), and makes
//    createImageXObject call it - so the image pages and the editor code an image by the same lines. The JP2 walk of
//    item 4 is new code of this file (the image pages do not pass JPEG 2000 through).
//
// 8. Threads: read, readFile and create are static and reentrant and may run in a worker (the tool Image reads in
//    the GUI thread at once: zadani_gui.md 4.16 "the file is read at once"; a file of the size limit takes a moment -
//    the package may move the read to PDFExecutionPolicy::startTask and must then cancel a late result of a
//    retired tool). A source is immutable plain data shared by std::shared_ptr<const>: any thread.
//
// Test rows (UnitTestsContentImages, tst_contentimagestest.cpp; images made in the test, never files of the disk
// except the temporary file of readFileOnce):
//   jpegDataUnchanged          a JPEG coded by QImageWriter in the test: the stream data of the source equal the
//                              bytes of the file; /Filter /DCTDecode, /Width, /Height, /BitsPerComponent 8,
//                              /ColorSpace /DeviceRGB (/DeviceGray for a gray one), no /SMask, no /Decode.
//   jpegAdobeCmyk              a hand-made four component JPEG header with APP14: /Decode [1 0 1 0 1 0 1 0].
//   jpegOrientation            EXIF orientation 6: /Width and /Height stored, getPixels swapped,
//                              getOrientationMatrix the rotation of that orientation.
//   pngAlphaToSoftMask         a 2 x 2 ARGB picture with the alphas 255, 128, 0, 255: softMask is an image of
//                              /DeviceGray 8 bits with the samples FF 80 00 FF (decoded), the color samples are not
//                              premultiplied; an opaque picture has no softMask.
//   iccProfile                 a picture with an sRGB profile: /ColorSpace [/ICCBased ref], the profile stream has
//                              /N 3; a gray picture with an RGB profile: /DeviceGray (the profile is dropped).
//   jp2PassThrough             a minimal hand-written JP2 (signature, ftyp, jp2h with ihdr 3 x 2, jp2c): the bytes
//                              unchanged, /Filter /JPXDecode, /Width 3, /Height 2, no /ColorSpace, no
//                              /BitsPerComponent; with a cdef opacity channel: not passed through.
//   jp2HostileBoxes            a box longer than the file, a box length of 2, 10 000 boxes, a 64-bit length of
//                              2^63: refused or not passed through, no read behind the data.
//   jp2Packaging               the packaging of item 4: the minimal file passes; each change of one box does not -
//                              among them ftyp without "jp2 ", no colr, greyscale for 3 components, sYCC (18),
//                              CIEJab (19), an ICC profile (METH 2), a colr of the method 3, 2 components, a SIZ of
//                              another size, two codestreams, ftbl.
//   limits                  readFileData with the limit 10 refuses a file of 11 bytes and reads a file of 10; a PNG
//                              header of 70 000 x 70 000 pixels (a hand-written IHDR, no pixel data) is refused
//                              before it is decoded. The limit MAXIMUM_FILE_SIZE itself has no row (no test
//                              allocates gigabytes, owner 2026-11-28): it is the same comparison with another
//                              number, argued in the report.
//   refusedFormats             an SVG, a PDF, a text file, an empty file.
//   sizeByResolution           a PNG of 300 x 150 pixels with 150 dpi: 144 x 72 points; without a resolution:
//                              300 x 150 points.
//   readFileOnce               readFile of a temporary file; the file deleted; the source still gives its objects.
//   addToSessionReferences     the image of the session names the mask and the profile by the provisional
//                              references of the session, never by a placeholder.
// Mutations to name: the JPEG decoded and coded again; the alpha premultiplied into the colors; the pixel limit
// checked after the decoding; a placeholder reference left in the image; the size by 300 dpi.

class PDFContentEditSession;
class PDFContentImageSource;
using PDFContentImageSourcePointer = std::shared_ptr<const PDFContentImageSource>;

/// A new image ready to be placed: the objects of its image XObject (see the head of this file).
///
/// Threads and ownership: immutable after it was made; shared by std::shared_ptr<const> between the tool, the
/// commands and the undo stack; its objects are PDFObject values (the stream data implicitly shared, never
/// copied by a command).
class PDF4QTLIBCORESHARED_EXPORT PDFContentImageSource
{
public:
    /// How the samples are coded
    enum class Coding
    {
        Jpeg,       ///< DCTDecode, the bytes of the file
        Jpeg2000,   ///< JPXDecode, the bytes of the file
        Flate       ///< FlateDecode, coded here
    };

    PDFContentImageSource();
    ~PDFContentImageSource();

    PDFContentImageSource(const PDFContentImageSource&) = delete;
    PDFContentImageSource& operator=(const PDFContentImageSource&) = delete;

    const PDFObject& getImage() const { return m_image; }               ///< The stream of the image XObject (item 3)
    const PDFObject& getSoftMask() const { return m_softMask; }         ///< The stream of the soft-mask image; null: none
    const PDFObject& getIccProfile() const { return m_iccProfile; }     ///< The stream of the ICC profile; null: none
    Coding getCoding() const { return m_coding; }
    QSize getPixels() const { return m_pixels; }                        ///< The pixels as the image is shown (the orientation applied)
    QSizeF getSize() const { return m_size; }                           ///< The size by the resolution in points (item 5)
    QTransform getOrientationMatrix() const { return m_orientationMatrix; } ///< Item 5
    QString getFileName() const { return m_fileName; }                  ///< The name of the file without its folder (the card "New image"); empty for a picture

private:
    friend class PDFContentImageFactory;

    PDFObject m_image;
    PDFObject m_softMask;
    PDFObject m_iccProfile;
    Coding m_coding = Coding::Flate;
    QSize m_pixels;
    QSizeF m_size;
    QTransform m_orientationMatrix;
    QString m_fileName;
};

/// Makes the sources of new images and puts them into a session (see the head of this file)
class PDF4QTLIBCORESHARED_EXPORT PDFContentImageFactory
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFContentImageFactory)

public:
    PDFContentImageFactory() = delete;

    /// Limits (zadani_overeni.md 6.2; the head of this file, items 2 and 4)
    static constexpr qint64 MAXIMUM_FILE_SIZE = qint64(256) * 1024 * 1024;
    static constexpr int MAXIMUM_JP2_BOXES = 256;

    /// The resolution of an image, which gives none (item 5)
    static constexpr double DEFAULT_RESOLUTION = 72.0;

    /// The quality of a JPEG coded again by Discard the cropped pixels (pdfcontentcommands_images.h)
    static constexpr int JPEG_DISCARD_QUALITY = 90;

    /// The placeholder references inside of a source (item 3)
    static PDFObjectReference getSoftMaskPlaceholder();
    static PDFObjectReference getIccProfilePlaceholder();

    /// The bytes are an SVG document: the data begin with the gzip magic of an svgz file, or the detector of the image
    /// plugin of Qt says so (hasSvgHeader of qsvgdocument.cpp, repeated: the trimmed text begins with "<svg" or
    /// "<!DOCTYPE svg", or begins with "<?xml" or "<!--" and contains one of them), or QImageReader::imageFormat of
    /// the bytes begins with "svg", or the first element of the XML is svg. The caller places it by
    /// PDFContentPaintDevice. Reads at most the first 4096 bytes.
    static bool isSvg(const QByteArray& data);

    /// The source of the bytes of a file.
    /// \param data The bytes (at most MAXIMUM_FILE_SIZE)
    /// \param fileName The name shown (may be empty)
    /// \param errorText Translated reason of a refusal
    /// \returns nullptr with \p errorText, when the image is refused (item 6). The body of the skeleton refuses
    ///          everything ("Images cannot be placed yet.").
    static PDFContentImageSourcePointer read(const QByteArray& data, const QString& fileName, QString* errorText);

    /// Opens the file once, checks its size, reads it and makes its source (item 1). An SVG is refused here too.
    static PDFContentImageSourcePointer readFile(const QString& filePath, QString* errorText);

    /// The bytes of a file up to a limit, for a caller, which decides itself what they are (the tool Image asks
    /// isSvg first): opens the file once, refuses a file larger than \p maximumSize without reading it.
    /// \returns a null array with \p errorText on a failure
    static QByteArray readFileData(const QString& filePath, qint64 maximumSize, QString* errorText);

    /// The source of a decoded picture (the clipboard, a dropped picture): Flate, its alpha as the soft mask
    static PDFContentImageSourcePointer create(const QImage& image, QString* errorText);

    /// Adds the objects of a source to a session as new objects (the profile, the mask, then the image with their
    /// provisional references in the place of the placeholders and with /Interpolate true, when \p isInterpolated).
    /// For commands only, inside of their computation.
    /// \returns the provisional reference of the image XObject; not valid for a source without an image
    static PDFObjectReference addToSession(PDFContentEditSession* session, const PDFContentImageSource& source, bool isInterpolated);

    /// The image XObject of a source as addToSession adds it: the placeholders replaced by \p softMask and
    /// \p iccProfile (the references the caller has given the two objects), /Interpolate true when \p isInterpolated.
    /// For ReplaceImage, which merges the keys of the old image into it before it adds it. Any thread.
    /// \returns a null object for a source without an image
    static PDFObject createImageObject(const PDFContentImageSource& source, PDFObjectReference softMask, PDFObjectReference iccProfile, bool isInterpolated);
};

}   // namespace pdf

#endif // PDFCONTENTIMAGES_H
