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

#ifndef PDFAPPEDITCONTENTTOOLS_IMAGE_H
#define PDFAPPEDITCONTENTTOOLS_IMAGE_H

#include "pdfappglobal.h"

namespace pdf
{

class PDFAppEditContentRegistry;

// Edit Content, stage E3, package P33 (images and SVG). Plan: zadani_gui.md 4.16 (the rows Image and "crop of an
// image", "a drop from outside onto the canvas"), 4.22 (a picture of the clipboard), 4.27 ("the file of an image
// cannot be read"); the frames -image-place, -image-selected, -image-crop; the core: pdfcontentimages.h (the source:
// the file is read ONCE, at the placement), pdfcontentpaintdevice.h (an SVG as paths), pdfcontentcommands_images.h.
// This file registers
//  - the tool Image (I): the file dialog (PDFAppFileDialogs::requestOpenImageFileName, never a nested loop), the
//    file read at once (a failure: a notice, back to Select), then the ghost of the image - a click places it at
//    its size, a drag sets its frame (the proportions kept; PDFAppEditContentTool::snapRectangle);
//  - the mode IMAGE_CROP: the editor of an Image node (isEditorOf: a double click, Enter) and the target of the
//    action IMAGE_CROP; its cards by getCardIds: Selection, Crop;
//  - the drop entries of an image file and of a picture (PDFAppEditContentDropEntry: canDrop touches no file; drop
//    reads the file or the picture inside of the call and requests AddImage from the event loop);
//  - the actions IMAGE_REPLACE, IMAGE_CROP, IMAGE_SAVE of the buttons of the card Image.
// The paste of a picture of the clipboard (zadani_gui.md 4.22: "an image -> AddImage") is in
// pdfappeditcontentclipboard.cpp, which this package owns in this stage for that one case. The classes are private
// to the .cpp.

/// The entries of this file for the registry (see above)
class PDF4QTLIBAPPSHARED_EXPORT PDFAppEditContentImageTools
{
public:
    PDFAppEditContentImageTools() = delete;

    static void registerParts(PDFAppEditContentRegistry* registry);
};

}   // namespace pdf

#endif // PDFAPPEDITCONTENTTOOLS_IMAGE_H
