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

// Edit Content, stage E3: the cards Image (the sections Image and Actions), Placing and Crop (the frames -image-selected,
// -image-place, -image-crop). The contract is the head of pdfappeditcontentcards_image.h.

#include "pdfappeditcontentcards_image.h"

#include "pdfappeditcontentcards.h"
#include "pdfappeditcontentcontext.h"
#include "pdfappeditcontentregistry.h"
#include "pdfappeditcontentselection.h"
#include "pdfappeditcontenttools.h"
#include "pdfappeditcontenttools_image.h"
#include "pdfapplocale.h"

#include "pdfcomponentsections.h"
#include "pdfcontentcommands_images.h"
#include "pdfcontenteditsession.h"
#include "pdffluentwidgets.h"

#include <QCheckBox>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QPushButton>
#include <QVBoxLayout>

#include <cmath>

namespace pdf
{

/// What the card Image shows: the data of a selected image or of the file of the tool Image
class PDFAppEditContentImageCardValues
{
public:
    bool isPlacing = false;         ///< The file of the tool Image (else a selected image)
    QString pixels;
    QString size;                   ///< "Size on the page" / "Size from the file"
    QString resolution;             ///< A selected image only
    QString colorSpace;
    QString compression;
    std::optional<bool> isInterpolated;     ///< A selected image object: /Interpolate; no value: no object (an inline image)
    PDFContentNodeReference image;
};

/// Helpers of the cards of the images
class PDFAppEditContentImageCardsHelper
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppEditContentImageCardsHelper)

public:
    PDFAppEditContentImageCardsHelper() = delete;

    /// The width of the key of a key value row (the frames: 120 px)
    static constexpr int KEY_WIDTH = 120;

    /// The tool Image is active
    static bool isImageToolActive(const PDFAppEditContentContext* context)
    {
        return context && context->getToolController()->getActiveToolId() == QLatin1String(PDFAppEditContentToolIds::IMAGE);
    }

    /// The mode IMAGE_CROP is active
    static bool isCropActive(const PDFAppEditContentContext* context)
    {
        return context && context->getToolController()->getActiveToolId() == QLatin1String(PDFAppEditContentToolIds::IMAGE_CROP);
    }

    /// The one selected Image node; not valid otherwise
    static PDFContentNodeReference getSelectedImage(const PDFAppEditContentContext* context)
    {
        if (!context || !context->getSelection())
        {
            return PDFContentNodeReference();
        }
        const PDFContentContainerPointer container = context->getContainer();
        const std::vector<PDFContentNodeReference>& nodes = context->getSelection()->getNodes();
        if (!container || nodes.size() != 1 || nodes.front().container != container->getKey())
        {
            return PDFContentNodeReference();
        }
        const PDFContentNodePointer node = container->getNode(nodes.front().node);
        return (node && node->getKind() == PDFContentNodeKind::Image) ? nodes.front() : PDFContentNodeReference();
    }

    /// The name of the compression of the last filter ("JPEG (DCT)")
    static QString getCompressionName(const QByteArray& filter)
    {
        if (filter == "DCTDecode" || filter == "DCT")
        {
            return tr("JPEG (DCT)");
        }
        if (filter == "JPXDecode")
        {
            return tr("JPEG 2000 (JPX)");
        }
        if (filter == "FlateDecode" || filter == "Fl")
        {
            return tr("Flate (ZIP)");
        }
        if (filter == "CCITTFaxDecode" || filter == "CCF")
        {
            return tr("CCITT fax");
        }
        if (filter == "JBIG2Decode")
        {
            return tr("JBIG2");
        }
        if (filter == "LZWDecode" || filter == "LZW")
        {
            return tr("LZW");
        }
        if (filter == "RunLengthDecode" || filter == "RL")
        {
            return tr("Run length");
        }
        return filter.isEmpty() ? tr("None") : QString::fromLatin1(filter);
    }

    /// The family of a color space object ("DeviceRGB", "ICCBased")
    static QString getColorSpaceName(const PDFContentEditSession* session, const PDFObject& colorSpace)
    {
        const PDFObject object = session->getObject(colorSpace);
        if (object.isName())
        {
            return QString::fromLatin1(object.getString());
        }
        if (object.isArray() && object.getArray()->getCount() >= 1)
        {
            const PDFObject family = session->getObject(object.getArray()->getItem(0));
            return family.isName() ? QString::fromLatin1(family.getString()) : QString();
        }
        return QString();
    }

    /// The last filter of an image stream
    static QByteArray getLastFilter(const PDFContentEditSession* session, const PDFDictionary* dictionary)
    {
        const PDFObject filter = session->getObject(dictionary->get("Filter"));
        if (filter.isName())
        {
            return filter.getString();
        }
        if (filter.isArray() && filter.getArray()->getCount() > 0)
        {
            const PDFObject last = session->getObject(filter.getArray()->getItem(filter.getArray()->getCount() - 1));
            return last.isName() ? last.getString() : QByteArray();
        }
        return QByteArray();
    }

    static QString formatPoints(double value) { return PDFAppLocale::getUiLocale().toString(value, 'f', 1); }

    /// The values of the state of now (see PDFAppEditContentImageCardValues)
    static PDFAppEditContentImageCardValues getValues(const PDFAppEditContentContext* context)
    {
        PDFAppEditContentImageCardValues values;
        const PDFAppEditContentImageService* service = PDFAppEditContentImageService::get(context);
        const QString dash = tr("–");
        if (isImageToolActive(context) && service && (service->hasFile() || service->isReadingFile()))
        {
            values.isPlacing = true;
            values.pixels = dash;
            values.size = dash;
            values.colorSpace = dash;
            values.compression = dash;
            const QSizeF size = service->getFileSize();
            if (!size.isEmpty())
            {
                values.size = tr("%1 × %2 pt").arg(formatPoints(size.width()), formatPoints(size.height()));
            }
            if (const PDFContentImageSourcePointer& source = service->getSource())
            {
                values.pixels = tr("%1 × %2").arg(PDFAppLocale::formatNumber(source->getPixels().width()), PDFAppLocale::formatNumber(source->getPixels().height()));
                const PDFDictionary* dictionary = source->getImage().getStream()->getDictionary();
                values.colorSpace = source->getCoding() == PDFContentImageSource::Coding::Jpeg2000 ? tr("Of the JPEG 2000 file")
                                                                                                    : getColorSpaceName(context->getSession(), dictionary->get("ColorSpace"));
                values.compression = getCompressionName(getLastFilter(context->getSession(), dictionary));
            }
            else if (service->getPicture())
            {
                values.colorSpace = QStringLiteral("DeviceRGB");
                values.compression = tr("Paths (SVG)");
            }
            return values;
        }

        values.image = getSelectedImage(context);
        const PDFContentContainerPointer container = values.image.isValid() ? context->getSession()->getContainer(values.image.container) : PDFContentContainerPointer();
        const PDFContentNodePointer node = container ? container->getNode(values.image.node) : PDFContentNodePointer();
        if (!node)
        {
            return values;
        }

        values.pixels = dash;
        values.size = dash;
        values.resolution = dash;
        values.colorSpace = dash;
        values.compression = dash;

        // The size on the page: the lengths of the two sides of the unit square on the page
        QSizeF pageSize;
        if (const std::optional<QTransform> matrix = PDFAppEditContentImageService::getImageToPageMatrix(context, values.image))
        {
            const QPointF origin = matrix->map(QPointF(0.0, 0.0));
            pageSize = QSizeF(QLineF(origin, matrix->map(QPointF(1.0, 0.0))).length(), QLineF(origin, matrix->map(QPointF(0.0, 1.0))).length());
            values.size = tr("%1 × %2 pt").arg(formatPoints(pageSize.width()), formatPoints(pageSize.height()));
        }

        const PDFContentNode::Data& data = node->getData();
        if (data.isInlineImage)
        {
            values.compression = tr("Inline image");
            return values;
        }

        const PDFObject object = data.xobject.isValid() ? context->getSession()->getObjectByReference(data.xobject)
                                                        : context->getSession()->getObject(container->getResources().getObject(PDFContentResourceCategory::XObject, data.resourceName));
        if (!object.isStream())
        {
            return values;
        }

        const PDFDictionary* dictionary = object.getStream()->getDictionary();
        const PDFObject width = context->getSession()->getObject(dictionary->get("Width"));
        const PDFObject height = context->getSession()->getObject(dictionary->get("Height"));
        if (width.isInt() && height.isInt() && width.getInteger() > 0 && height.getInteger() > 0)
        {
            values.pixels = tr("%1 × %2").arg(PDFAppLocale::formatNumber(width.getInteger()), PDFAppLocale::formatNumber(height.getInteger()));
            if (pageSize.width() > 0.0 && pageSize.height() > 0.0)
            {
                const double resolution = qMax(double(width.getInteger()) * 72.0 / pageSize.width(), double(height.getInteger()) * 72.0 / pageSize.height());
                if (std::isfinite(resolution) && resolution < 1.0e9)
                {
                    values.resolution = tr("%1 ppi").arg(PDFAppLocale::formatNumber(qint64(std::llround(resolution))));
                }
            }
        }
        const QString colorSpace = getColorSpaceName(context->getSession(), dictionary->get("ColorSpace"));
        values.colorSpace = colorSpace.isEmpty() ? dash : colorSpace;
        values.compression = getCompressionName(getLastFilter(context->getSession(), dictionary));
        if (data.xobject.isValid())
        {
            const PDFObject interpolate = context->getSession()->getObject(dictionary->get("Interpolate"));
            values.isInterpolated = interpolate.isBool() && interpolate.getBool();
        }
        return values;
    }

    /// A key value row of the frames (28 px; the key 120 px wide, text/tertiary; the value right-aligned, text/primary)
    static PDFLabel* addKeyValueRow(QGridLayout* layout, int row, const QString& key, const QString& objectName, QWidget* parent)
    {
        PDFLabel* keyLabel = PDFAppEditContentCardTools::createLabel(key, PDFThemeFonts::Role::Small, PDFThemeColors::TextTertiary, parent);
        keyLabel->setMinimumWidth(KEY_WIDTH);
        PDFLabel* valueLabel = PDFAppEditContentCardTools::createLabel(QString(), PDFThemeFonts::Role::SmallMedium, PDFThemeColors::TextPrimary, parent);
        valueLabel->setObjectName(objectName);
        valueLabel->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        layout->addWidget(keyLabel, row, 0);
        layout->addWidget(valueLabel, row, 1);
        layout->setRowMinimumHeight(row, 28);
        return valueLabel;
    }
};

// ---------------------------------------------------------------- the card Image

/// The card Image (frames -image-selected, -image-place): the section Image with the data of the image or of the file to
/// place, the section Actions (a selected image only) with Replace..., Crop, Save Image... and Smooth when enlarged
class PDFAppEditContentImageCard : public PDFAppEditContentCard
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppEditContentImageCard)

public:
    using Helper = PDFAppEditContentImageCardsHelper;

    explicit PDFAppEditContentImageCard(PDFAppEditContentContext* context, QWidget* parent) :
        PDFAppEditContentCard(context, QLatin1String(PDFAppEditContentCardIds::IMAGE), parent)
    {
        PDFExpanderCard* section = addSection(tr("Image"));
        QWidget* content = new QWidget(section);
        QGridLayout* grid = new QGridLayout(content);
        grid->setContentsMargins(0, 0, 0, 0);
        grid->setHorizontalSpacing(8);
        grid->setVerticalSpacing(0);
        m_pixels = Helper::addKeyValueRow(grid, 0, tr("Pixels"), QStringLiteral("editContentImagePixels"), content);
        m_sizeKey = PDFAppEditContentCardTools::createLabel(tr("Size on the page"), PDFThemeFonts::Role::Small, PDFThemeColors::TextTertiary, content);
        m_size = Helper::addKeyValueRow(grid, 1, QString(), QStringLiteral("editContentImageSize"), content);
        grid->addWidget(m_sizeKey, 1, 0);
        m_resolutionKey = PDFAppEditContentCardTools::createLabel(tr("Resolution"), PDFThemeFonts::Role::Small, PDFThemeColors::TextTertiary, content);
        m_resolution = Helper::addKeyValueRow(grid, 2, QString(), QStringLiteral("editContentImageResolution"), content);
        grid->addWidget(m_resolutionKey, 2, 0);
        m_colorSpace = Helper::addKeyValueRow(grid, 3, tr("Color space"), QStringLiteral("editContentImageColorSpace"), content);
        m_compression = Helper::addKeyValueRow(grid, 4, tr("Compression"), QStringLiteral("editContentImageCompression"), content);
        section->setContentWidget(content);

        m_actions = addSection(tr("Actions"), QStringLiteral("actions"));
        QVBoxLayout* layout = nullptr;
        QWidget* actions = PDFAppEditContentCardTools::createColumn(m_actions, &layout);
        QHBoxLayout* buttons = new QHBoxLayout();
        buttons->setContentsMargins(0, 0, 0, 0);
        m_replace = new QPushButton(tr("Replace…"), actions);
        m_replace->setObjectName(QStringLiteral("editContentImageReplace"));
        m_crop = new QPushButton(tr("Crop"), actions);
        m_crop->setObjectName(QStringLiteral("editContentImageCrop"));
        m_save = new QPushButton(tr("Save Image…"), actions);
        m_save->setObjectName(QStringLiteral("editContentImageSave"));
        buttons->addWidget(m_replace);
        buttons->addWidget(m_crop);
        buttons->addWidget(m_save);
        layout->addLayout(buttons);
        m_smooth = new QCheckBox(tr("Smooth when enlarged"), actions);
        m_smooth->setObjectName(QStringLiteral("editContentImageSmooth"));
        layout->addWidget(m_smooth);
        QWidget* note = PDFAppEditContentCardTools::createNote(tr("Replace keeps the frame of the current image. SVG is placed as paths, other files as an image."), actions);
        note->setObjectName(QStringLiteral("editContentImageNote"));
        layout->addWidget(note);
        m_actions->setContentWidget(actions);

        connect(m_replace, &QPushButton::clicked, this, &PDFAppEditContentImageCard::onReplaceClicked);
        connect(m_crop, &QPushButton::clicked, this, &PDFAppEditContentImageCard::onCropClicked);
        connect(m_save, &QPushButton::clicked, this, &PDFAppEditContentImageCard::onSaveClicked);
        connect(m_smooth, &QCheckBox::clicked, this, &PDFAppEditContentImageCard::onSmoothClicked);
        if (PDFAppEditContentImageService* service = PDFAppEditContentImageService::get(context))
        {
            PDFDeferredDeletion::connect(service, &PDFAppEditContentImageService::stateChanged, this, &PDFAppEditContentImageCard::onServiceChanged);
        }
    }

    virtual void updateCard() override
    {
        const PDFAppEditContentContext* context = getContext();
        if (!context)
        {
            return;
        }

        const PDFAppEditContentImageCardValues values = Helper::getValues(context);
        m_image = values.image;
        m_pixels->setText(values.pixels);
        m_sizeKey->setText(values.isPlacing ? tr("Size from the file") : tr("Size on the page"));
        m_size->setText(values.size);
        m_resolutionKey->setVisible(!values.isPlacing);
        m_resolution->setVisible(!values.isPlacing);
        m_resolution->setText(values.resolution);
        m_colorSpace->setText(values.colorSpace);
        m_compression->setText(values.compression);

        // The actions of a selected image (the file of the tool Image has the card Placing instead)
        m_actions->setVisible(!values.isPlacing);
        m_replace->setEnabled(isActionEnabled(PDFAppEditContentActionIds::IMAGE_REPLACE));
        m_crop->setEnabled(isActionEnabled(PDFAppEditContentActionIds::IMAGE_CROP));
        m_save->setEnabled(isActionEnabled(PDFAppEditContentActionIds::IMAGE_SAVE));
        m_smooth->setEnabled(values.isInterpolated.has_value() && context->isEditingAllowed() && context->isNodeChangeable(values.image));
        m_smooth->setChecked(values.isInterpolated.value_or(false));
    }

private:
    bool isActionEnabled(const char* actionId) const
    {
        const PDFAppEditContentContext* context = getContext();
        const PDFAppEditContentActionEntry* entry = context ? context->getRegistry()->findAction(QLatin1String(actionId)) : nullptr;
        return entry && entry->isVisible(context) && entry->isEnabled(context);
    }

    void trigger(const char* actionId)
    {
        if (PDFAppEditContentContext* context = getContext())
        {
            context->triggerAction(QLatin1String(actionId));
        }
    }

    void onReplaceClicked() { trigger(PDFAppEditContentActionIds::IMAGE_REPLACE); }
    void onCropClicked() { trigger(PDFAppEditContentActionIds::IMAGE_CROP); }
    void onSaveClicked() { trigger(PDFAppEditContentActionIds::IMAGE_SAVE); }

    void onSmoothClicked(bool isChecked)
    {
        PDFAppEditContentContext* context = getContext();
        if (!context || !m_image.isValid() || !context->isNodeChangeable(m_image) || PDFDeferredDeletion::isRetired(this))
        {
            return;
        }
        // A property of the image object (every use follows): SetImageProperties
        context->requestExecute(PDFContentImageCommands::createSetImageProperties(m_image, isChecked));
    }

    void onServiceChanged()
    {
        if (!PDFDeferredDeletion::isRetired(this))
        {
            updateCard();
        }
    }

    PDFLabel* m_pixels = nullptr;
    PDFLabel* m_sizeKey = nullptr;
    PDFLabel* m_size = nullptr;
    PDFLabel* m_resolutionKey = nullptr;
    PDFLabel* m_resolution = nullptr;
    PDFLabel* m_colorSpace = nullptr;
    PDFLabel* m_compression = nullptr;
    PDFExpanderCard* m_actions = nullptr;
    QPushButton* m_replace = nullptr;
    QPushButton* m_crop = nullptr;
    QPushButton* m_save = nullptr;
    QCheckBox* m_smooth = nullptr;
    PDFContentNodeReference m_image;
};

// ---------------------------------------------------------------- the card Placing

/// The card Placing (frame -image-place): Smooth when enlarged of the next placed image (the stored option IMAGE_SMOOTH)
class PDFAppEditContentPlacingCard : public PDFAppEditContentCard
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppEditContentPlacingCard)

public:
    explicit PDFAppEditContentPlacingCard(PDFAppEditContentContext* context, QWidget* parent) :
        PDFAppEditContentCard(context, QLatin1String(PDFAppEditContentCardIds::PLACING), parent)
    {
        PDFExpanderCard* section = addSection(tr("Placing"));
        QVBoxLayout* layout = nullptr;
        QWidget* content = PDFAppEditContentCardTools::createColumn(section, &layout);
        m_smooth = new QCheckBox(tr("Smooth when enlarged"), content);
        m_smooth->setObjectName(QStringLiteral("editContentPlacingSmooth"));
        layout->addWidget(m_smooth);
        QWidget* note = PDFAppEditContentCardTools::createNote(tr("JPEG and JPEG 2000 files are embedded without recompression. SVG is placed as paths, other files as an image."), content);
        note->setObjectName(QStringLiteral("editContentPlacingNote"));
        layout->addWidget(note);
        section->setContentWidget(content);

        connect(m_smooth, &QCheckBox::clicked, this, &PDFAppEditContentPlacingCard::onSmoothClicked);
    }

    virtual void updateCard() override
    {
        if (const PDFAppEditContentContext* context = getContext())
        {
            m_smooth->setChecked(context->getOptions()->getBool(QString::fromLatin1(PDFAppEditContentOptions::IMAGE_SMOOTH)));
        }
    }

    /// A setting, no command: usable while the editing is paused too
    static bool isChangingModel() { return false; }

private:
    void onSmoothClicked(bool isChecked)
    {
        if (PDFAppEditContentContext* context = getContext())
        {
            context->getOptions()->setValue(QString::fromLatin1(PDFAppEditContentOptions::IMAGE_SMOOTH), isChecked);
        }
    }

    QCheckBox* m_smooth = nullptr;
};

// ---------------------------------------------------------------- the card Crop

/// The card Crop (frame -image-crop): X, Y (from the lower left corner of the image), W, H of the kept part on the page,
/// Discard the cropped pixels, the buttons Crop and Cancel Crop. The part is the one of the service (the tool drags it).
class PDFAppEditContentCropCard : public PDFAppEditContentCard
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppEditContentCropCard)

public:
    enum Field
    {
        X,
        Y,
        Width,
        Height
    };

    explicit PDFAppEditContentCropCard(PDFAppEditContentContext* context, QWidget* parent) :
        PDFAppEditContentCard(context, QLatin1String(PDFAppEditContentCardIds::CROP), parent)
    {
        PDFExpanderCard* section = addSection(tr("Crop"));
        QVBoxLayout* layout = nullptr;
        QWidget* content = PDFAppEditContentCardTools::createColumn(section, &layout);
        const char* names[4] = { "editContentCropX", "editContentCropY", "editContentCropW", "editContentCropH" };
        const QString labels[4] = { tr("X"), tr("Y"), tr("W"), tr("H") };
        QGridLayout* grid = new QGridLayout();
        grid->setContentsMargins(0, 0, 0, 0);
        for (int i = 0; i < 4; ++i)
        {
            PDFDoubleSpinBox* field = new PDFDoubleSpinBox(content);
            field->setObjectName(QLatin1String(names[i]));
            field->setAccessibleName(labels[i]);
            field->setDecimals(1);
            field->setRange(0.0, 14400.0);
            m_fields[i] = field;
            grid->addWidget(PDFAppEditContentCardTools::createLabel(labels[i], PDFThemeFonts::Role::Small, PDFThemeColors::TextSecondary, content), i / 2, (i % 2) * 2);
            grid->addWidget(field, i / 2, (i % 2) * 2 + 1);
        }
        layout->addLayout(grid);
        m_discard = new QCheckBox(tr("Discard the cropped pixels"), content);
        m_discard->setObjectName(QStringLiteral("editContentCropDiscard"));
        layout->addWidget(m_discard);
        QWidget* note = PDFAppEditContentCardTools::createNote(tr("The crop is a clipping path around the image: the hidden pixels stay in the document and the crop can be changed later. Discarding them makes the file smaller. X and Y are measured from the lower left corner of the image."), content);
        note->setObjectName(QStringLiteral("editContentCropNote"));
        layout->addWidget(note);
        QHBoxLayout* buttons = new QHBoxLayout();
        buttons->setContentsMargins(0, 0, 0, 0);
        m_apply = new QPushButton(tr("Crop"), content);
        m_apply->setObjectName(QStringLiteral("editContentCropApply"));
        m_cancel = new QPushButton(tr("Cancel Crop"), content);
        m_cancel->setObjectName(QStringLiteral("editContentCropCancel"));
        buttons->addWidget(m_apply);
        buttons->addWidget(m_cancel);
        buttons->addStretch(1);
        layout->addLayout(buttons);
        section->setContentWidget(content);

        connect(m_fields[X], &PDFDoubleSpinBox::valueEntered, this, &PDFAppEditContentCropCard::onXEntered);
        connect(m_fields[Y], &PDFDoubleSpinBox::valueEntered, this, &PDFAppEditContentCropCard::onYEntered);
        connect(m_fields[Width], &PDFDoubleSpinBox::valueEntered, this, &PDFAppEditContentCropCard::onWidthEntered);
        connect(m_fields[Height], &PDFDoubleSpinBox::valueEntered, this, &PDFAppEditContentCropCard::onHeightEntered);
        connect(m_discard, &QCheckBox::clicked, this, &PDFAppEditContentCropCard::onDiscardClicked);
        connect(m_apply, &QPushButton::clicked, this, &PDFAppEditContentCropCard::onApplyClicked);
        connect(m_cancel, &QPushButton::clicked, this, &PDFAppEditContentCropCard::onCancelClicked);
        if (PDFAppEditContentImageService* service = PDFAppEditContentImageService::get(context))
        {
            PDFDeferredDeletion::connect(service, &PDFAppEditContentImageService::stateChanged, this, &PDFAppEditContentCropCard::onServiceChanged);
        }
    }

    virtual void updateCard() override
    {
        showPart(false);
    }

    virtual void commitPendingEdit() override
    {
        for (PDFDoubleSpinBox* field : m_fields)
        {
            field->commitEntry();
        }
    }

private:
    /// The fields show the part of the service; a field being typed in keeps its text, unless \p isForced (a value was
    /// just entered: the field shows what the service took - the old part, when it refused the entry)
    void showPart(bool isForced)
    {
        const PDFAppEditContentContext* context = getContext();
        const PDFAppEditContentImageService* service = PDFAppEditContentImageService::get(context);
        if (!service)
        {
            return;
        }

        const QSizeF imageSize = getImageSize();
        const double factor = PDFAppEditContentCardTools::getUnitFactor(context);
        const QRectF part = service->getCropPart();
        const double values[4] = { part.left() * imageSize.width(), part.top() * imageSize.height(), part.width() * imageSize.width(), part.height() * imageSize.height() };
        for (int i = 0; i < 4; ++i)
        {
            m_fields[i]->setDisplaySuffix(PDFAppEditContentCardTools::getUnitSuffix(context));
            if (isForced || !m_fields[i]->hasFocus())
            {
                m_fields[i]->setValue(values[i] / factor);
            }
        }
        m_discard->setChecked(service->isCropDiscard());
    }

    /// The size of the image on the page in points (the lengths of the sides of its unit square)
    QSizeF getImageSize() const
    {
        const PDFAppEditContentContext* context = getContext();
        const PDFAppEditContentImageService* service = PDFAppEditContentImageService::get(context);
        const std::optional<QTransform> matrix = service ? PDFAppEditContentImageService::getImageToPageMatrix(context, service->getCropTarget()) : std::nullopt;
        if (!matrix)
        {
            return QSizeF(1.0, 1.0);
        }
        const QPointF origin = matrix->map(QPointF(0.0, 0.0));
        return QSizeF(qMax(1e-9, QLineF(origin, matrix->map(QPointF(1.0, 0.0))).length()), qMax(1e-9, QLineF(origin, matrix->map(QPointF(0.0, 1.0))).length()));
    }

    /// A field entered: the part of the unit square follows (X and Y move the part, W and H size it)
    void setField(Field field, double value)
    {
        PDFAppEditContentContext* context = getContext();
        PDFAppEditContentImageService* service = PDFAppEditContentImageService::get(context);
        if (!service)
        {
            return;
        }
        const QSizeF imageSize = getImageSize();
        const double points = value * PDFAppEditContentCardTools::getUnitFactor(context);
        QRectF part = service->getCropPart();
        switch (field)
        {
            case X:
                part.moveLeft(points / imageSize.width());
                break;
            case Y:
                part.moveTop(points / imageSize.height());
                break;
            case Width:
                part.setWidth(points / imageSize.width());
                break;
            case Height:
                part.setHeight(points / imageSize.height());
                break;
        }

        // The service refuses a part narrower than its minimum (and ignores an unchanged one) without a signal: the
        // fields show what it took either way
        QPointer<PDFAppEditContentCropCard> guard(this);
        service->setCropPart(part);
        if (guard && !PDFDeferredDeletion::isRetired(this))
        {
            showPart(true);
        }
    }

    void onXEntered(double value) { setField(X, value); }
    void onYEntered(double value) { setField(Y, value); }
    void onWidthEntered(double value) { setField(Width, value); }
    void onHeightEntered(double value) { setField(Height, value); }

    void onDiscardClicked(bool isChecked)
    {
        if (PDFAppEditContentImageService* service = PDFAppEditContentImageService::get(getContext()))
        {
            service->setCropDiscard(isChecked);
        }
    }

    void onApplyClicked()
    {
        if (PDFAppEditContentImageService* service = PDFAppEditContentImageService::get(getContext()))
        {
            service->applyCrop();
        }
    }

    void onCancelClicked()
    {
        if (PDFAppEditContentImageService* service = PDFAppEditContentImageService::get(getContext()))
        {
            service->cancelCrop();
        }
    }

    void onServiceChanged()
    {
        if (!PDFDeferredDeletion::isRetired(this))
        {
            updateCard();
        }
    }

    PDFDoubleSpinBox* m_fields[4] = { };
    QCheckBox* m_discard = nullptr;
    QPushButton* m_apply = nullptr;
    QPushButton* m_cancel = nullptr;
};

// ---------------------------------------------------------------- entries

/// The card Image: a selected image (not while it is cropped), or the file of the tool Image
class PDFAppEditContentImageCardEntry : public PDFAppEditContentCardEntry
{
public:
    using Helper = PDFAppEditContentImageCardsHelper;

    virtual QString getId() const override { return QLatin1String(PDFAppEditContentCardIds::IMAGE); }

    virtual bool isShown(const PDFAppEditContentContext* context) const override
    {
        if (!PDFAppEditContentCardTools::isSelectionStateShown(context))
        {
            return false;
        }
        const PDFAppEditContentImageService* service = PDFAppEditContentImageService::get(context);
        if (Helper::isImageToolActive(context))
        {
            return service && (service->hasFile() || service->isReadingFile());
        }
        return !Helper::isCropActive(context) && Helper::getSelectedImage(context).isValid();
    }

    virtual PDFAppEditContentCard* createCard(PDFAppEditContentContext* context, QWidget* parent) const override { return new PDFAppEditContentImageCard(context, parent); }
};

/// The card Placing: the tool Image has a file to place
class PDFAppEditContentPlacingCardEntry : public PDFAppEditContentCardEntry
{
public:
    virtual QString getId() const override { return QLatin1String(PDFAppEditContentCardIds::PLACING); }

    virtual bool isShown(const PDFAppEditContentContext* context) const override
    {
        const PDFAppEditContentImageService* service = PDFAppEditContentImageService::get(context);
        return PDFAppEditContentCardTools::isSelectionStateShown(context) && PDFAppEditContentImageCardsHelper::isImageToolActive(context) && service && service->hasFile();
    }

    virtual bool isChangingModel() const override { return PDFAppEditContentPlacingCard::isChangingModel(); }

    virtual PDFAppEditContentCard* createCard(PDFAppEditContentContext* context, QWidget* parent) const override { return new PDFAppEditContentPlacingCard(context, parent); }
};

/// The card Crop: the mode IMAGE_CROP with its image
class PDFAppEditContentCropCardEntry : public PDFAppEditContentCardEntry
{
public:
    virtual QString getId() const override { return QLatin1String(PDFAppEditContentCardIds::CROP); }

    virtual bool isShown(const PDFAppEditContentContext* context) const override
    {
        const PDFAppEditContentImageService* service = PDFAppEditContentImageService::get(context);
        return PDFAppEditContentCardTools::isSelectionStateShown(context) && PDFAppEditContentImageCardsHelper::isCropActive(context) && service && service->getCropTarget().isValid();
    }

    virtual PDFAppEditContentCard* createCard(PDFAppEditContentContext* context, QWidget* parent) const override { return new PDFAppEditContentCropCard(context, parent); }
};

// ---------------------------------------------------------------- PDFAppEditContentImageCards

void PDFAppEditContentImageCards::registerParts(PDFAppEditContentRegistry* registry)
{
    registry->addCard(std::make_unique<PDFAppEditContentImageCardEntry>());
    registry->addCard(std::make_unique<PDFAppEditContentPlacingCardEntry>());
    registry->addCard(std::make_unique<PDFAppEditContentCropCardEntry>());
}

}   // namespace pdf
