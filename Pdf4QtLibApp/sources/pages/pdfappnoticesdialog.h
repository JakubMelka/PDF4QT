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

#ifndef PDFAPPNOTICESDIALOG_H
#define PDFAPPNOTICESDIALOG_H

#include "pdfappglobal.h"
#include "pdfappaboutinfo.h"
#include "pdfapphomedialogs.h"

#include "pdffluentwidgets.h"

#include <QPointer>
#include <QPushButton>

#include <vector>

namespace pdf
{

/// Third-party notices of About: the texts of the licenses of the libraries, fonts and
/// data of PDF4QT, which are installed with it, read without the network. The field
/// Library chooses the text; a library, whose text is not installed, says so with the
/// name of its license and its home page. View on GitHub (the page About connects it)
/// opens the texts of the repository.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppNoticesDialog : public PDFAppCardDialog
{
    Q_OBJECT

private:
    using BaseClass = PDFAppCardDialog;

public:
    /// Width of the card: a line of 80 characters of a license fits
    static constexpr int CARD_WIDTH = 720;

    /// Height of the text; a low window has less
    static constexpr int TEXT_HEIGHT = 380;
    static constexpr int MINIMUM_TEXT_HEIGHT = 96;

    explicit PDFAppNoticesDialog(std::vector<PDFAppThirdPartyLibrary> libraries, QWidget* parent);
    virtual ~PDFAppNoticesDialog() override;

    PDFComboBox* getLibraryField() const { return m_libraryField; }
    PDFPlainTextEdit* getTextView() const { return m_textView; }
    QPushButton* getGitHubButton() const { return m_gitHubButton; }
    QPushButton* getCloseButton() const { return m_closeButton; }

    /// License of the chosen library, as the line below the field shows it
    QString getLicenseText() const;

    virtual void setVisible(bool visible) override;

protected:
    virtual void changeEvent(QEvent* event) override;

private:
    static int getCardWidth(const QWidget* parent);

    /// Texts of the dialog in the current language
    void retranslate();

    /// The text gets the height, which the rest of the card leaves in the window
    void updateTextHeight();

    void onLibraryChanged();
    void onCloseClicked();

    std::vector<PDFAppThirdPartyLibrary> m_libraries;
    QPointer<PDFLabel> m_libraryLabel;
    QPointer<PDFComboBox> m_libraryField;
    QPointer<PDFLabel> m_licenseLabel;
    QPointer<PDFPlainTextEdit> m_textView;
    QPointer<QPushButton> m_gitHubButton;
    QPointer<QPushButton> m_closeButton;
};

}   // namespace pdf

#endif // PDFAPPNOTICESDIALOG_H
