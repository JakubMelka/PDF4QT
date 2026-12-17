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

#include "pdfappocrpagelist.h"
#include "pdfappdocumentpanels_common.h"
#include "pdfapplocale.h"
#include "pdfappocrcontributions.h"
#include "pdfappocrfeatures.h"
#include "pdfappocrworkspace.h"
#include "pdfdeferreddeletion.h"
#include "pdffluentwidgets.h"
#include "pdfocrdocumentstate.h"

#include <QVBoxLayout>

#include <limits>

namespace pdf
{

// -------------------------------------------------------------------------
// PDFAppOcrPageListModel
// -------------------------------------------------------------------------

PDFAppOcrPageListModel::PDFAppOcrPageListModel(PDFAppOcrWorkspace* workspace, QObject* parent) :
    BaseClass(parent),
    m_workspace(workspace)
{
    if (PDFOCRDocumentState* state = workspace ? workspace->getState() : nullptr)
    {
        // The state is a child of the workspace: a foreign sender
        PDFDeferredDeletion::connect(state, &PDFOCRDocumentState::revisionChanged, this, &PDFAppOcrPageListModel::onRevisionChanged);
        PDFDeferredDeletion::connect(state, &PDFOCRDocumentState::pageChanged, this, &PDFAppOcrPageListModel::onPageChanged);
        PDFDeferredDeletion::connect(state, &PDFOCRDocumentState::pagesChanged, this, &PDFAppOcrPageListModel::onPagesChanged);
        m_rowCount = int(qMin<PDFInteger>(state->getPageCount(), std::numeric_limits<int>::max()));
    }
}

PDFAppOcrPageListModel::~PDFAppOcrPageListModel()
{

}

int PDFAppOcrPageListModel::rowCount(const QModelIndex& parent) const
{
    return parent.isValid() ? 0 : m_rowCount;
}

QVariant PDFAppOcrPageListModel::data(const QModelIndex& index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_rowCount || index.column() != 0)
    {
        return QVariant();
    }

    switch (role)
    {
        case Qt::DisplayRole:
        case Qt::AccessibleTextRole:
            return getPageText(index.row());

        case PageIndexRole:
            return qlonglong(index.row());

        default:
            break;
    }
    return QVariant();
}

QModelIndex PDFAppOcrPageListModel::getIndex(PDFInteger pageIndex) const
{
    return pageIndex >= 0 && pageIndex < m_rowCount ? index(int(pageIndex), 0) : QModelIndex();
}

PDFInteger PDFAppOcrPageListModel::getPageIndex(const QModelIndex& index) const
{
    return index.isValid() && index.model() == this && index.row() < m_rowCount ? PDFInteger(index.row()) : PDFInteger(-1);
}

QString PDFAppOcrPageListModel::getPageText(PDFInteger pageIndex)
{
    // "Page 12" (frame convert-ocr, the title of a page row)
    return tr("Page %1").arg(PDFAppLocale::formatNumber(pageIndex + 1));
}

void PDFAppOcrPageListModel::onRevisionChanged()
{
    const PDFOCRDocumentState* state = m_workspace ? m_workspace->getState() : nullptr;
    const int rowCount = state ? int(qMin<PDFInteger>(state->getPageCount(), std::numeric_limits<int>::max())) : 0;

    // The rows are the pages of the new revision: everything a view has read is old
    beginResetModel();
    m_rowCount = rowCount;
    endResetModel();
}

void PDFAppOcrPageListModel::onPageChanged(qint64 pageIndex)
{
    const QModelIndex changedIndex = getIndex(pageIndex);
    if (changedIndex.isValid())
    {
        Q_EMIT dataChanged(changedIndex, changedIndex);
    }
}

void PDFAppOcrPageListModel::onPagesChanged()
{
    if (m_rowCount > 0)
    {
        Q_EMIT dataChanged(index(0, 0), index(m_rowCount - 1, 0));
    }
}

// -------------------------------------------------------------------------
// PDFAppOcrPageListPart
// -------------------------------------------------------------------------

PDFAppOcrPageListPart::PDFAppOcrPageListPart(PDFAppOcrWorkspace* workspace, QWidget* parent) :
    BaseClass(parent),
    m_workspace(workspace)
{
    setObjectName(QStringLiteral("ocrLeftPanel"));

    // The list fills the side panel (PDFAppToolSidePanel::setContent reads the vertical stretch)
    QSizePolicy policy = sizePolicy();
    policy.setVerticalPolicy(QSizePolicy::Expanding);
    policy.setVerticalStretch(1);
    setSizePolicy(policy);

    QVBoxLayout* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    // The place of the page selection (stage O2)
    QWidget* selectionSlot = new QWidget(this);
    selectionSlot->setObjectName(QStringLiteral("ocrPageSelection"));
    QVBoxLayout* selectionLayout = new QVBoxLayout(selectionSlot);
    selectionLayout->setContentsMargins(0, 0, 0, 0);
    selectionLayout->setSpacing(0);
    layout->addWidget(selectionSlot);
    m_selectionSlot = selectionSlot;
    PDFAppOcrFeatures::apply(selectionSlot, PDFAppOcrFeature::PageSelection);

    m_model = new PDFAppOcrPageListModel(workspace, this);

    PDFListView* view = new PDFListView(this);
    view->setObjectName(QStringLiteral("ocrPageList"));
    view->setAccessibleName(tr("Pages"));
    view->setModel(m_model);
    view->setSelectionMode(QAbstractItemView::SingleSelection);
    view->setEditTriggers(QAbstractItemView::NoEditTriggers);
    view->setUniformItemSizes(true);
    view->setContextMenuPolicy(Qt::CustomContextMenu);
    layout->addWidget(view, 1);
    m_view = view;
    PDFAppOcrFeatures::apply(view, PDFAppOcrFeature::PageList);

    // The place of the footer of the list (stage O2)
    QWidget* footerSlot = new QWidget(this);
    footerSlot->setObjectName(QStringLiteral("ocrPageListFooter"));
    QVBoxLayout* footerLayout = new QVBoxLayout(footerSlot);
    footerLayout->setContentsMargins(0, 0, 0, 0);
    footerLayout->setSpacing(0);
    layout->addWidget(footerSlot);
    m_footerSlot = footerSlot;
    PDFAppOcrFeatures::apply(footerSlot, PDFAppOcrFeature::PageSelection);

    // The choice of a row runs code of the application (the canvas shows another page): from the
    // event loop (the relay is a child of this part)
    PDFAppItemViewSignalRelay* relay = new PDFAppItemViewSignalRelay(view, this);
    connect(relay, &PDFAppItemViewSignalRelay::currentChanged, this, &PDFAppOcrPageListPart::onCurrentRowChanged);
    connect(view, &QWidget::customContextMenuRequested, this, &PDFAppOcrPageListPart::onContextMenuRequested);

    // A new revision resets the model: the view (connected first) has forgotten its current row
    connect(m_model, &QAbstractItemModel::modelReset, this, &PDFAppOcrPageListPart::onCurrentPageChanged);

    if (workspace)
    {
        // The workspace is outside of the subtree of the part
        PDFDeferredDeletion::connect(workspace, &PDFAppOcrWorkspace::currentPageChanged, this, &PDFAppOcrPageListPart::onCurrentPageChanged);
    }
    onCurrentPageChanged();
}

PDFAppOcrPageListPart::~PDFAppOcrPageListPart()
{

}

void PDFAppOcrPageListPart::registerPart()
{
    PDFAppOcrFeatures::setBuilt(PDFAppOcrFeature::PageList, true);
}

void PDFAppOcrPageListPart::onCurrentRowChanged()
{
    // The state of the view of now (the relay reports once for more changes)
    PDFListView* view = m_view.data();
    if (!view || !m_workspace || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    const PDFInteger pageIndex = m_model->getPageIndex(view->currentIndex());
    if (pageIndex >= 0)
    {
        // The last call: the slots of the other parts run
        m_workspace->setCurrentPage(pageIndex);
    }
}

void PDFAppOcrPageListPart::onCurrentPageChanged()
{
    PDFListView* view = m_view.data();
    if (!view || !m_workspace)
    {
        return;
    }

    const QModelIndex currentIndex = m_model->getIndex(m_workspace->getCurrentPage());
    if (currentIndex.isValid() && view->currentIndex() != currentIndex)
    {
        view->setCurrentIndex(currentIndex);
        view->scrollTo(currentIndex);
    }
}

void PDFAppOcrPageListPart::onContextMenuRequested(const QPoint& position)
{
    PDFListView* view = m_view.data();
    if (!view || !m_workspace || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    const PDFInteger pageIndex = m_model->getPageIndex(view->indexAt(position));
    if (pageIndex < 0)
    {
        return;
    }

    // No contribution, no menu (the workspace owns the menu; nothing waits for it)
    PDFAppOcrMenuTarget target;
    target.pageIndex = pageIndex;
    m_workspace->openMenu(PDFAppOcrMenuPoint::PageRow, target, view->viewport()->mapToGlobal(position), this);
}

}   // namespace pdf

#include "moc_pdfappocrpagelist.cpp"
