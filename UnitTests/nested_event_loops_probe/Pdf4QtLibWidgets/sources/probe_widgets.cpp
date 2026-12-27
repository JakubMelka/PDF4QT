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

// Probe of UnitTests/nested_event_loops.py (--self-test): the library Pdf4QtLibWidgets is a part of the gate -
// the menu and the dialog of a manager, the drag of the annotations. Never compiled.

namespace pdf
{

void ProbeAnnotationManager::showMenu(QPoint position)
{
    QMenu menu;
    menu.exec(position); // EXPECT ENTRY
}

void ProbeAnnotationManager::editAnnotation()
{
    ProbeEditorDialog dialog(m_proxy->getWidget());
    dialog.exec(); // EXPECT ENTRY
}

void ProbeAnnotationManager::startAnnotationDrag()
{
    QDrag* drag = new QDrag(this);
    drag->exec(Qt::CopyAction); // EXPECT EXCEPTION
}

}   // namespace pdf
