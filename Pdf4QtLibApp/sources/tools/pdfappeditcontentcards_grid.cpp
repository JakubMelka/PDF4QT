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

// Edit Content, stage E3, package P32: the card Grid and units (the frame -grid-rulers: Units, Grid spacing, Origin, the
// check boxes Snap to the grid and Snap to guides, the note). It changes stored options only - no command, no undo step
// (zadani_gui.md 4.26).

#include "pdfappeditcontentcards_grid.h"

#include "pdfappeditcontentcards.h"
#include "pdfappeditcontentcontext.h"
#include "pdfappeditcontentregistry.h"
#include "pdfappeditcontentselection.h"
#include "pdfcomponentsections.h"
#include "pdfdocumenttool_content.h"
#include "pdffluentwidgets.h"

#include <QCheckBox>
#include <QVBoxLayout>

#include <cmath>

namespace pdf
{

/// The card Grid and units
class PDFAppEditContentGridCard : public PDFAppEditContentCard
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppEditContentGridCard)

public:
    /// The widths of the fields of the frame
    static constexpr int UNITS_WIDTH = 150;
    static constexpr int SPACING_WIDTH = 100;
    static constexpr int ORIGIN_WIDTH = 170;

    explicit PDFAppEditContentGridCard(PDFAppEditContentContext* context, QWidget* parent) :
        PDFAppEditContentCard(context, QLatin1String(PDFAppEditContentCardIds::GRID_AND_UNITS), parent)
    {
        PDFExpanderCard* section = addSection(tr("Grid and units"));
        QVBoxLayout* layout = nullptr;
        QWidget* content = PDFAppEditContentCardTools::createColumn(section, &layout);

        m_units = new PDFComboBox(content);
        m_units->setObjectName(QStringLiteral("editContentGridUnits"));
        m_units->setCompact(true);
        m_units->addItem(tr("Points"), QStringLiteral("pt"));
        m_units->addItem(tr("Millimeters"), QStringLiteral("mm"));
        m_units->addItem(tr("Inches"), QStringLiteral("in"));

        m_spacing = new PDFDoubleSpinBox(content);
        m_spacing->setObjectName(QStringLiteral("editContentGridSpacing"));
        m_spacing->setDecimals(2);
        m_spacing->setKeyboardTracking(false);
        m_spacing->setTrailingZerosHidden(true);

        m_origin = new PDFComboBox(content);
        m_origin->setObjectName(QStringLiteral("editContentGridOrigin"));
        m_origin->setCompact(true);
        m_origin->addItem(tr("Lower left corner"), QString::fromLatin1(PDFDocumentToolContent::GRID_ORIGIN_BOTTOM_LEFT));
        m_origin->addItem(tr("Upper left corner"), QString::fromLatin1(PDFDocumentToolContent::GRID_ORIGIN_TOP_LEFT));

        m_snapToGrid = new QCheckBox(tr("Snap to the grid"), content);
        m_snapToGrid->setObjectName(QStringLiteral("editContentGridSnapToGrid"));
        m_snapToGuides = new QCheckBox(tr("Snap to guides"), content);
        m_snapToGuides->setObjectName(QStringLiteral("editContentGridSnapToGuides"));

        layout->addWidget(PDFAppEditContentCardTools::createFieldRow(tr("Units"), m_units, content, UNITS_WIDTH));
        layout->addWidget(PDFAppEditContentCardTools::createFieldRow(tr("Grid spacing"), m_spacing, content, SPACING_WIDTH));
        layout->addWidget(PDFAppEditContentCardTools::createFieldRow(tr("Origin"), m_origin, content, ORIGIN_WIDTH));
        layout->addWidget(m_snapToGrid);
        layout->addWidget(m_snapToGuides);
        layout->addWidget(PDFAppEditContentCardTools::createNote(tr("Drag a guide out of a ruler. Drag it back onto the ruler to remove it."), content));
        section->setContentWidget(content);

        connect(m_units, &PDFComboBox::activated, this, &PDFAppEditContentGridCard::onUnitsActivated);
        connect(m_spacing, &PDFDoubleSpinBox::valueEntered, this, &PDFAppEditContentGridCard::onSpacingEntered);
        connect(m_origin, &PDFComboBox::activated, this, &PDFAppEditContentGridCard::onOriginActivated);
        connect(m_snapToGrid, &QCheckBox::clicked, this, &PDFAppEditContentGridCard::onSnapToGridClicked);
        connect(m_snapToGuides, &QCheckBox::clicked, this, &PDFAppEditContentGridCard::onSnapToGuidesClicked);
    }

    virtual void updateCard() override
    {
        const PDFAppEditContentContext* context = getContext();
        if (!context)
        {
            return;
        }

        const PDFAppEditContentOptions* options = context->getOptions();
        m_units->setCurrentIndex(qMax(0, m_units->findData(options->getValue(QLatin1String(PDFAppEditContentOptions::UNITS)).toString())));
        m_origin->setCurrentIndex(qMax(0, m_origin->findData(options->getValue(QLatin1String(PDFAppEditContentOptions::GRID_ORIGIN)).toString())));
        m_snapToGrid->setChecked(options->getBool(QLatin1String(PDFAppEditContentOptions::SNAP_TO_GRID)));
        m_snapToGuides->setChecked(options->getBool(QLatin1String(PDFAppEditContentOptions::SNAP_TO_GUIDES)));

        // The spacing is stored in points and shown in the units (a field with the focus keeps what the user types)
        const double factor = PDFAppEditContentCardTools::getUnitFactor(context);
        m_spacing->setDisplaySuffix(PDFAppEditContentCardTools::getUnitSuffix(context));
        if (!m_spacing->hasFocus())
        {
            m_spacing->setRange(PDFDocumentToolContent::MINIMUM_GRID_SPACING / factor, PDFDocumentToolContent::MAXIMUM_GRID_SPACING / factor);
            m_spacing->setValue(options->getValue(QLatin1String(PDFAppEditContentOptions::GRID_SPACING)).toDouble() / factor);
        }
    }

    virtual void commitPendingEdit() override
    {
        if (m_spacing && !PDFDeferredDeletion::isRetired(this))
        {
            m_spacing->commitEntry();
        }
    }

    virtual void discardPendingEdit() override
    {
        m_spacing->setValue(m_spacing->value());
    }

private:
    PDFAppEditContentOptions* getOptions() const
    {
        PDFAppEditContentContext* context = getContext();
        return context ? context->getOptions() : nullptr;
    }

    void onUnitsActivated(int index)
    {
        if (PDFAppEditContentOptions* options = getOptions(); options && index >= 0)
        {
            options->setValue(QLatin1String(PDFAppEditContentOptions::UNITS), m_units->itemData(index).toString());
        }
    }

    void onSpacingEntered(double value)
    {
        // In the units of the option, stored in points within the range of the stored parameter
        PDFAppEditContentContext* context = getContext();
        if (!context || !std::isfinite(value))
        {
            return;
        }
        const double spacing = qBound(PDFDocumentToolContent::MINIMUM_GRID_SPACING, value * PDFAppEditContentCardTools::getUnitFactor(context), PDFDocumentToolContent::MAXIMUM_GRID_SPACING);
        context->getOptions()->setValue(QLatin1String(PDFAppEditContentOptions::GRID_SPACING), spacing);
    }

    void onOriginActivated(int index)
    {
        if (PDFAppEditContentOptions* options = getOptions(); options && index >= 0)
        {
            options->setValue(QLatin1String(PDFAppEditContentOptions::GRID_ORIGIN), m_origin->itemData(index).toString());
        }
    }

    void onSnapToGridClicked(bool isChecked)
    {
        if (PDFAppEditContentOptions* options = getOptions())
        {
            options->setValue(QLatin1String(PDFAppEditContentOptions::SNAP_TO_GRID), isChecked);
        }
    }

    void onSnapToGuidesClicked(bool isChecked)
    {
        if (PDFAppEditContentOptions* options = getOptions())
        {
            options->setValue(QLatin1String(PDFAppEditContentOptions::SNAP_TO_GUIDES), isChecked);
        }
    }

    PDFComboBox* m_units = nullptr;
    PDFDoubleSpinBox* m_spacing = nullptr;
    PDFComboBox* m_origin = nullptr;
    QCheckBox* m_snapToGrid = nullptr;
    QCheckBox* m_snapToGuides = nullptr;
};

/// The entry of the card: nothing selected and the card requested (View > Grid and Units...); options only - usable in a
/// run and on a read-only page
class PDFAppEditContentGridCardEntry : public PDFAppEditContentCardEntry
{
public:
    virtual QString getId() const override { return QLatin1String(PDFAppEditContentCardIds::GRID_AND_UNITS); }

    virtual bool isShown(const PDFAppEditContentContext* context) const override
    {
        return PDFAppEditContentCardTools::isSelectionStateShown(context) && context->getSelection()->isEmpty() && context->isCardRequested(getId());
    }

    virtual bool isChangingModel() const override { return false; }

    virtual PDFAppEditContentCard* createCard(PDFAppEditContentContext* context, QWidget* parent) const override { return new PDFAppEditContentGridCard(context, parent); }
};

void PDFAppEditContentGridCards::registerParts(PDFAppEditContentRegistry* registry)
{
    registry->addCard(std::make_unique<PDFAppEditContentGridCardEntry>());
}

}   // namespace pdf
