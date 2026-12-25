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

#ifndef PDFAPPSCANMENU_H
#define PDFAPPSCANMENU_H

#include "pdfappglobal.h"
#include "pdfapptoolpanelpopup.h"

#include <QPointer>
#include <QString>

#include <optional>
#include <vector>

class QToolButton;

namespace pdf
{

/// One row of a menu of the toolbar of Scan to PDF: a value
struct PDFAppScanMenuRow
{
    enum class Kind
    {
        Choice,     ///< One of the values, the chosen one has the check mark
        Command     ///< Does something ("Reload devices")
    };

    int value = 0;                          ///< What chosen says; one of each menu
    QString title;
    QString description;
    QString iconName;
    Kind kind = Kind::Choice;
    bool hasDividerBefore = false;
    bool isDataTitle = false;               ///< The title is a name of a scanner, no text of the application
    bool isEnabled = true;
    std::optional<PDFThemeColors::Color> swatchColor;   ///< The tile is a sample of the color instead of the icon

    bool operator==(const PDFAppScanMenuRow&) const = default;
};

/// A menu of the toolbar of Scan to PDF (the frames convert-scan-menus, -menus-paper): the panel of a tool, whose rows
/// change with the scanner. setRows makes only what differs: the same rows get new texts in their place, so the row,
/// which the user has just clicked, stays; other rows are made again (the old ones are closed from the event loop, a
/// row may be the sender of the change).
///
/// A click closes the menu and emits chosen, the last thing the menu does. The menu knows no workspace: the check mark
/// is the one of setRows, a refused choice is shown by calling it again.
///
/// Ownership: a child of its button.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppScanMenu : public PDFAppToolPanelPopup
{
    Q_OBJECT

private:
    using BaseClass = PDFAppToolPanelPopup;

public:
    explicit PDFAppScanMenu(PDFAppDocumentView* view, int panelWidth, QToolButton* button);
    virtual ~PDFAppScanMenu() override;

    /// The rows from the top
    /// \param rows The rows, each value once
    /// \param chosenValue The value with the check mark, std::nullopt = none
    void setRows(const std::vector<PDFAppScanMenuRow>& rows, std::optional<int> chosenValue);
    const std::vector<PDFAppScanMenuRow>& getRowData() const { return m_rowData; }
    std::optional<int> getChosenValue() const { return m_chosenValue; }

    /// The row of the value, nullptr = none
    PDFTileRow* findRow(int value) const;

Q_SIGNALS:
    void chosen(int value);

private:
    void onRowClicked();
    void fillRow(PDFTileRow* row, const PDFAppScanMenuRow& rowData) const;

    /// The rows differ only by their texts
    bool isSameStructure(const std::vector<PDFAppScanMenuRow>& rows) const;

    std::vector<PDFAppScanMenuRow> m_rowData;
    std::optional<int> m_chosenValue;
    std::vector<QPointer<PDFTileRow>> m_tileRows;       ///< In the order of m_rowData
    std::vector<QPointer<QWidget>> m_dividers;
};

}   // namespace pdf

#endif // PDFAPPSCANMENU_H
