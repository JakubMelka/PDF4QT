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

// The lifetime scenarios of Add Page Numbers (GUI_overhaul/page_numbers/plan.md): the panel of the position open, the box
// dragged and moved by the keys, the menus, a drawing in progress (its first corner, the cross, a right click) and the run
// to the result dialog - the test deletes the victims of every step from every signal, so each state is also left with the
// page closed under it

#include "apptoolpageslifetime.h"
#include "contenttestfonts.h"

#include "pdfapppagenumberoverlay.h"
#include "pdfapptoolgui_pagenumbers.h"
#include "pdfapptoolpagestage.h"
#include "pdfapptoolparametermodel.h"
#include "pdfapptooltoolbar.h"
#include "pdfdocumenttoolshell.h"

#include "pdfdocumenttool_pagenumbers.h"

#include <QtTest>

/// Helpers of the scenarios of Add Page Numbers
class PageNumbersLifetimeHelper
{
public:
    PageNumbersLifetimeHelper() = delete;

    using Steps = ToolPagesLifetimeSteps;
    using GUI = pdf::PDFAppPageNumbersToolGUI;
    using Overlay = pdf::PDFAppPageNumberOverlay;

    static GUI* gui(const ToolPagesLifetimeRun& run)
    {
        pdf::PDFDocumentToolShell* shell = Steps::shell(run);
        return shell ? qobject_cast<GUI*>(shell->getGUI()) : nullptr;
    }

    /// The tool opened with the family of the repository (the numbers need a font with their glyphs; contenttestfonts.h)
    static bool openTool(ToolPagesLifetimeRun& run)
    {
        if (!pdftest::ContentTestFonts::registerEmbeddableFamily() || !Steps::openTool(run))
        {
            return false;
        }
        pdf::PDFDocumentToolShell* shell = Steps::shell(run);
        if (!shell || !shell->getModel())
        {
            return false;
        }
        shell->getModel()->setValue(QString::fromLatin1(pdf::PDFDocumentToolPageNumbers::PARAMETER_FONT_FAMILY), pdftest::ContentTestFonts::getEmbeddableFamily());
        Steps::settle();
        return true;
    }

    /// A click of the mouse, whose press may delete the widget (no release then)
    static bool clickAt(QWidget* widget, const QPoint& point, Qt::MouseButton button = Qt::LeftButton)
    {
        if (!widget)
        {
            return false;
        }
        QPointer<QWidget> guard(widget);
        QTest::mousePress(widget, button, Qt::NoModifier, point);
        if (guard)
        {
            QTest::mouseRelease(widget, button, Qt::NoModifier, point);
        }
        Steps::settle();
        return true;
    }

    /// The panel of the position, a click on a cell of its grid
    static bool chooseCell(ToolPagesLifetimeRun& run, int cell)
    {
        GUI* current = gui(run);
        if (!current || !Steps::click(current->getPositionButton()))
        {
            return false;
        }
        current = gui(run);
        QPointer<pdf::PDFAppPageNumberPositionGrid> grid = current && current->getPositionPanel() ? current->getPositionPanel()->getGrid() : nullptr;
        return !grid || clickAt(grid, grid->getCellRect(cell).center());
    }

    /// A drag of the box by the mouse (inside, then its bottom right corner), whose events may delete the overlay
    static bool dragBox(ToolPagesLifetimeRun& run)
    {
        GUI* current = gui(run);
        QPointer<Overlay> overlay = current ? current->getOverlay() : nullptr;
        if (!overlay)
        {
            return false;
        }
        for (const QPoint& start : { overlay->getBoxRect().center().toPoint(), overlay->getHandleRect(Overlay::Part::BottomRight).center().toPoint() })
        {
            if (!overlay)
            {
                break;
            }
            QTest::mousePress(overlay, Qt::LeftButton, Qt::NoModifier, start);
            for (int step = 1; step <= 3 && overlay; ++step)
            {
                QTest::mouseMove(overlay, start + QPoint(8 * step, -4 * step));
            }
            if (overlay)
            {
                QTest::mouseRelease(overlay, Qt::LeftButton, Qt::NoModifier, start + QPoint(24, -12));
            }
            Steps::settle();
        }
        return true;
    }

    /// A key, whose press may delete the widget (no release then)
    static bool pressKey(QWidget* widget, Qt::Key key, Qt::KeyboardModifiers modifiers = Qt::NoModifier)
    {
        if (!widget)
        {
            return false;
        }
        QPointer<QWidget> guard(widget);
        QTest::keyPress(widget, key, modifiers);
        if (guard)
        {
            QTest::keyRelease(widget, key, modifiers);
        }
        Steps::settle();
        return true;
    }

    /// A point of the page on the stage of the canvas
    static QPoint toStage(const GUI* current, const QPointF& pagePoint)
    {
        const pdf::PDFAppToolPageCanvas* canvas = current ? current->getCanvas() : nullptr;
        const pdf::PDFAppToolPageStage* stage = canvas ? canvas->getStage(0) : nullptr;
        return stage ? stage->getPageToStageTransform().map(pagePoint).toPoint() : QPoint();
    }
};

void ToolPagesLifetimePackages::registerPageNumbersScenarios(std::vector<ToolPagesLifetimeScenario>* scenarios)
{
    using H = PageNumbersLifetimeHelper;
    using Steps = ToolPagesLifetimeSteps;

    // Add Page Numbers: the panel of the position (a cell), the menus Style and Format (Custom…), the alignment, the drag
    // and the keys of the box, Undo / Redo, the result dialog Keep
    ToolPagesLifetimeScenario pageNumbers;
    pageNumbers.name = QStringLiteral("pagenumbers");
    pageNumbers.toolId = QStringLiteral("edit.page-numbers");
    pageNumbers.hasResultDialog = true;
    pageNumbers.hasPanel = true;
    pageNumbers.prepareRun = [](ToolPagesLifetimeRun& run)
    {
        // The confirmation needs a placed box and a family with the glyphs of the numbers
        H::GUI* current = H::gui(run);
        pdf::PDFDocumentToolShell* shell = Steps::shell(run);
        if (!current || !shell || !shell->getModel() || !pdftest::ContentTestFonts::registerEmbeddableFamily())
        {
            return false;
        }
        shell->getModel()->setValue(QString::fromLatin1(pdf::PDFDocumentToolPageNumbers::PARAMETER_FONT_FAMILY), pdftest::ContentTestFonts::getEmbeddableFamily());
        Steps::settle();
        current = H::gui(run);
        if (!current)
        {
            return false;
        }
        current->choosePosition(QStringLiteral("bottom-center"));
        Steps::settle();
        return true;
    };
    pageNumbers.addSteps = [](std::vector<ToolPagesLifetimeStep>* steps)
    {
        steps->push_back(&H::openTool);
        steps->push_back([](ToolPagesLifetimeRun& run) { return H::chooseCell(run, 8); });
        steps->push_back([](ToolPagesLifetimeRun& run)
        {
            // The menu Style: Uppercase roman numerals
            H::GUI* current = H::gui(run);
            if (!current || !Steps::click(current->getStyleButton()))
            {
                return false;
            }
            current = H::gui(run);
            return !current || Steps::click(current->getStyleRow(QStringLiteral("roman-upper")));
        });
        steps->push_back([](ToolPagesLifetimeRun& run)
        {
            // The menu Format: Custom… (the field takes the focus)
            H::GUI* current = H::gui(run);
            if (!current || !Steps::click(current->getFormatButton()))
            {
                return false;
            }
            current = H::gui(run);
            return !current || Steps::click(current->getFormatRow(H::GUI::FORMAT_CUSTOM_INDEX));
        });
        steps->push_back([](ToolPagesLifetimeRun& run)
        {
            H::GUI* current = H::gui(run);
            return current && Steps::click(current->getAlignmentButton(QStringLiteral("left")));
        });
        steps->push_back(&H::dragBox);
        steps->push_back([](ToolPagesLifetimeRun& run)
        {
            H::GUI* current = H::gui(run);
            if (!current || !H::pressKey(current->getOverlay(), Qt::Key_Right))
            {
                return false;
            }
            current = H::gui(run);
            return !current || H::pressKey(current->getOverlay(), Qt::Key_Down, Qt::ShiftModifier);
        });
        steps->push_back([](ToolPagesLifetimeRun& run) { return Steps::click(Steps::toolbar(run) ? Steps::toolbar(run)->getUndoButton() : nullptr); });
        steps->push_back([](ToolPagesLifetimeRun& run) { return Steps::click(Steps::toolbar(run) ? Steps::toolbar(run)->getRedoButton() : nullptr); });
        steps->push_back([](ToolPagesLifetimeRun& run) { return Steps::confirmDialog(run, Steps::confirmToDialog(run)); });
    };
    scenarios->push_back(pageNumbers);

    // A drawing of the box in progress: Draw on the page, the first corner, the cross (C), a right click, the corners
    // again, then the run
    ToolPagesLifetimeScenario drawing;
    drawing.name = QStringLiteral("pagenumbersdrawing");
    drawing.toolId = QStringLiteral("edit.page-numbers");
    drawing.hasResultDialog = false;
    drawing.addSteps = [](std::vector<ToolPagesLifetimeStep>* steps)
    {
        steps->push_back(&H::openTool);
        steps->push_back([](ToolPagesLifetimeRun& run)
        {
            H::GUI* current = H::gui(run);
            if (!current || !Steps::click(current->getPositionButton()))
            {
                return false;
            }
            current = H::gui(run);
            return !current || !current->getPositionPanel() || Steps::click(current->getPositionPanel()->getDrawRow());
        });
        steps->push_back([](ToolPagesLifetimeRun& run)
        {
            H::GUI* current = H::gui(run);
            if (!current || !H::clickAt(current->getOverlay(), H::toStage(current, QPointF(100.0, 700.0))))
            {
                return false;
            }
            current = H::gui(run);
            if (current && H::pressKey(current->getOverlay(), Qt::Key_C))
            {
                current = H::gui(run);
                if (current)
                {
                    H::clickAt(current->getOverlay(), H::toStage(current, QPointF(150.0, 720.0)), Qt::RightButton);
                }
            }
            return true;
        });
        steps->push_back([](ToolPagesLifetimeRun& run)
        {
            H::GUI* current = H::gui(run);
            if (!current || !H::clickAt(current->getOverlay(), H::toStage(current, QPointF(100.0, 700.0))))
            {
                return false;
            }
            current = H::gui(run);
            return !current || H::clickAt(current->getOverlay(), H::toStage(current, QPointF(300.0, 740.0)));
        });
        steps->push_back([](ToolPagesLifetimeRun& run) { return Steps::confirmDialog(run, Steps::confirmToDialog(run)); });
    };
    scenarios->push_back(drawing);
}
