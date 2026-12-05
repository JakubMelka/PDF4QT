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

#ifndef PDFAPPEDITCONTENTPANELS_LAYERS_H
#define PDFAPPEDITCONTENTPANELS_LAYERS_H

#include "pdfappglobal.h"

namespace pdf
{

class PDFAppEditContentRegistry;

// Edit Content, stage E4, package P42 (layers). Plan: zadani_gui.md 4.18 (the tab Layers); zadani.md QE.5, 12.2; the
// frames -layers, -layers-new, -layers-assign, -layers-hidden, -objects-context-menu. Core: pdfcontentlayers.h
// (contract 4), pdfcontentcommands_layers.h (contracts 5, 6), pdfoptionalcontentwriter.h (contract 7).
//
// What this file registers:
//  - the service PDFAppEditContentServiceIds::LAYERS (registered first): the state of the layers of the GUI, which
//    outlives the parts - the selected layer, the request of the model (PDFContentEditSession::requestLayers when the
//    tool opens and after sessionReplaced), the one background job of the counts and the one of the uses
//    (QtConcurrent::run with a PDFOperationControl; each reads only the document of
//    PDFContentEditSession::getDocumentWithReplacedObjects; canceled and not waited for, when the service is retired).
//  - the tab PDFAppEditContentTabEntry::TAB_LAYERS: the tree of PDFContentLayersModel::getOrder (labels, sublayers),
//    then the layers the order does not name, the new row, "Not in a layer"; the eye of a row is
//    PDFContentEditSession::setLayerHidden (the editor only), the lock of a row is an indicator of /Locked; the counts
//    (PDFContentLayers::countObjects, PDFContentLayerCounts). The slots of the item view react from the event loop
//    (PDFAppItemViewSignalRelay).
//  - the actions LAYER_NEW, LAYER_RENAME, LAYER_DELETE (the dialog by PDFAppDialogAnswer - no nested event loop -,
//    its page count from PDFContentLayerUsage), LAYER_SELECT_ON_PAGE and MOVE_TO_LAYER (a row of the context menu of
//    an object with the choices of PDFAppEditContentActionEntry::getChoices: None, the layers; AssignLayer).
//  - the drop of objects onto a row of a layer: the canvas starts the drag itself (PDFAppEditContentCanvas, the MIME
//    type NODES_MIME_TYPE of pdfappeditcontentview.h, since stage E1); the list of the tab accepts it and executes
//    AssignLayer for the dragged nodes. The status text of the drag: PDFAppEditContentContext::setPartStatusText with
//    isShownOverTools.
//  - the label "Hidden layer · <name>" of the objects of a layer hidden in the editor: an overlay entry of this
//    file (PDFAppEditContentRegistry::addOverlay). The dashed outlines come from the items of E1 by themselves:
//    PDFContentEditSession::isNodeHidden answers for the content of a hidden layer, and
//    PDFContentEditSession::getHidingLayer says which layer hides a node.
//  - the status texts of the tab (a selected layer, a new layer, a hidden layer): setPartStatusText.
//
// The classes of the tab are private to the .cpp.

/// The entries of this file for the registry: the service of the layers, the tab Layers, its actions
class PDF4QTLIBAPPSHARED_EXPORT PDFAppEditContentLayersPanel
{
public:
    PDFAppEditContentLayersPanel() = delete;

    static void registerParts(PDFAppEditContentRegistry* registry);
};

}   // namespace pdf

#endif // PDFAPPEDITCONTENTPANELS_LAYERS_H
