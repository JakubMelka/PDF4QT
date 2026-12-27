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

#include "pdfappnoticesdialog.h"
#include "pdfapphomewidgets.h"
#include "pdfappmainwindow.h"

#include "pdfthemefonts.h"

#include <QEvent>
#include <QScreen>
#include <QScrollBar>
#include <QVBoxLayout>

namespace pdf
{

PDFAppNoticesDialog::PDFAppNoticesDialog(std::vector<PDFAppThirdPartyLibrary> libraries, QWidget* parent) :
    BaseClass(PDFThemeIcons::Badge::Neutral, true, QString(), QString(), getCardWidth(parent), parent),
    m_libraries(std::move(libraries))
{
    setObjectName(QStringLiteral("noticesDialog"));
    setBadgeIconName(QStringLiteral("shield"));

    // It asks nothing the window waits for: a document opened meanwhile is opened under it
    setProperty(PDFAppMainWindow::NON_BLOCKING_PROPERTY, true);

    QWidget* field = new QWidget(this);
    QVBoxLayout* fieldLayout = new QVBoxLayout(field);
    fieldLayout->setContentsMargins(0, 0, 0, 0);
    fieldLayout->setSpacing(6);
    m_libraryLabel = createFieldLabel(QString(), field);
    fieldLayout->addWidget(m_libraryLabel);
    m_libraryField = new PDFComboBox(field);
    m_libraryField->setObjectName(QStringLiteral("noticesLibraryField"));
    fieldLayout->addWidget(m_libraryField);
    m_licenseLabel = new PDFLabel(QString(), PDFThemeFonts::Role::Small, PDFThemeColors::TextTertiary, field);
    m_licenseLabel->setObjectName(QStringLiteral("noticesLicense"));
    fieldLayout->addWidget(m_licenseLabel);
    addContent(field);

    for (const PDFAppThirdPartyLibrary& library : m_libraries)
    {
        m_libraryField->addItem(library.version.isEmpty() ? library.name : QStringLiteral("%1 %2").arg(library.name, library.version));
    }

    m_textView = new PDFPlainTextEdit(this);
    m_textView->setObjectName(QStringLiteral("noticesText"));
    m_textView->setReadOnly(true);
    m_textView->setTabChangesFocus(true);
    m_textView->setFont(PDFThemeFonts::getMonospaceFont(QFont::Normal, 11));
    addContent(m_textView);

    m_gitHubButton = addActionButton(QString(), false, true);
    m_gitHubButton->setObjectName(QStringLiteral("noticesGitHubButton"));
    m_closeButton = addActionButton(QString(), true, false);
    m_closeButton->setObjectName(QStringLiteral("noticesCloseButton"));

    connect(m_libraryField.data(), &QComboBox::currentIndexChanged, this, &PDFAppNoticesDialog::onLibraryChanged);
    connect(m_closeButton.data(), &QPushButton::clicked, this, &PDFAppNoticesDialog::onCloseClicked);

    retranslate();
    m_libraryField->setFocus();
}

PDFAppNoticesDialog::~PDFAppNoticesDialog() = default;

int PDFAppNoticesDialog::getCardWidth(const QWidget* parent)
{
    constexpr int MARGIN = 16;  // The card and the edges of the window
    return parent ? qMin(CARD_WIDTH, parent->width() - 2 * MARGIN) : CARD_WIDTH;
}

QString PDFAppNoticesDialog::getLicenseText() const
{
    return m_licenseLabel ? m_licenseLabel->text() : QString();
}

void PDFAppNoticesDialog::setVisible(bool visible)
{
    if (visible && !isVisible())
    {
        ensurePolished();
        updateTextHeight();
        adjustCardSize();
    }
    BaseClass::setVisible(visible);
}

void PDFAppNoticesDialog::changeEvent(QEvent* event)
{
    BaseClass::changeEvent(event);
    if (event->type() == QEvent::LanguageChange && m_closeButton)
    {
        retranslate();
        if (isVisible())
        {
            updateTextHeight();
            adjustCardSize();
        }
    }
}

void PDFAppNoticesDialog::retranslate()
{
    setTitle(tr("Third-party notices"));
    setText(tr("PDF4QT is made of these libraries, fonts and data. Each of them has its own license."));
    m_libraryLabel->setText(tr("Library"));
    m_libraryField->setAccessibleName(tr("Library"));
    m_textView->setAccessibleName(tr("Text of the license"));
    m_gitHubButton->setText(tr("View on GitHub"));
    m_closeButton->setText(tr("Close"));
    onLibraryChanged();
}

void PDFAppNoticesDialog::updateTextHeight()
{
    if (!m_textView || !layout())
    {
        return;
    }

    constexpr int MARGIN = 16;  // The card and the edges of the window

    // The card lies over the body of the window (the target of the scrim)
    const QWidget* host = getScrimTarget();
    int available = host ? host->height() : QWIDGETSIZE_MAX;
    if (const QScreen* hostScreen = host ? host->screen() : screen())
    {
        available = qMin(available, hostScreen->availableGeometry().height());
    }

    m_textView->setFixedHeight(0);
    layout()->invalidate();
    layout()->activate();
    const QMargins shadow = getShadowMargins();
    const int chromeHeight = sizeHint().height() - shadow.top() - shadow.bottom();
    m_textView->setFixedHeight(qBound(MINIMUM_TEXT_HEIGHT, available - 2 * MARGIN - chromeHeight, TEXT_HEIGHT));
    layout()->invalidate();
    layout()->activate();
}

void PDFAppNoticesDialog::onLibraryChanged()
{
    const int index = m_libraryField ? m_libraryField->currentIndex() : -1;
    if (index < 0 || index >= int(m_libraries.size()) || !m_textView || !m_licenseLabel)
    {
        return;
    }

    const PDFAppThirdPartyLibrary& library = m_libraries[size_t(index)];
    m_licenseLabel->setText(tr("License: %1").arg(library.licenseDetails.isEmpty() ? library.license : library.licenseDetails));

    QString error;
    QString text = PDFAppAboutInfo::readLicense(library, &error);
    if (text.isEmpty())
    {
        text = tr("%1\n\nThe home page of the library: %2").arg(error, library.homepage.toString());
    }
    m_textView->setPlainText(text);
    m_textView->verticalScrollBar()->setValue(0);
}

void PDFAppNoticesDialog::onCloseClicked()
{
    accept();
}

}   // namespace pdf

#include "moc_pdfappnoticesdialog.cpp"
