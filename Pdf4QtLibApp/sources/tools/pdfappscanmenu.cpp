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

#include "pdfappscanmenu.h"
#include "pdfdeferreddeletion.h"

#include <QLineEdit>
#include <QSignalBlocker>
#include <QToolButton>
#include <QVBoxLayout>

namespace pdf
{

PDFAppScanMenu::PDFAppScanMenu(PDFAppDocumentView* view, int panelWidth, QToolButton* button) :
    BaseClass(view, panelWidth, button)
{

}

PDFAppScanMenu::~PDFAppScanMenu() = default;

bool PDFAppScanMenu::isSameStructure(const std::vector<PDFAppScanMenuRow>& rows) const
{
    if (rows.size() != m_rowData.size())
    {
        return false;
    }
    for (size_t i = 0; i < rows.size(); ++i)
    {
        const PDFAppScanMenuRow& row = rows[i];
        const PDFAppScanMenuRow& oldRow = m_rowData[i];
        if (!m_tileRows[i] || row.value != oldRow.value || row.kind != oldRow.kind || row.hasDividerBefore != oldRow.hasDividerBefore)
        {
            return false;
        }
    }
    return true;
}

void PDFAppScanMenu::fillRow(PDFTileRow* row, const PDFAppScanMenuRow& rowData) const
{
    row->setTitle(rowData.title);
    row->setDescription(rowData.description);
    row->setIconName(rowData.iconName);
    if (rowData.swatchColor)
    {
        row->setSwatchTile(true, rowData.swatchColor);
    }
    row->setTitleKind(rowData.isDataTitle ? PDFTileRow::TextKind::Data : PDFTileRow::TextKind::Interface);
    row->setEnabled(rowData.isEnabled);
    if (rowData.kind == PDFAppScanMenuRow::Kind::Choice)
    {
        const QSignalBlocker blocker(row);
        row->setChecked(m_chosenValue == rowData.value);
    }
}

void PDFAppScanMenu::setRows(const std::vector<PDFAppScanMenuRow>& rows, std::optional<int> chosenValue)
{
    m_chosenValue = chosenValue;
    if (!isSameStructure(rows))
    {
        // The old rows leave the layout now and are deleted later: one of them may stand in its click
        for (const QPointer<PDFTileRow>& row : m_tileRows)
        {
            if (row)
            {
                getContentLayout()->removeWidget(row);
                PDFDeferredDeletion::retireLater(row);
            }
        }
        for (const QPointer<QWidget>& divider : m_dividers)
        {
            if (divider)
            {
                getContentLayout()->removeWidget(divider);
                PDFDeferredDeletion::retireLater(divider);
            }
        }
        m_tileRows.clear();
        m_dividers.clear();
        for (const PDFAppScanMenuRow& rowData : rows)
        {
            if (rowData.hasDividerBefore)
            {
                m_dividers.emplace_back(addDividerRow());
            }
            PDFTileRow* row = addRow(rowData.title, rowData.description, rowData.iconName, PDFTileRow::Kind::MenuItem);
            row->setObjectName(QStringLiteral("scanMenuRow-%1").arg(rowData.value));
            if (rowData.kind == PDFAppScanMenuRow::Kind::Choice)
            {
                row->setSelectionBehavior(PDFComponentButton::SelectionBehavior::Exclusive);
            }
            connect(row, &PDFTileRow::clicked, this, &PDFAppScanMenu::onRowClicked);
            m_tileRows.emplace_back(row);
        }
    }

    m_rowData = rows;
    for (size_t i = 0; i < m_rowData.size(); ++i)
    {
        fillRow(m_tileRows[i], m_rowData[i]);
    }
    if (isVisible())
    {
        adjustSize();
    }
}

PDFTileRow* PDFAppScanMenu::findRow(int value) const
{
    for (size_t i = 0; i < m_rowData.size(); ++i)
    {
        if (m_rowData[i].value == value)
        {
            return m_tileRows[i].data();
        }
    }
    return nullptr;
}

void PDFAppScanMenu::onRowClicked()
{
    const QObject* clickedRow = sender();
    for (size_t i = 0; i < m_rowData.size(); ++i)
    {
        if (m_tileRows[i] == clickedRow)
        {
            // The menu closes after its choice; its closed signal comes from the event loop
            const int value = m_rowData[i].value;
            close();
            Q_EMIT chosen(value);
            return;
        }
    }
}

}   // namespace pdf

#include "moc_pdfappscanmenu.cpp"
