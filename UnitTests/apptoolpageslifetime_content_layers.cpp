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

// The lifetime scenarios of Edit Content, stage E4, package P42 (the tab Layers, the cards Layer and Layer and tag;
// zadani_overeni.md 8, zadani_gui.md 4.14). The names of the scenarios begin with "contentlayers" (unique among all
// scenarios, no '-'). To write: a new layer with its name edited in the row and the tab retired meanwhile, the drag of
// an object onto a row of a layer, the dialog Delete Layer open while the tool is closed and while the document gets
// a new version, the background jobs of the counts and of the uses running while the service is retired (the job is
// canceled and never waited for), a layer hidden in the editor while the scene is built again.

#include "apptoolpageslifetime.h"

void ToolPagesLifetimePackages::registerContentLayersScenarios(std::vector<ToolPagesLifetimeScenario>* scenarios)
{
    // The package adds its scenarios here (the skeleton of stage E4: the file, its build and its call exist)
    Q_UNUSED(scenarios);
}
