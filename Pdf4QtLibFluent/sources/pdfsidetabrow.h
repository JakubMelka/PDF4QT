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

#ifndef PDFSIDETABROW_H
#define PDFSIDETABROW_H

#include "pdffluentglobal.h"

#include <QPointer>
#include <QWidget>

#include <vector>

class QAbstractButton;
class QButtonGroup;
class QHBoxLayout;
class QToolButton;

namespace pdf
{

/// The row of the tabs of a side panel with an icon AND a label (the right panel of Recognize
/// Text: Settings · Review · Find; frame convert-ocr). The look is the Sidebar tab of the style
/// (190:619) in its labeled variant (PDFWidgetStyleProperties::SIDEBAR_TAB_LABEL): 32 high, icon 18,
/// label Medium 13; the selected tab is tinted (bg/accent-subtle, the icon and the label accent), a
/// disabled tab is muted.
///
/// Contract:
///  - One tab is selected, or none while every tab is disabled. A disabled tab cannot be selected by
///    the pointer, the keyboard or setCurrentIndex; a selected tab that gets disabled gives the
///    selection to the nearest enabled tab (the left ones first).
///  - A disabled tab says why: its tooltip is the reason given with setTabEnabled ("Review –
///    available after the recognition") and a screen reader gets "Unavailable" and the reason as
///    its description. An enabled tab has no tooltip (its label says everything). A tab that gets
///    disabled while it is selected gives the selection - and the keyboard focus, when it had it -
///    to its neighbor BEFORE it is disabled (the focus stays in the row).
///  - A screen reader sees the row as a page tab list and each tab as a page tab, selected when
///    it is the selected one (not a toggle button); its action presses it.
///  - Keyboard: the row is ONE tab stop (the selected tab); Left / Right move the selection to the
///    next enabled tab and SKIP the disabled ones (mirrored for right-to-left), Home / End go to the
///    first / last enabled tab; no wrap.
///  - tabChosen(index) is emitted after a choice of the user (a click, a key), last; a slot may
///    delete the row. setCurrentIndex and setTabEnabled never emit.
///  - Colors only from the theme tokens through the style (never a QPalette); Fluent, GUI thread
///    only. The tabs are children of the row and go with it.
class PDF4QTLIBFLUENTSHARED_EXPORT PDFSideTabRow : public QWidget
{
    Q_OBJECT

private:
    using BaseClass = QWidget;

public:
    /// The gap of two tabs
    static constexpr int GAP = 4;

    explicit PDFSideTabRow(QWidget* parent = nullptr);
    virtual ~PDFSideTabRow() override;

    /// Adds an enabled tab; the first one becomes the selected one. \returns its index
    int addTab(const QString& iconName, const QString& label);

    int getTabCount() const { return int(m_buttons.size()); }

    /// The selected tab, -1 = none
    int getCurrentIndex() const { return m_currentIndex; }

    /// Selects an enabled tab (no signal); anything else changes nothing. \returns it is selected now
    bool setCurrentIndex(int index);

    /// Enables or disables a tab; \p reason is the tooltip and the description of a disabled tab
    void setTabEnabled(int index, bool isEnabled, const QString& reason = QString());
    bool isTabEnabled(int index) const;

    void setTabLabel(int index, const QString& label);
    QString getTabLabel(int index) const;

    /// The button of a tab (tests, the gallery); nullptr outside of the tabs
    QAbstractButton* getTabButton(int index) const;

Q_SIGNALS:
    /// The user has chosen the tab
    void tabChosen(int index);

protected:
    virtual bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void onButtonClicked(int index);

    /// Selects the tab without a signal and keeps the one tab stop on it
    void select(int index);

    /// The enabled tab next to \p index in the direction (+1 / -1); -1 = none
    int findEnabled(int index, int direction) const;

    /// The key of a tab; \returns it was taken (the last call may emit)
    bool handleKey(int key);

    QHBoxLayout* m_layout = nullptr;
    QButtonGroup* m_group = nullptr;
    std::vector<QPointer<QToolButton>> m_buttons;
    int m_currentIndex = -1;
};

}   // namespace pdf

#endif // PDFSIDETABROW_H
