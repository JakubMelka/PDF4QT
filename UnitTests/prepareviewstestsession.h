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

#ifndef PREPAREVIEWSTESTSESSION_H
#define PREPAREVIEWSTESTSESSION_H

// The scripted session of Prepare Scanned Pages of the tests of the package PREPVIEWS (the table view, the result
// view, the question of the text layer and the result facts; UnitTestsAppToolPrepareViews and the lifetime scenario
// prepareviews): the row writes the facts and the settings of the pages, the forecast and the changed pages with a
// text layer; the session counts what it was asked and emits its signals when the row says so. The rule of the angle
// is the one of the contract of PDFScanPreparationSession (finite, within +-PDFScanPreparation::MaximumDeskewAngle).
// No Q_OBJECT: the signals are those of the base class.

#include "pdfscanpreparationsession.h"

#include <QSize>

#include <cmath>
#include <memory>
#include <set>
#include <utility>
#include <vector>

class PrepareViewsTestSession : public pdf::PDFScanPreparationSession
{
public:
    explicit PrepareViewsTestSession(QObject* parent) : pdf::PDFScanPreparationSession(parent) { }

    /// The text of the refusal of an angle (the test compares the view with it)
    static QString getAngleRefusal() { return QStringLiteral("The angle must be between -10° and 10°."); }

    /// \p count pages of A4, nothing detected, the default settings
    void setPages(pdf::PDFInteger count)
    {
        facts.assign(size_t(count), pdf::PDFScanPreparationPageFacts());
        settings.assign(size_t(count), pdf::PDFScanPreparationPageSettings());
        for (pdf::PDFInteger i = 0; i < count; ++i)
        {
            facts[size_t(i)].pageIndex = i;
            facts[size_t(i)].visibleSize = QSizeF(595.0, 842.0);
            facts[size_t(i)].firstOutputPage = i;
        }
    }

    /// A new revision of the same pages (revisionChanged)
    void newRevision()
    {
        ++revision;
        Q_EMIT revisionChanged();
    }

    /// The answer of the last render request: \p imageCount pictures of \p size (the page, the revision and the
    /// generation of that request unless the row gives others)
    pdf::PDFScanPreparationPreview createPreview(int imageCount, QSize size = QSize(40, 56)) const
    {
        pdf::PDFScanPreparationPreview preview;
        preview.outcome = pdf::PDFOCRPartOutcome::done();
        preview.revision = revision;
        preview.generation = previewRequests.empty() ? generation : previewRequests.back().generation;
        preview.pageIndex = previewRequests.empty() ? -1 : previewRequests.back().pageIndex;
        for (int i = 0; i < imageCount; ++i)
        {
            QImage image(size, QImage::Format_ARGB32_Premultiplied);
            image.fill(Qt::white);
            preview.images.push_back(image);
        }
        return preview;
    }

    // ---------------------------------------------------------------- the session

    virtual quint64 getRevision() const override { return revision; }
    virtual pdf::PDFInteger getPageCount() const override { return pdf::PDFInteger(facts.size()); }

    virtual pdf::PDFScanPreparationPageSettings getPageSettings(pdf::PDFInteger pageIndex) const override
    {
        ++settingsReads;
        askedPages.insert(pageIndex);
        return isPage(pageIndex) ? settings[size_t(pageIndex)] : pdf::PDFScanPreparationPageSettings();
    }

    virtual pdf::PDFOCRPartOutcome checkPageSettings(pdf::PDFInteger pageIndex, const pdf::PDFScanPreparationPageSettings& value) const override
    {
        ++checks;
        if (!isPage(pageIndex))
        {
            return pdf::PDFOCRPartOutcome::refused(QStringLiteral("No such page."));
        }
        if (!std::isfinite(value.deskewAngle) || std::abs(value.deskewAngle) > pdf::PDFScanPreparation::MaximumDeskewAngle)
        {
            return pdf::PDFOCRPartOutcome::refused(getAngleRefusal());
        }
        return pdf::PDFOCRPartOutcome::done();
    }

    virtual pdf::PDFOCRPartOutcome setPageSettings(pdf::PDFInteger pageIndex, const pdf::PDFScanPreparationPageSettings& value) override
    {
        const pdf::PDFOCRPartOutcome outcome = checkPageSettings(pageIndex, value);
        if (!outcome.isDone())
        {
            return outcome;
        }
        ++writes;
        settings[size_t(pageIndex)] = value;
        settings[size_t(pageIndex)].isDeskewEdited = true;
        ++generation;
        Q_EMIT pageChanged(qint64(pageIndex));
        return outcome;
    }

    virtual quint64 getSettingsGeneration() const override { return generation; }

    virtual pdf::PDFScanPreparationPageFacts getPageFacts(pdf::PDFInteger pageIndex) const override
    {
        ++factsReads;
        askedPages.insert(pageIndex);
        return isPage(pageIndex) ? facts[size_t(pageIndex)] : pdf::PDFScanPreparationPageFacts();
    }

    virtual pdf::PDFScanPreparationForecast getForecast() const override { return forecast; }
    virtual std::vector<pdf::PDFInteger> getChangedPagesWithTextLayer() const override { return layerPages; }

    virtual pdf::PDFOCRPartOutcome requestPreview(pdf::PDFInteger pageIndex, QSize maximumSize) override
    {
        PreviewRequest request;
        request.pageIndex = pageIndex;
        request.size = maximumSize;
        request.generation = generation;
        previewRequests.push_back(request);
        return previewOutcome;
    }

    virtual void cancelPreview() override { ++*cancelPreviews; }
    virtual void cancel() override { ++*cancels; }

    // ---------------------------------------------------------------- the script and the records

    struct PreviewRequest
    {
        pdf::PDFInteger pageIndex = -1;
        QSize size;
        quint64 generation = 0;
    };

    quint64 revision = 1;
    quint64 generation = 1;
    std::vector<pdf::PDFScanPreparationPageFacts> facts;
    std::vector<pdf::PDFScanPreparationPageSettings> settings;
    pdf::PDFScanPreparationForecast forecast;
    std::vector<pdf::PDFInteger> layerPages;
    pdf::PDFOCRPartOutcome previewOutcome = pdf::PDFOCRPartOutcome::done();

    mutable std::set<pdf::PDFInteger> askedPages;
    mutable int factsReads = 0;
    mutable int settingsReads = 0;
    mutable int checks = 0;
    int writes = 0;
    std::vector<PreviewRequest> previewRequests;
    std::shared_ptr<int> cancelPreviews = std::make_shared<int>(0);    ///< Outlives the session
    std::shared_ptr<int> cancels = std::make_shared<int>(0);

private:
    bool isPage(pdf::PDFInteger pageIndex) const { return pageIndex >= 0 && size_t(pageIndex) < facts.size(); }
};

#endif // PREPAREVIEWSTESTSESSION_H
