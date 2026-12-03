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

#ifndef PDFCONTENTCOMMANDS_IMAGES_H
#define PDFCONTENTCOMMANDS_IMAGES_H

#include "pdfcontentcommands.h"
#include "pdfcontentimages.h"
#include "pdfcontentpaintdevice.h"
#include "pdfglobal.h"

#include <QCoreApplication>
#include <QRectF>
#include <QTransform>

#include <optional>

namespace pdf
{

// Edit Content, stage E3, package P33 (images and SVG). Plan: zadani_jadro.md 4.5 (the commands AddImage,
// ReplaceImage, CropImage, SetImageProperties and their JSON types), 4.9, 4.4 (R-1, R-2, R-4). A command file of the
// core over pdfcontentcommandengine.h, as pdfcontentarrange.* and pdfcontentcommands_text.*.
//
// This header is public and installed: it must not include pdfcontentcommandengine.h (the .cpp does). The JSON
// types are registered by the static registration of the .cpp. The declarations and the comments are the contract
// of the package (the skeleton of the stage, 2026-12-01). Until the package writes a body, a create function returns
// nullptr (PDFAppEditContentContext::execute refuses a null command) and no JSON type is registered.
//
// =====================================================================================================================
// CONTRACT 3 (commands) - IMAGES IN THE CONTENT (ISO 32000-2, 8.9.5 image dictionaries, 8.9.7 inline images)
// =====================================================================================================================
//
// The data of a new image are a PDFContentImageSource (pdfcontentimages.h): read once, immutable, co-owned by the
// command. A command never opens a file.
//
// The JSON of a script never carries the data or a path of a file (zadani_overeni.md 7.1): "image" is the index of a
// file of the replay (PDFContentEditSession::getScriptFile; the creator reads it by PDFContentImageFactory::read, or
// by PDFContentPaintDevice::readSvg, when PDFContentImageFactory::isSvg says so). A command made by the GUI writes
// "image": -1: its script cannot be replayed without its file (stage E6 decides what an assistant gets). An index
// without a file is an error of the operation with its path.
//
// AddImage (JSON "add_image": "parent", "index", "image", "matrix", "interpolate"):
//  - A new Image node with a new identifier of the session at the index of the children of the parent (-1 or beyond
//    the append index: PDFContentContainer::getAppendIndex), by the checks of AddPath (pdfcontentcommands_shapes.h:
//    the parent a Root, a Group or a MarkedContent outside of a text).
//  - The objects of the source become new objects of the session (PDFContentImageFactory::addToSession: profile,
//    mask, image; /Interpolate true by the argument). The image gets a new name of the resources of the container
//    (PDFContentResources::allocateName, the category XObject, the prefix Im; R-4: nothing existing is removed or
//    renamed) and the node one generated operation "/ImN Do" (PDFContentOperation::createGenerated), named by its
//    prefix span; Data::xobject = the provisional reference, Data::resourceName = the name.
//  - \p matrix maps the unit square of the image to the default space of the container (the caller multiplies the
//    orientation of the source in: PDFContentImageSource::getOrientationMatrix x the placement). The node has the
//    state of its place and the override: transform = matrix x CTM(place)^-1 (inside of the wrap the matrix is
//    "matrix": R-2 with the identity as the source; refused, when CTM(place) or the matrix is not regular); the
//    properties AlphaFilling 1 and BlendMode Normal, each only when the place differs, and SoftMask None, when the
//    place has a soft mask - an image reads the nonstroking alpha, the blend mode and the soft mask (11.6.5.3), no
//    color (it is no stencil mask). Written: "q a b c d e f cm [/GSn gs] /ImN Do Q".
//  - The box of the node: the unit square mapped by matrix. The node is the first added node of the change.
//  - Undo removes the node; the new objects stay in the session unreferenced and are not written
//    (PDFContentEditSession::addNewObject); when the undone command leaves the undo stack, the session drops them
//    (PDFContentCommand::getNewObjects of the model command).
//
// AddImage of a vector picture (the same JSON type "add_image", when the file of the index is an SVG; the GUI calls
// the overload with a PDFContentVectorPicture): ONE new Group (a generated q and Q) at the place, holding one new
// Path node per path of the picture in their order. Each path node is what AddPath makes (pdfcontentcommands_shapes.h,
// contract 6), with these differences: its path stays in the space of the picture and its override transform is
// matrix x CTM(place)^-1, where \p matrix maps the space of the picture (points, y up, the origin at its lower left
// corner) to the default space of the container - so the line widths and the dashes of the SVG scale with the
// picture and need no conversion; colors are DeviceRGB (the red, green and blue of the sRGB color, 0 ... 1);
// AlphaFilling / AlphaStroking = the opacities of the path, when they are not 1 (or the place differs from them).
// The state of every path is the state of the group (the group changes no state). Refused for a picture without
// paths and above the limits of a command (PDFContentCommand::MAXIMUM_NODES_OF_COMMAND; PDFContentPaintDevice::
// MAXIMUM_PATHS keeps a picture below it). The group is the first added node. A later resize of the group scales it
// as a whole by the matrix (zadani.md 12.2: a group).
//
// ReplaceImage (JSON "replace_image": "id", "image", "interpolate"): the image of an Image node is another one in the
// frame of the old one.
//  - The node keeps its identifier, its place, its state and its override: the new image fills the same unit square
//    ("the frame of the current image"), upright in the frame the old image is SEEN in. A source may have an
//    orientation (a JPEG written unchanged, which EXIF turns: PDFContentImageSource::getOrientationMatrix, O - it
//    maps the unit square onto itself, so that the stored samples stand upright). The node remembers the orientation
//    of the image it shows (PDFContentNode::Data::imageOrientation, O_old: set by AddImage and by ReplaceImage; the
//    identity for an image of the document and for a node read again from a saved document). The old image is drawn
//    by O_old x G, G being the frame of the upright picture; the new one must be drawn by O_new x G, so the override
//    transform M of the node (the identity without one) becomes (O_new x O_old^-1) x M and the node remembers O_new.
//    The frame is the same and the JPEG data stay unchanged. (O_new alone in front of M would turn a second photo by
//    the orientation of the first.) KNOWN LIMIT: the orientation of the old image is known only to the node AddImage
//    or Replace made and to its copies by Duplicate - after Copy and Paste (the pasted node is read again from the
//    bytes of the fragment) and after a save and a new load the matrix of the node holds it and the node has the
//    identity; a Replace of such an image composes with the identity (the new picture is seen turned by the
//    orientation of the old one). The EXIF of a stored image is not read again.
//  - The new image XObject: the objects of the source, its dictionary merged by PDFImageOptimizer::
//    mergeImageDictionary(encoded = the new image, original = the old image dictionary). That function (read on
//    2026-12-01) takes every key of the new image and adds every key of the old one except /Type, /Subtype, /Width,
//    /Height, /BitsPerComponent, /ColorSpace, /Filter, /DecodeParms, /DL, /Length, /Decode, /Mask, /SMask,
//    /ImageMask, /SMaskInData, /ColorTransform - so the samples, their coding and the masks are the new ones and
//    /OC, /StructParent, /Intent, /Name, /ID, /Measure, /PtData survive. Seven keys it keeps are removed here:
//    /Alternates and /OPI (ISO 32000-2, 8.9.5.4, 14.11.7: other versions of the OLD picture - a printer would take
//    them instead of the new one), /F, /FFilter, /FDecodeParms (7.3.8.2, Table 5: the data of an external file,
//    which a reader takes instead of the bytes of the stream), /Metadata (14.3.2: the metadata of the OLD picture -
//    its author, its rights, its title) and /AF (14.13: its associated files, with /AFRelationship /Source the file
//    it was made from) - they describe a picture, which is no longer there. /Interpolate is the argument (true
//    written, false removed). Why each surviving key may stay: /OC (the layer of the place, 8.11.3), /StructParent
//    (the figure of the structure tree at that place, 14.7.5.4), /Measure, /PtData (the geospatial measure of the
//    place and frame, 12.10, 12.11), /Intent (the rendering intent chosen for the place, 8.6.5.8), /Name (the
//    obsolete name of PDF 1.0, no meaning), /ID (the identifier of the Web Capture content set of the place,
//    14.10.6) - none of them describes the samples, their coding, their size or the old picture.
//    It is a NEW object of the session under a new resource name; the node gets a new generated
//    "/ImN Do". The old XObject and its resource entry stay in the document (R-4: an entry, which existed at load, is
//    never removed; another use, a form inheriting the resources or an opaque part may name it).
//  - An inline image (Data::isInlineImage): replaced the same way - it becomes an image XObject (the node is no
//    inline image afterwards); its inline dictionary gives no key to keep except /Intent and /Interpolate (/I).
//  - Refused for a vector picture (an SVG replaces nothing: place it and delete the image), for a node, which is no
//    Image, and for an image mask (/ImageMask true: it paints with the fill color - a picture is no stencil).
//
// CropImage (JSON "crop_image": "id", "rect" = { left, bottom, right, top } in the unit square of the image, "discard"):
//  - \p rectangle is in the unit square of the image (0 ... 1 in both axes, the origin at the lower left corner of the
//    image as it is drawn; the card Crop converts its X, Y, W, H by the size of the image on the page). It is
//    normalized and intersected with the unit square; empty or the whole square after that: refused as unchanged
//    (the whole square on a cropped image removes the crop, see below).
//  - Non-destructive (discard false; the default): a clipping group around the image -
//        q                       a new Group at the place of the image, with the state of that place
//        x y w h re W n          a new clipping Path, its first child: the rectangle mapped by M, the matrix of the
//                                override of the image (the identity without one) - the clip is written in the space
//                                of the place, the image is drawn at M x CTM, so the rectangle of the unit square is
//                                the same region; PDFContentPath::transformed keeps "re", when M only scales and
//                                moves, else it is m l l l h. Always W (the nonzero winding number rule).
//        <the image>             moved into the group (the same parent state: its override does not change)
//        Q
//    This is the clipping group of contract 2 of pdfcontentcommands_shapes.h, made here with the primitives of the
//    engine (insertGroup, insertNode, moveNode): the card Clipping and ReleaseClipping of P31 see it as every
//    clipping group. No pixel is lost; the image object is not touched.
//  - Crop again: an image, which is the only object of a crop group (getCropGroup: its parent is a clipping group of
//    contract 2, whose only children besides state runs are the clipping path - one rectangle or one parallelogram
//    of five segments - and this image), gets the path of that clipping path replaced; the whole unit square removes
//    the group (the image moves in front of it, the clip and the group are erased). getCropRectangle gives the
//    current rectangle back in the unit square (the inverse of M applied to the clip).
//  - Discard the cropped pixels (discard true): the image of THIS use is replaced by a smaller one - a new object of
//    the session (the other uses of the old image keep it; R-4 as ReplaceImage).
//      * The rectangle is rounded OUTWARD to whole samples of the image (/Width x /Height; the first row is the top).
//      * The samples are decoded by the decoder of the renderer (PDFImage::createImage) into its PDFImageData - the
//        samples in the color space of the image, never converted to RGB - and the rows and columns of the rectangle
//        are copied. The new stream: /Width, /Height the new ones; /BitsPerComponent, /ColorSpace and /Decode of the
//        old image written again by this command (mergeImageDictionary drops them from the original: they go into
//        its "encoded" dictionary), /ImageMask too; every other key of the old image through mergeImageDictionary
//        (/Intent, /Interpolate, /OC, /Metadata, /AF, /StructParent, ... - the picture is the same one, smaller),
//        /Alternates, /OPI, /F, /FFilter, /FDecodeParms removed (as at ReplaceImage: they would show the samples,
//        which were cut off); the data FlateDecode without a predictor - except an image, whose filter is DCTDecode with 1 or 3
//        components of 8 bits: coded again as a baseline JPEG of the quality JPEG_DISCARD_QUALITY (90) with the same
//        components (zadani_jadro.md 4.9: "a JPEG stays a JPEG").
//      * /SMask and a /Mask, which is a stream: cropped to the corresponding rectangle of their own samples (rounded
//        outward) and coded by Flate as new objects; a /Mask color key array is kept.
//      * Refused with a text (the non-destructive crop stays possible): an image with JPXDecode, CCITTFaxDecode or
//        JBIG2Decode data or with /SMaskInData other than 0; samples of other than 1, 2, 4, 8 or 16 bits; a decoder
//        error; a result of no sample; an image above PDFImagePageFactory::MAXIMUM_PIXEL_COUNT samples (it is not
//        decoded whole for a crop).
//      * The node draws the new image where the kept samples were: its override transform becomes S x M, S = the
//        rounded rectangle as a matrix of the unit square, [w 0 0 h x y] (so the new unit square is that rectangle
//        of the old one); a crop group of this image is removed as above. An inline image becomes an XObject: its
//        samples are the data of its operation (8.9.7: the keys and the names of Tables 91, 92 written in full, a
//        color space of the resources resolved), cropped as the samples of an image object. Of its dictionary ONLY
//        the keys of Table 91 an image object takes are copied - /Width, /Height, /BitsPerComponent, /ColorSpace,
//        /Decode, /ImageMask, /Filter, /DecodeParms, /Intent, /Interpolate; every other entry "shall be ignored"
//        (8.9.7) by a reader of the inline image, so the image object must not get it (/Mask, /SMask, /SMaskInData,
//        /OC, /Metadata, /Alternates, /Name ... would change what is drawn or describe nothing), and /L (the length
//        of the inline data) is not the /Length of the stream.
//  - The box of the node / of the group follows (the box of an image is its unit square under its matrix; the box
//    of a group is the box of its children, not clipped).
//
// SetImageProperties (JSON "set_image_properties": "id", "interpolate"): /Interpolate of the image XObject of the
// node (Table 87; "Smooth when enlarged"). The property belongs to the image object, which every use shares, as the
// Unicode value of a glyph belongs to its font: the dictionary of the image is replaced for the document
// (PDFContentCommandWork::replaceObject - a replaced object of the session: every use on every page follows, undo
// and the document writer handle it). true writes /Interpolate true, false removes the key. Refused: a node, which
// is no Image; a direct image object (no reference); an inline image ("An inline image is too small to be smoothed;
// replace it first." - its /I is not rewritten in this stage); an image larger than
// PDFContentEditSession::MAXIMUM_REPLACED_OBJECT_SIZE (the limit of a replaced stream, 16 MiB of coded data) with the
// text of that refusal. Refused as unchanged, when the image has the value. A new image of this session (a new
// object) is replaced the same way.
//
// Save Image (the button of the card Image) is no command: the GUI uses the core of the tool convert.extract-images
// for the image object of the node.
//
// Bounds: a command touches one node and its image; the copy of the samples of Discard is one pass over at most
// MAXIMUM_PIXEL_COUNT samples. Thread: the thread of the session, inside of apply.
//
// Test rows (UnitTestsContentImages; the document made in the test, the written content compared as bytes):
//   addImageWritten            an empty page, a 2 x 1 RGB source placed by [200 0 0 100 50 60]:
//                              "q\n200 0 0 100 50 60 cm\n/Im1 Do\nQ"; the page resources have /XObject /Im1 pointing
//                              to an image with the keys of contract 3 of pdfcontentimages.h; after the document
//                              writer and a new load the image decodes to the two pixels.
//   addImageUnderMatrix        a page beginning "0.5 0 0 0.5 0 0 cm": the cm of the wrap is matrix x [2 0 0 2 0 0].
//   addImageInterpolate        interpolate true: /Interpolate true; false: no key.
//   addImageNeverReadsFile     the file of the source deleted before execute and before the document is written.
//   addImageSoftMask           a source with alpha: the written image has /SMask, a stream object of the document.
//   addVectorPicture           a picture of two paths (red fill; blue stroke of the width 2) placed by
//                              [2 0 0 2 10 20]: "q\nq\n2 0 0 2 10 20 cm\n1 0 0 rg ... f\nQ\nq\n2 0 0 2 10 20 cm\n
//                              0 0 1 RG\n2 w ... S\nQ\nQ" (the properties in the order of the stream writer).
//   replaceKeepsFrameAndKeys   an image with /OC, /Metadata, /StructParent, /Intent /Perceptual, /Interpolate true
//                              and /Alternates under "q 200 0 0 100 50 60 cm /Im1 Do Q", replaced by a 2 x 2 RGB
//                              source: the cm is unchanged, the new image has /OC, /StructParent and /Intent of the
//                              old one and the samples of the new, no /Metadata, no /Alternates, no /Interpolate
//                              (the argument false); /Im1 stays in the resources.
//   replaceDropsExternalData   an image with /F, /FFilter, /FDecodeParms replaced, and cropped with Discard: the new
//                              image has none of the three, /Intent stays.
//   replaceDropsDescriptions   an image with /Metadata, /AF, /OC, /Intent replaced: the first two are gone.
//   replaceWithOrientation     a JPEG of the EXIF orientation 6 over an image of the document: the corners of the
//                              unit square under O x M (by hand), the JPEG bytes unchanged.
//   replaceOverOrientedImage   an oriented photo, the same photo again (the matrix does not change), an upright
//                              picture (the orientation is taken out), a photo again; AddImage of the photo and an
//                              upright picture over it: the corners by hand each time.
//   replaceInlineImage         "BI /W 1 /H 1 /CS /G /BPC 8 /Intent /Saturation ID x EI" replaced: an XObject,
//                              "/ImN Do", /Intent kept.
//   cropDiscardInlineImage     an inline 4 x 4 image (plain and /AHx), Discard: an XObject of the samples 5, 6, 9, 10.
//   cropDiscardInlineIgnoredKeys   an inline image with /Mask, /OC, /Metadata, /Name, /SMaskInData, /L: the image
//                              object of Discard has none of them, and /Intent of Table 91.
//   cropNonDestructive         "q 200 0 0 100 50 60 cm /Im1 Do Q", crop (0.25, 0.5) - (0.75, 1): the image leaf has
//                              no override (the cm is of its group), so "q\n0.25 0.5 0.5 0.5 re\nW n\n/Im1 Do\nQ"
//                              inside of the old group; the image object is the same object.
//   cropUnderOverride          the image moved by Transform first (an override M): the clip is the rectangle mapped
//                              by M; M with a rotation: five segments.
//   cropAgainAndRemove         a second crop replaces the path of the clip; the whole square removes the group.
//   cropDiscardFlate           a 4 x 4 gray image with the samples 0 ... 15, crop (0.25, 0.25) - (0.75, 0.75),
//                              discard: a new 2 x 2 image with the samples 5, 6, 9, 10 (the rows from the top), the
//                              old image untouched, the node drawn in the rectangle [0.5 0 0 0.5 0.25 0.25] x M.
//   cropDiscardRoundsOutward   the rectangle (0.3, 0.3) - (0.7, 0.7) of the same image keeps the same four samples.
//   cropDiscardJpeg            a JPEG stays /DCTDecode with the new size; a JPXDecode image is refused.
//   cropDiscardSoftMask        the mask is cropped to the same rectangle.
//   setInterpolate             /Interpolate true on an image used on two pages: both uses read it; undo removes it;
//                              an inline image and a direct image are refused.
//   everyCommandUndoRedo, everyCommandJson   as contract 2 (the JSON with PDFContentEditSession::setScriptFiles).
// Mutations to name: the old keys dropped at Replace; /Metadata or /AF kept at Replace; the orientation of the old
// image not divided out; AddImage not remembering the orientation; every key of an inline image copied; the crop
// rectangle not mapped by M; W* written; the samples converted to RGB at Discard; the rectangle rounded inward;
// /Interpolate set on a copy for one use only.

/// The commands of the images (see the head of this file)
class PDF4QTLIBCORESHARED_EXPORT PDFContentImageCommands
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFContentImageCommands)

public:
    PDFContentImageCommands() = delete;

    /// JSON keys of the operations of this file (besides "type", "id", "parent", "index", "matrix")
    static constexpr const char* KEY_IMAGE = "image";
    static constexpr const char* KEY_INTERPOLATE = "interpolate";
    static constexpr const char* KEY_RECT = "rect";
    static constexpr const char* KEY_DISCARD = "discard";

    /// AddImage, JSON "add_image"
    /// \param parent The parent of the new image
    /// \param index Index among the children of the parent as they are before the command, -1 = at the end
    /// \param image The source (not nullptr)
    /// \param matrix The unit square of the image -> the default space of the container of the parent
    /// \param isInterpolated /Interpolate true ("Smooth when enlarged")
    static PDFContentCommandPointer createAddImage(PDFContentNodeReference parent, PDFInteger index, PDFContentImageSourcePointer image, const QTransform& matrix, bool isInterpolated);

    /// AddImage of a vector picture: one group of paths
    /// \param matrix The space of the picture -> the default space of the container of the parent
    static PDFContentCommandPointer createAddVectorPicture(PDFContentNodeReference parent, PDFInteger index, PDFContentVectorPicturePointer picture, const QTransform& matrix);

    /// ReplaceImage, JSON "replace_image"
    static PDFContentCommandPointer createReplaceImage(PDFContentNodeReference image, PDFContentImageSourcePointer source, bool isInterpolated);

    /// CropImage, JSON "crop_image"
    /// \param rectangle The kept part in the unit square of the image (the origin at its lower left corner)
    /// \param isDiscard Discard the cropped pixels
    static PDFContentCommandPointer createCropImage(PDFContentNodeReference image, const QRectF& rectangle, bool isDiscard);

    /// SetImageProperties, JSON "set_image_properties"
    static PDFContentCommandPointer createSetImageProperties(PDFContentNodeReference image, bool isInterpolated);

    /// The crop group of an image (the head of this file, "Crop again"): the Group node, when the image is the only
    /// object of a clipping group, whose clipping path is one rectangle or one parallelogram; not valid otherwise.
    /// Any thread (the container is immutable); the children of the parent of the node, once.
    static PDFContentNodeId getCropGroup(const PDFContentContainer& container, PDFContentNodeId imageId);

    /// The kept part of an image in its unit square: the clipping path of its crop group mapped back by the matrix
    /// of the override of the image; the whole unit square for an image without a crop group; no value for a node,
    /// which is no Image, or a matrix, which cannot be inverted
    static std::optional<QRectF> getCropRectangle(const PDFContentContainer& container, PDFContentNodeId imageId);
};

}   // namespace pdf

#endif // PDFCONTENTCOMMANDS_IMAGES_H
