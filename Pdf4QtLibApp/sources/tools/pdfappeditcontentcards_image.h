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

#ifndef PDFAPPEDITCONTENTCARDS_IMAGE_H
#define PDFAPPEDITCONTENTCARDS_IMAGE_H

#include "pdfappglobal.h"

namespace pdf
{

class PDFAppEditContentRegistry;

// Edit Content, stage E3, package P33 (cards of the images). Plan: zadani_gui.md 4.19, the rows "Image, Actions"
// (the data of the image, Replace..., Crop, Save Image..., Smooth when enlarged; commands ReplaceImage, CropImage,
// SetImageProperties) and Crop (X, Y, W, H, Discard the cropped pixels, Crop, Cancel Crop; command CropImage); the
// frames -image-selected, -image-crop, -image-place. Three cards: IMAGE (the sections Image and Actions; while the
// tool Image places a file, its section Image shows the chosen file), PLACING (the frame -image-place: Smooth when
// enlarged of the next image, PDFAppEditContentOptions::IMAGE_SMOOTH; shown while the tool Image has a file to
// place) and CROP (the mode IMAGE_CROP). The buttons start the actions IMAGE_REPLACE, IMAGE_CROP, IMAGE_SAVE. The
// card classes are private to the .cpp.

/// The entries of this file for the registry: the cards Image, Placing and Crop
class PDF4QTLIBAPPSHARED_EXPORT PDFAppEditContentImageCards
{
public:
    PDFAppEditContentImageCards() = delete;

    static void registerParts(PDFAppEditContentRegistry* registry);
};

}   // namespace pdf

#endif // PDFAPPEDITCONTENTCARDS_IMAGE_H
