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

#include "pdfappocrfeatures.h"

#include <QWidget>

#include <set>

namespace pdf
{

/// The table of the features and the features built by the stages after O1
class PDFAppOcrFeaturesHelper
{
public:
    PDFAppOcrFeaturesHelper() = delete;

    struct Row
    {
        PDFAppOcrFeature feature;
        int stage;
        const char* name;
    };

    static const std::vector<Row>& getRows()
    {
        using Feature = PDFAppOcrFeature;
        static const std::vector<Row> rows =
        {
            { Feature::Frame, 1, "Frame" },
            { Feature::PageList, 1, "PageList" },
            { Feature::PanelTabs, 1, "PanelTabs" },
            { Feature::NoEngineNotice, 1, "NoEngineNotice" },
            { Feature::Recognition, 2, "Recognition" },
            { Feature::PageSelection, 2, "PageSelection" },
            { Feature::PageDetails, 2, "PageDetails" },
            { Feature::LanguagesMenu, 2, "LanguagesMenu" },
            { Feature::ViewMenu, 2, "ViewMenu" },
            { Feature::RecognitionCard, 2, "RecognitionCard" },
            { Feature::ProfileMenu, 2, "ProfileMenu" },
            { Feature::CanvasImages, 2, "CanvasImages" },
            { Feature::ApplyToPdf, 2, "ApplyToPdf" },
            { Feature::ReviewTab, 3, "ReviewTab" },
            { Feature::FindTab, 3, "FindTab" },
            { Feature::OnlyReviewedWords, 3, "OnlyReviewedWords" },
            { Feature::RegionsMenu, 4, "RegionsMenu" },
            { Feature::ProjectMenu, 4, "ProjectMenu" },
            { Feature::ExportMenu, 4, "ExportMenu" },
            { Feature::ImageSection, 4, "ImageSection" },
            { Feature::OutputSection, 4, "OutputSection" },
            { Feature::LanguageManager, 5, "LanguageManager" },
            { Feature::Tutorial, 7, "Tutorial" }
        };
        return rows;
    }

    static const Row* findRow(PDFAppOcrFeature feature)
    {
        for (const Row& row : getRows())
        {
            if (row.feature == feature)
            {
                return &row;
            }
        }
        return nullptr;
    }

    /// The features of later stages their parts have declared built
    static std::set<PDFAppOcrFeature>& getBuilt()
    {
        static std::set<PDFAppOcrFeature> built;
        return built;
    }
};

int PDFAppOcrFeatures::getStage(PDFAppOcrFeature feature)
{
    const PDFAppOcrFeaturesHelper::Row* row = PDFAppOcrFeaturesHelper::findRow(feature);
    return row ? row->stage : 8;
}

bool PDFAppOcrFeatures::isBuilt(PDFAppOcrFeature feature)
{
    return getStage(feature) <= 1 || PDFAppOcrFeaturesHelper::getBuilt().count(feature) > 0;
}

void PDFAppOcrFeatures::setBuilt(PDFAppOcrFeature feature, bool isBuilt)
{
    if (isBuilt)
    {
        PDFAppOcrFeaturesHelper::getBuilt().insert(feature);
    }
    else
    {
        PDFAppOcrFeaturesHelper::getBuilt().erase(feature);
    }
}

void PDFAppOcrFeatures::reset()
{
    PDFAppOcrFeaturesHelper::getBuilt().clear();
}

bool PDFAppOcrFeatures::apply(QWidget* control, PDFAppOcrFeature feature)
{
    return apply(control, feature, true);
}

bool PDFAppOcrFeatures::apply(QWidget* control, PDFAppOcrFeature feature, bool isWanted)
{
    const bool isShown = isBuilt(feature) && isWanted;
    if (control)
    {
        control->setVisible(isShown);
    }
    return isShown;
}

std::vector<PDFAppOcrFeature> PDFAppOcrFeatures::getFeatures()
{
    std::vector<PDFAppOcrFeature> features;
    for (const PDFAppOcrFeaturesHelper::Row& row : PDFAppOcrFeaturesHelper::getRows())
    {
        features.push_back(row.feature);
    }
    return features;
}

const char* PDFAppOcrFeatures::getName(PDFAppOcrFeature feature)
{
    const PDFAppOcrFeaturesHelper::Row* row = PDFAppOcrFeaturesHelper::findRow(feature);
    return row ? row->name : "";
}

}   // namespace pdf
