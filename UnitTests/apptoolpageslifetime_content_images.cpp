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

// The lifetime scenarios of Edit Content, stage E3, package P33 (the tool of the images, the placing, the crop, the
// drop of a file on the canvas, the cards Image and Placing, the picture of the clipboard; zadani_overeni.md 8,
// zadani_gui.md 4.14, 4.16, 4.22). The skeleton of the stage made the file; the package adds its scenarios here
// (their names begin with "content", are unique and have no '-': the filter of the content rows selects them; the
// form: apptoolpageslifetime_content_cards.cpp).

#include "apptoolpageslifetime.h"

void ToolPagesLifetimePackages::registerContentImagesScenarios(std::vector<ToolPagesLifetimeScenario>* scenarios)
{
    Q_UNUSED(scenarios);
}
