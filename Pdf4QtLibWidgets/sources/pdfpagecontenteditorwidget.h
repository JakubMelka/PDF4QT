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

#ifndef PDFPAGECONTENTEDITORWIDGET_H
#define PDFPAGECONTENTEDITORWIDGET_H

#include "pdfwidgetsglobal.h"
#include "pdfglobal.h"

#include <QDockWidget>
#include <QSignalMapper>

#include <set>

class QToolButton;
class QListWidgetItem;
class QGridLayout;
class QHBoxLayout;
class QDoubleSpinBox;

namespace Ui
{
class PDFPageContentEditorWidget;
}

namespace pdf
{
class PDFPageContentScene;
class PDFPageContentElement;
class PDFPageContentEditorStyleSettings;

class PDF4QTLIBWIDGETSSHARED_EXPORT PDFPageContentEditorWidget : public QDockWidget
{
    Q_OBJECT

public:
    explicit PDFPageContentEditorWidget(QWidget* parent);
    virtual ~PDFPageContentEditorWidget() override;

    /// Adds external action to the tool box
    void addAction(QAction* action);

    /// Adds the action also to the row of the most used tools, which is always
    /// visible at the top of the toolbox, as a button with a short text.
    /// \param action Action
    /// \param text Short text of the button
    void addQuickAction(QAction* action, const QString& text);

    /// Shows or hides the button, which writes the changes into the document. It is
    /// hidden by default, show it only when applyChangesRequested is handled.
    /// \param visible Is button visible?
    void setApplyChangesButtonVisible(bool visible);

    /// Shows the size of the marks in the row of the most used tools
    /// \param size Size of the marks in points
    void setMarkSize(PDFReal size);

    QToolButton* getToolButtonForOperation(int operation) const;

    /// Returns the tool tip of the button of the action. The shortcut of the action,
    /// if it has one, is appended to the first line of the tool tip of the action.
    /// \param action Action
    static QString getToolTipForAction(const QAction* action);

    /// Update items in list widget
    void updateItemsInListWidget();

    PDFPageContentScene* scene() const;
    void setScene(PDFPageContentScene* newScene);

    std::set<PDFInteger> getSelection() const;
    void setSelection(const std::set<PDFInteger>& selection);

    /// Loads style from element, element can be nullptr
    /// \param element Element
    void loadStyleFromElement(const PDFPageContentElement* element);

signals:
    void operationTriggered(int operation);
    void itemSelectionChangedByUser();

    void penChanged(const QPen& pen);
    void brushChanged(const QBrush& brush);
    void fontChanged(const QFont& font);
    void alignmentChanged(Qt::Alignment alignment);
    void textAngleChanged(pdf::PDFReal angle);
    void editElementRequest(pdf::PDFInteger elementId);

    /// The user requested to write the changes into the document
    void applyChangesRequested();

    /// The user changed the size of the marks
    void markSizeChanged(pdf::PDFReal size);

protected:
    virtual bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void onActionTriggerRequest(QObject* actionObject);
    void onActionChanged();
    void onItemSelectionChanged();
    void onItemDoubleClicked(QListWidgetItem* item);

    /// Places the buttons into the grid, so they fit into the width of the toolbox
    void updateButtonGrids();
    static void layoutButtonGrid(QGridLayout* layout, const std::vector<QWidget*>& buttons, int columnCount);

    Ui::PDFPageContentEditorWidget* ui;
    PDFPageContentEditorStyleSettings* m_settingsWidget;
    QSignalMapper m_actionMapper;
    QSignalMapper m_operationMapper;
    int m_toolBoxColumnCount;
    int m_geometryColumnCount;
    std::vector<QWidget*> m_toolButtons;
    std::vector<QWidget*> m_geometryButtons;
    QWidget* m_quickToolsWidget;
    QHBoxLayout* m_quickButtonsLayout;
    QWidget* m_markSizeWidget;
    QDoubleSpinBox* m_markSizeSpinBox;
    QSize m_toolButtonIconSize;
    PDFPageContentScene* m_scene;
    bool m_selectionChangeEnabled;
    bool m_updatesEnabled;
};

}   // namespace pdf

#endif // PDFPAGECONTENTEDITORWIDGET_H
