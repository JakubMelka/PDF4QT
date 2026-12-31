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


#include "rastertestpages.h"

#include "pdfcms.h"
#include "pdfconstants.h"
#include "pdfdocument.h"
#include "pdffont.h"
#include "pdfcolorspaces.h"
#include "pdfmeshqualitysettings.h"
#include "pdfoptionalcontent.h"
#include "pdfpage.h"
#include "pdfpagecontentprocessor.h"
#include "pdfpainter.h"
#include "pdfparser.h"
#include "pdfrenderer.h"

#include <QFile>
#include <QImage>
#include <QPainter>
#include <QTemporaryDir>
#include <QtMath>

#include <lcms2.h>
#include <openjpeg.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <initializer_list>
#include <memory>
#include <random>
#include <stdexcept>
#include <utility>

namespace pdftest
{

// ---------------------------------------------------------------------------------------------------------------------
//  Profiles
// ---------------------------------------------------------------------------------------------------------------------

/// Local helpers of the profiles: static members only
class RasterTestProfilesHelper
{
public:
    RasterTestProfilesHelper() = delete;

    /// The transformations between linear sRGB and Lab (D50) for the tables of the CMYK profile
    struct Transforms
    {
        cmsHTRANSFORM rgbToLab = nullptr;
        cmsHTRANSFORM labToRgb = nullptr;
        bool isVersion4 = false;
    };

    static cmsHPROFILE createRgbProfile(const cmsCIExyYTRIPLE& primaries, double gamma)
    {
        const cmsCIExyY white = { 0.3127, 0.3290, 1.0 };
        cmsToneCurve* curve = cmsBuildGamma(nullptr, gamma);
        cmsToneCurve* curves[3] = { curve, curve, curve };
        cmsHPROFILE profile = cmsCreateRGBProfile(&white, &primaries, curves);
        cmsFreeToneCurve(curve);
        return profile;
    }

    static cmsHPROFILE createLinearSrgbProfile(double gamma)
    {
        const cmsCIExyYTRIPLE primaries = { { 0.64, 0.33, 1.0 }, { 0.30, 0.60, 1.0 }, { 0.15, 0.06, 1.0 } };
        return createRgbProfile(primaries, gamma);
    }

    static cmsInt32Number sampleCmykToLab(const cmsUInt16Number in[], cmsUInt16Number out[], void* cargo)
    {
        const Transforms* transforms = static_cast<const Transforms*>(cargo);
        const double k = in[3] / 65535.0;
        const double rgb[3] = { (1.0 - in[0] / 65535.0) * (1.0 - k), (1.0 - in[1] / 65535.0) * (1.0 - k), (1.0 - in[2] / 65535.0) * (1.0 - k) };
        cmsCIELab lab = { 0.0, 0.0, 0.0 };
        cmsDoTransform(transforms->rgbToLab, rgb, &lab, 1);
        encodeLab(out, lab, transforms->isVersion4);
        return TRUE;
    }

    /// The table of one color, \p cargo is its Lab; only (0, 0, 0) is black
    static cmsInt32Number sampleConstant(const cmsUInt16Number in[], cmsUInt16Number out[], void* cargo)
    {
        const cmsCIELab black = { 0.0, 0.0, 0.0 };
        const bool isBlack = in[0] == 0 && in[1] == 0 && in[2] == 0;
        cmsFloat2LabEncodedV2(out, isBlack ? &black : static_cast<const cmsCIELab*>(cargo));
        return TRUE;
    }

    /// The table that returns the encoded Lab as the color; nothing depends on it
    static cmsInt32Number sampleIdentity(const cmsUInt16Number in[], cmsUInt16Number out[], void* cargo)
    {
        Q_UNUSED(cargo);
        std::copy(in, in + 3, out);
        return TRUE;
    }

    static void encodeLab(cmsUInt16Number out[], const cmsCIELab& lab, bool isVersion4)
    {
        if (isVersion4)
        {
            cmsFloat2LabEncoded(out, &lab);
        }
        else
        {
            cmsFloat2LabEncodedV2(out, &lab);
        }
    }

    /// Writes a table as a tag of the profile. The tables of the version 4 have curves on both sides.
    static void writeTable(cmsHPROFILE profile, cmsTagSignature tag, int inputCount, int outputCount, int gridSize, cmsSAMPLER16 sampler, void* cargo, bool isVersion4)
    {
        cmsPipeline* pipeline = cmsPipelineAlloc(nullptr, cmsUInt32Number(inputCount), cmsUInt32Number(outputCount));
        if (isVersion4)
        {
            cmsPipelineInsertStage(pipeline, cmsAT_END, cmsStageAllocToneCurves(nullptr, cmsUInt32Number(inputCount), nullptr));
        }
        cmsStage* table = cmsStageAllocCLut16bit(nullptr, cmsUInt32Number(gridSize), cmsUInt32Number(inputCount), cmsUInt32Number(outputCount), nullptr);
        cmsStageSampleCLut16bit(table, sampler, cargo, 0);
        cmsPipelineInsertStage(pipeline, cmsAT_END, table);
        if (isVersion4)
        {
            cmsPipelineInsertStage(pipeline, cmsAT_END, cmsStageAllocToneCurves(nullptr, cmsUInt32Number(outputCount), nullptr));
        }
        const bool isWritten = cmsWriteTag(profile, tag, pipeline);
        cmsPipelineFree(pipeline);
        if (!isWritten)
        {
            throw std::runtime_error("a table of the test profile cannot be written");
        }
    }

    static cmsHPROFILE createTableProfile(cmsColorSpaceSignature colorSpace, cmsProfileClassSignature profileClass, bool isVersion4)
    {
        cmsHPROFILE profile = cmsCreateProfilePlaceholder(nullptr);
        cmsSetProfileVersion(profile, isVersion4 ? 4.3 : 2.1);
        cmsSetDeviceClass(profile, profileClass);
        cmsSetColorSpace(profile, colorSpace);
        cmsSetPCS(profile, cmsSigLabData);
        cmsWriteTag(profile, cmsSigMediaWhitePointTag, cmsD50_XYZ());
        return profile;
    }

    static cmsInt32Number sampleLabToCmyk(const cmsUInt16Number in[], cmsUInt16Number out[], void* cargo)
    {
        const Transforms* transforms = static_cast<const Transforms*>(cargo);
        cmsCIELab lab = { 0.0, 0.0, 0.0 };
        if (transforms->isVersion4)
        {
            cmsLabEncoded2Float(&lab, in);
        }
        else
        {
            cmsLabEncoded2FloatV2(&lab, in);
        }
        double rgb[3] = { 0.0, 0.0, 0.0 };
        cmsDoTransform(transforms->labToRgb, &lab, rgb, 1);
        for (double& component : rgb)
        {
            component = std::clamp(component, 0.0, 1.0);
        }

        const double white = std::max({ rgb[0], rgb[1], rgb[2] });
        for (int i = 0; i < 3; ++i)
        {
            const double tint = white > 0.0 ? 1.0 - rgb[i] / white : 0.0;
            out[i] = cmsUInt16Number(qRound(tint * 65535.0));
        }
        out[3] = cmsUInt16Number(qRound((1.0 - white) * 65535.0));
        return TRUE;
    }
};

QByteArray RasterTestProfiles::saveAndClose(void* profile)
{
    cmsUInt32Number size = 0;
    if (!profile || !cmsSaveProfileToMem(profile, nullptr, &size) || size == 0)
    {
        throw std::runtime_error("the test profile cannot be created");
    }

    QByteArray data(qsizetype(size), char(0));
    const bool isSaved = cmsSaveProfileToMem(profile, data.data(), &size);
    cmsCloseProfile(profile);
    if (!isSaved)
    {
        throw std::runtime_error("the test profile cannot be saved");
    }

    // LittleCMS writes the time of the creation to the header (six numbers of 16 bits at the byte 24). Two equal profiles would differ, when
    // a second passes between them, and the program takes them rightly for two color spaces.
    data.replace(24, 12, QByteArray::fromHex("07E400010001000000000000"));
    return data;
}

QByteArray RasterTestProfiles::createGray(double gamma, double black)
{
    // The curve (a * x) ^ gamma + black
    const cmsCIExyY white = { 0.3127, 0.3290, 1.0 };
    const std::array<cmsFloat64Number, 7> parameters = { gamma, std::pow(1.0 - black, 1.0 / gamma), 0.0, 0.0, 0.0, black, 0.0 };
    cmsToneCurve* curve = black > 0.0 ? cmsBuildParametricToneCurve(nullptr, 5, parameters.data()) : cmsBuildGamma(nullptr, gamma);
    cmsHPROFILE profile = cmsCreateGrayProfile(&white, curve);
    cmsFreeToneCurve(curve);
    return saveAndClose(profile);
}

QByteArray RasterTestProfiles::createRgb(double gamma)
{
    return saveAndClose(RasterTestProfilesHelper::createLinearSrgbProfile(gamma));
}

const std::vector<std::vector<double>>& RasterTestProfiles::getWidePrimaries()
{
    static const std::vector<std::vector<double>> primaries = { { 1.35, -0.20, -0.05 }, { -0.30, 1.30, -0.10 }, { -0.05, -0.10, 1.15 } };
    return primaries;
}

void* RasterTestProfiles::createWideRgbProfile()
{
    // Linear sRGB to XYZ (IEC 61966-2-1, the white D65)
    constexpr std::array<std::array<double, 3>, 3> matrix = { { { 0.4124564, 0.3575761, 0.1804375 },
                                                                { 0.2126729, 0.7151522, 0.0721750 },
                                                                { 0.0193339, 0.1191920, 0.9503041 } } };
    std::array<cmsCIExyY, 3> chromaticities = { };
    for (size_t i = 0; i < 3; ++i)
    {
        const std::vector<double>& rgb = getWidePrimaries()[i];
        std::array<double, 3> xyz = { };
        for (size_t row = 0; row < 3; ++row)
        {
            xyz[row] = matrix[row][0] * rgb[0] + matrix[row][1] * rgb[1] + matrix[row][2] * rgb[2];
        }
        const double sum = xyz[0] + xyz[1] + xyz[2];
        chromaticities[i] = { xyz[0] / sum, xyz[1] / sum, 1.0 };
    }
    return RasterTestProfilesHelper::createRgbProfile({ chromaticities[0], chromaticities[1], chromaticities[2] }, 1.0);
}

QByteArray RasterTestProfiles::createWideRgb()
{
    return saveAndClose(createWideRgbProfile());
}

QByteArray RasterTestProfiles::createLab()
{
    cmsHPROFILE profile = cmsCreateLab2Profile(nullptr);
    cmsSetDeviceClass(profile, cmsSigColorSpaceClass);
    return saveAndClose(profile);
}

QByteArray RasterTestProfiles::createCmyk(bool isVersion4, bool isWide)
{
    cmsHPROFILE rgbProfile = isWide ? createWideRgbProfile() : RasterTestProfilesHelper::createLinearSrgbProfile(1.0);
    cmsHPROFILE labProfile = cmsCreateLab4Profile(nullptr);
    RasterTestProfilesHelper::Transforms transforms;
    transforms.rgbToLab = cmsCreateTransform(rgbProfile, TYPE_RGB_DBL, labProfile, TYPE_Lab_DBL, INTENT_RELATIVE_COLORIMETRIC, cmsFLAGS_NOOPTIMIZE);
    transforms.labToRgb = cmsCreateTransform(labProfile, TYPE_Lab_DBL, rgbProfile, TYPE_RGB_DBL, INTENT_RELATIVE_COLORIMETRIC, cmsFLAGS_NOOPTIMIZE);

    transforms.isVersion4 = isVersion4;

    // The tables of all intents are the same (those of the intent 0 serve the others too)
    cmsHPROFILE profile = RasterTestProfilesHelper::createTableProfile(cmsSigCmykData, cmsSigOutputClass, isVersion4);
    RasterTestProfilesHelper::writeTable(profile, cmsSigAToB0Tag, 4, 3, 17, &RasterTestProfilesHelper::sampleCmykToLab, &transforms, isVersion4);
    RasterTestProfilesHelper::writeTable(profile, cmsSigBToA0Tag, 3, 4, 33, &RasterTestProfilesHelper::sampleLabToCmyk, &transforms, isVersion4);

    cmsDeleteTransform(transforms.rgbToLab);
    cmsDeleteTransform(transforms.labToRgb);
    cmsCloseProfile(labProfile);
    cmsCloseProfile(rgbProfile);
    return saveAndClose(profile);
}

QByteArray RasterTestProfiles::createIntentRgb()
{
    cmsHPROFILE rgbProfile = cmsCreate_sRGBProfile();
    cmsHPROFILE labProfile = cmsCreateLab4Profile(nullptr);
    cmsHTRANSFORM transform = cmsCreateTransform(rgbProfile, TYPE_RGB_DBL, labProfile, TYPE_Lab_DBL, INTENT_RELATIVE_COLORIMETRIC, cmsFLAGS_NOOPTIMIZE);

    cmsHPROFILE profile = RasterTestProfilesHelper::createTableProfile(cmsSigRgbData, cmsSigOutputClass, false);
    constexpr std::array<cmsTagSignature, 3> toLabTags = { cmsSigAToB0Tag, cmsSigAToB1Tag, cmsSigAToB2Tag };
    constexpr std::array<cmsTagSignature, 3> toRgbTags = { cmsSigBToA0Tag, cmsSigBToA1Tag, cmsSigBToA2Tag };
    for (size_t i = 0; i < 3; ++i)
    {
        double rgb[3] = { 0.0, 0.0, 0.0 };
        rgb[i] = 1.0;
        cmsCIELab lab = { 0.0, 0.0, 0.0 };
        cmsDoTransform(transform, rgb, &lab, 1);
        RasterTestProfilesHelper::writeTable(profile, toLabTags[i], 3, 3, 2, &RasterTestProfilesHelper::sampleConstant, &lab, false);
        RasterTestProfilesHelper::writeTable(profile, toRgbTags[i], 3, 3, 2, &RasterTestProfilesHelper::sampleIdentity, nullptr, false);
    }

    cmsDeleteTransform(transform);
    cmsCloseProfile(labProfile);
    cmsCloseProfile(rgbProfile);
    return saveAndClose(profile);
}

// ---------------------------------------------------------------------------------------------------------------------
//  Data of meshes and JPEG 2000
// ---------------------------------------------------------------------------------------------------------------------

void RasterTestMeshData::addNumber(double value)
{
    const int number = int(std::lround(value));
    if (number < 0 || number > 65535)
    {
        throw std::invalid_argument("a number of a mesh does not fit 16 bits");
    }
    m_data.append(char(number >> 8));
    m_data.append(char(number & 0xFF));
}

RasterTestImageData RasterTestImageData::createRandom(int width, int height, int bits, int componentCount, QByteArray colorSpace, unsigned int seed, QByteArray entries)
{
    RasterTestImageData image;
    image.width = width;
    image.height = height;
    image.bitsPerComponent = bits;
    image.colorSpace = std::move(colorSpace);
    image.entries = std::move(entries);
    std::mt19937 generator(seed);
    const quint64 valueCount = quint64(1) << bits;
    for (int i = 0; i < width * height * componentCount; ++i)
    {
        // The limits are more often than the others
        const unsigned int choice = generator() % 5;
        const unsigned int value = static_cast<unsigned int>(generator() % valueCount);
        image.samples.push_back(choice == 0 ? 0u : choice == 1 ? static_cast<unsigned int>(valueCount - 1) : value);
    }
    return image;
}

RasterTestMeshData& RasterTestMeshData::addFlag(int flag)
{
    m_data.append(char(flag));
    return *this;
}

RasterTestMeshData& RasterTestMeshData::addPoint(const QPointF& point)
{
    addNumber((point.x() - m_origin) / m_step);
    addNumber((point.y() - m_origin) / m_step);
    return *this;
}

RasterTestMeshData& RasterTestMeshData::addColor(const std::vector<double>& components)
{
    for (double component : components)
    {
        addNumber(component * 65535.0);
    }
    return *this;
}

QByteArray RasterTestMeshData::getEntries(int componentCount, bool isFlag) const
{
    std::vector<double> decode = { m_origin, m_origin + 65535.0 * m_step, m_origin, m_origin + 65535.0 * m_step };
    for (int i = 0; i < componentCount; ++i)
    {
        decode.insert(decode.end(), { 0.0, 1.0 });
    }
    return "/BitsPerCoordinate 16 /BitsPerComponent 16 " + QByteArray(isFlag ? "/BitsPerFlag 8 " : "") + "/Decode [" + RasterTestPage::numbers(decode) + "]";
}

/// Encodes images by OpenJPEG (static members only)
class RasterTestJpeg2000Helper
{
public:
    RasterTestJpeg2000Helper() = delete;

    static QByteArray encode(const RasterTestImageData& data, int componentCount, const RasterTestJpeg2000Options& options)
    {
        const size_t count = size_t(componentCount);
        const size_t pixelCount = size_t(data.width) * size_t(data.height);
        if (data.samples.size() != pixelCount * count)
        {
            throw std::invalid_argument("wrong number of the samples of an image");
        }
        std::vector<opj_image_cmptparm_t> parameters(count);
        for (opj_image_cmptparm_t& parameter : parameters)
        {
            parameter = opj_image_cmptparm_t();
            parameter.dx = 1;
            parameter.dy = 1;
            parameter.w = OPJ_UINT32(data.width);
            parameter.h = OPJ_UINT32(data.height);
            parameter.prec = OPJ_UINT32(data.bitsPerComponent);
            parameter.sgnd = options.isSigned ? 1 : 0;
        }

        const std::unique_ptr<opj_image_t, decltype(&opj_image_destroy)> image(opj_image_create(OPJ_UINT32(count), parameters.data(), count - (options.hasOpacity ? 1 : 0) == 1 ? OPJ_CLRSPC_GRAY : OPJ_CLRSPC_SRGB), &opj_image_destroy);
        const std::unique_ptr<opj_codec_t, decltype(&opj_destroy_codec)> codec(opj_create_compress(options.isCodestream ? OPJ_CODEC_J2K : OPJ_CODEC_JP2), &opj_destroy_codec);
        const std::unique_ptr<opj_stream_t, decltype(&opj_stream_destroy)> stream(opj_stream_default_create(OPJ_FALSE), &opj_stream_destroy);
        if (!image || !codec || !stream)
        {
            throw std::runtime_error("a JPEG 2000 image cannot be created");
        }
        image->x1 = OPJ_UINT32(data.width);
        image->y1 = OPJ_UINT32(data.height);
        const OPJ_INT32 first = options.isSigned ? -(1 << (data.bitsPerComponent - 1)) : 0;
        for (size_t i = 0; i < count; ++i)
        {
            opj_image_comp_t& component = image->comps[i];
            component.alpha = options.hasOpacity && i + 1 == count ? 1 : 0;
            for (size_t j = 0; j < pixelCount; ++j)
            {
                component.data[j] = OPJ_INT32(data.samples[j * count + i]) + first;
            }
        }

        opj_cparameters_t settings;
        opj_set_default_encoder_parameters(&settings);
        settings.tcp_numlayers = 1;
        settings.cp_disto_alloc = 1;
        settings.numresolution = 1; // For images of a few pixels
        Output output;
        opj_stream_set_user_data(stream.get(), &output, nullptr);
        opj_stream_set_write_function(stream.get(), &write);
        opj_stream_set_skip_function(stream.get(), &skip);
        opj_stream_set_seek_function(stream.get(), &seek);
        if (!opj_setup_encoder(codec.get(), &settings, image.get()) || !opj_start_compress(codec.get(), image.get(), stream.get()) ||
            !opj_encode(codec.get(), stream.get()) || !opj_end_compress(codec.get(), stream.get()))
        {
            throw std::runtime_error("a JPEG 2000 image cannot be encoded");
        }
        return output.data;
    }

private:
    struct Output
    {
        QByteArray data;
        qsizetype position = 0;
    };

    static OPJ_SIZE_T write(void* buffer, OPJ_SIZE_T count, void* userData)
    {
        Output* output = static_cast<Output*>(userData);
        output->data.resize(std::max(output->data.size(), output->position + qsizetype(count)));
        std::copy_n(static_cast<const char*>(buffer), count, output->data.data() + output->position);
        output->position += qsizetype(count);
        return count;
    }

    static OPJ_OFF_T skip(OPJ_OFF_T count, void* userData)
    {
        static_cast<Output*>(userData)->position += qsizetype(count);
        return count;
    }

    static OPJ_BOOL seek(OPJ_OFF_T position, void* userData)
    {
        static_cast<Output*>(userData)->position = qsizetype(position);
        return OPJ_TRUE;
    }
};

// ---------------------------------------------------------------------------------------------------------------------
//  Page builder
// ---------------------------------------------------------------------------------------------------------------------

RasterTestPage::RasterTestPage(QRectF mediaBox) :
    m_mediaBox(mediaBox)
{
    // The forms refer to the dictionary, before its content is known
    m_resources = m_builder.addObject(parse("<< >>"));
}

pdf::PDFObject RasterTestPage::parse(const QByteArray& text)
{
    pdf::PDFParser parser(text, nullptr, pdf::PDFParser::None);
    return parser.getObject();
}

RasterTestPage& RasterTestPage::add(const QByteArray& content)
{
    m_content += content;
    m_content += '\n';
    return *this;
}

RasterTestPage& RasterTestPage::setGroup(const QByteArray& entries)
{
    m_groupEntries = entries;
    return *this;
}

RasterTestPage& RasterTestPage::setPageEntries(const QByteArray& entries)
{
    m_pageEntries = entries;
    return *this;
}

pdf::PDFDocument RasterTestPage::build()
{
    QByteArray resources = "<< ";
    for (auto itCategory = m_resourceTexts.cbegin(); itCategory != m_resourceTexts.cend(); ++itCategory)
    {
        resources += "/" + itCategory.key() + " << ";
        for (auto it = itCategory.value().cbegin(); it != itCategory.value().cend(); ++it)
        {
            resources += "/" + it.key() + " " + it.value() + " ";
        }
        resources += ">> ";
    }
    resources += ">>";
    m_builder.setObject(m_resources, parse(resources));

    const QByteArray contents = addStream(QByteArray(), m_content);
    const pdf::PDFObjectReference page = m_builder.appendPage(m_mediaBox);
    QByteArray entries = "<< /Contents " + contents + " /Resources " + QByteArray::number(m_resources.objectNumber) + " " + QByteArray::number(m_resources.generation) + " R ";
    if (!m_groupEntries.isEmpty())
    {
        entries += "/Group << /S /Transparency " + m_groupEntries + " >> ";
    }
    entries += m_pageEntries + " >>";
    m_builder.mergeTo(page, parse(entries));

    if (!m_layers.isEmpty())
    {
        const QByteArray layers = m_layers.join(' ');
        m_builder.mergeTo(m_builder.getCatalogReference(), parse("<< /OCProperties << /OCGs [" + layers + "] /D << /BaseState /ON /Order [" + layers +
                                                                 "] /OFF [" + m_hiddenLayers.join(' ') + "] >> >> >>"));
    }

    if (!m_outputIntent.isEmpty())
    {
        m_builder.mergeTo(m_builder.getCatalogReference(), parse("<< /OutputIntents [<< /Type /OutputIntent /S /GTS_PDFX /OutputConditionIdentifier (Test) /DestOutputProfile " + m_outputIntent + " >>] >>"));
    }

    return m_builder.build();
}

RasterTestPage& RasterTestPage::setOutputIntent(const QByteArray& profile, int componentCount)
{
    m_outputIntent = addStream("/N " + QByteArray::number(componentCount), profile);
    return *this;
}

QByteArray RasterTestPage::number(double value)
{
    QByteArray text = QByteArray::number(value, 'f', 9);
    while (text.endsWith('0'))
    {
        text.chop(1);
    }
    if (text.endsWith('.'))
    {
        text.chop(1);
    }
    return text == "-0" ? QByteArray("0") : text;
}

QByteArray RasterTestPage::numbers(const std::vector<double>& values)
{
    QByteArrayList texts;
    for (double value : values)
    {
        texts << number(value);
    }
    return texts.join(' ');
}

QByteArray RasterTestPage::rect(const QRectF& rectangle)
{
    return numbers({ rectangle.x(), rectangle.y(), rectangle.width(), rectangle.height() }) + " re ";
}

QByteArray RasterTestPage::concat(const QTransform& matrix)
{
    return numbers({ matrix.m11(), matrix.m12(), matrix.m21(), matrix.m22(), matrix.dx(), matrix.dy() }) + " cm ";
}

std::vector<QRectF> RasterTestPage::getCrossBars(const QRectF& square)
{
    const double x = square.x();
    const double y = square.y();
    const double w = square.width();
    const double h = square.height();
    return { QRectF(x + 0.1 * w, y + 0.4 * h, 0.8 * w, 0.2 * h), QRectF(x + 0.4 * w, y + 0.1 * h, 0.2 * w, 0.8 * h) };
}

std::vector<QRectF> RasterTestPage::getCrossGaps(const QRectF& square)
{
    const double x = square.x();
    const double y = square.y();
    const double w = square.width();
    const double h = square.height();
    return { QRectF(x, y, 0.4 * w, 0.4 * h), QRectF(x + 0.6 * w, y, 0.4 * w, 0.4 * h),
             QRectF(x, y + 0.6 * h, 0.4 * w, 0.4 * h), QRectF(x + 0.6 * w, y + 0.6 * h, 0.4 * w, 0.4 * h) };
}

QByteArray RasterTestPage::cross(const QRectF& square)
{
    // The outline of the union of both bars, so that it is right for both fill rules
    const std::array<double, 4> t = { 0.1, 0.4, 0.6, 0.9 };
    constexpr std::array<std::pair<int, int>, 12> corners = { { { 0, 1 }, { 1, 1 }, { 1, 0 }, { 2, 0 }, { 2, 1 }, { 3, 1 },
                                                                { 3, 2 }, { 2, 2 }, { 2, 3 }, { 1, 3 }, { 1, 2 }, { 0, 2 } } };
    QByteArray path;
    for (const auto& [column, row] : corners)
    {
        path += numbers({ square.x() + t[size_t(column)] * square.width(), square.y() + t[size_t(row)] * square.height() });
        path += path.contains('m') ? " l " : " m ";
    }
    return path + "h ";
}

QByteArray RasterTestPage::addObject(const QByteArray& object)
{
    const pdf::PDFObjectReference reference = m_builder.addObject(parse(object));
    return QByteArray::number(reference.objectNumber) + " " + QByteArray::number(reference.generation) + " R";
}

QByteArray RasterTestPage::addStream(const QByteArray& entries, const QByteArray& data)
{
    const pdf::PDFObject dictionaryObject = parse("<< " + entries + " /Length " + QByteArray::number(data.size()) + " >>");
    pdf::PDFObject stream = pdf::PDFObject::createStream(pdf::PDFStream(pdf::PDFDictionaryBuilder(*dictionaryObject.getDictionary()), QByteArray(data)));
    const pdf::PDFObjectReference reference = m_builder.addObject(std::move(stream));
    return QByteArray::number(reference.objectNumber) + " " + QByteArray::number(reference.generation) + " R";
}

QByteArray RasterTestPage::addResource(const QByteArray& category, const QByteArray& value)
{
    const QByteArray name = "R" + QByteArray::number(m_nextName++);
    m_resourceTexts[category][name] = value;
    return "/" + name;
}

QByteArray RasterTestPage::addState(const QByteArray& entries)
{
    return addResource("ExtGState", addObject("<< /Type /ExtGState " + entries + " >>"));
}

QByteArray RasterTestPage::addForm(const QByteArray& content, const QByteArray& entries, QRectF box)
{
    if (box.isNull())
    {
        box = m_mediaBox;
    }

    const QByteArray form = addStream("/Type /XObject /Subtype /Form /BBox [" + numbers({ box.left(), box.top(), box.right(), box.bottom() }) + "] /Resources " +
                                      QByteArray::number(m_resources.objectNumber) + " " + QByteArray::number(m_resources.generation) + " R " + entries, content);
    return addResource("XObject", form);
}

QByteArray RasterTestPage::addGroup(const QByteArray& content, bool isIsolated, bool isKnockout, const QByteArray& colorSpace, const QByteArray& entries, QRectF box)
{
    QByteArray group = "/Group << /S /Transparency /I " + QByteArray(isIsolated ? "true" : "false") + " /K " + QByteArray(isKnockout ? "true" : "false");
    if (!colorSpace.isEmpty())
    {
        group += " /CS " + colorSpace;
    }
    return addForm(content, group + " >> " + entries, box);
}

QByteArray RasterTestPage::addColorSpace(const QByteArray& colorSpace)
{
    return addResource("ColorSpace", colorSpace);
}

QByteArray RasterTestPage::packSamples(const RasterTestImageData& image, int componentCount)
{
    const size_t rowSampleCount = size_t(image.width) * size_t(componentCount);
    if (image.samples.size() != rowSampleCount * size_t(image.height))
    {
        throw std::invalid_argument("wrong number of the samples of an image");
    }

    const size_t rowSize = (rowSampleCount * size_t(image.bitsPerComponent) + 7) / 8;
    QByteArray data(qsizetype(rowSize * size_t(image.height)), char(0));
    for (size_t row = 0; row < size_t(image.height); ++row)
    {
        for (size_t i = 0; i < rowSampleCount; ++i)
        {
            const unsigned int sample = image.samples[row * rowSampleCount + i];
            for (int bit = 0; bit < image.bitsPerComponent; ++bit)
            {
                if (sample & (1u << (image.bitsPerComponent - 1 - bit)))
                {
                    const size_t position = i * size_t(image.bitsPerComponent) + size_t(bit);
                    char& byte = data[qsizetype(row * rowSize + position / 8)];
                    byte = char(static_cast<unsigned char>(byte) | (0x80u >> (position % 8)));
                }
            }
        }
    }
    return data;
}

QByteArray RasterTestPage::addImageObject(const RasterTestImageData& image)
{
    const size_t pixelCount = size_t(image.width) * size_t(image.height);
    if (pixelCount == 0 || image.samples.size() % pixelCount != 0)
    {
        throw std::invalid_argument("wrong size of an image");
    }

    QByteArray entries = "/Type /XObject /Subtype /Image /Width " + QByteArray::number(image.width) + " /Height " + QByteArray::number(image.height) +
                         " /BitsPerComponent " + QByteArray::number(image.bitsPerComponent) + " ";
    if (!image.colorSpace.isEmpty())
    {
        entries += "/ColorSpace " + image.colorSpace + " ";
    }
    return addStream(entries + image.entries, packSamples(image, int(image.samples.size() / pixelCount)));
}

QByteArray RasterTestPage::addImage(const RasterTestImageData& image)
{
    return addResource("XObject", addImageObject(image));
}

QByteArray RasterTestPage::addJpeg2000Image(int size, const std::vector<unsigned int>& components, const QByteArray& entries)
{
    RasterTestImageData image;
    image.width = size;
    image.height = size;
    image.entries = entries;
    for (int i = 0; i < size * size; ++i)
    {
        image.samples.insert(image.samples.end(), components.cbegin(), components.cend());
    }
    RasterTestJpeg2000Options options;
    options.hasOpacity = components.size() == 4;
    return addResource("XObject", addJpeg2000ImageObject(image, int(components.size()), options));
}

QByteArray RasterTestPage::addJpeg2000ImageObject(const RasterTestImageData& image, int componentCount, const RasterTestJpeg2000Options& options)
{
    const QByteArray space = image.colorSpace.isEmpty() ? QByteArray() : " /ColorSpace " + image.colorSpace;
    QByteArray data = RasterTestJpeg2000Helper::encode(image, componentCount, options);
    if (options.changeData)
    {
        options.changeData(data);
    }
    return addStream("/Type /XObject /Subtype /Image /Width " + QByteArray::number(image.width) + " /Height " + QByteArray::number(image.height) + " /Filter /JPXDecode" + space + " " + image.entries, data);
}

QByteArray RasterTestPage::addTilingPattern(const QByteArray& content, QRectF box, double xStep, double yStep, const QTransform& matrix, bool isColored)
{
    const QByteArray pattern = addStream("/Type /Pattern /PatternType 1 /PaintType " + QByteArray(isColored ? "1" : "2") + " /TilingType 2 /BBox [" +
                                         numbers({ box.left(), box.top(), box.right(), box.bottom() }) + "] /XStep " + number(xStep) + " /YStep " + number(yStep) +
                                         " /Matrix [" + numbers({ matrix.m11(), matrix.m12(), matrix.m21(), matrix.m22(), matrix.dx(), matrix.dy() }) + "] /Resources " +
                                         QByteArray::number(m_resources.objectNumber) + " " + QByteArray::number(m_resources.generation) + " R", content);
    return addResource("Pattern", pattern);
}

QByteArray RasterTestPage::addShading(const QByteArray& entries)
{
    return addResource("Shading", addObject("<< " + entries + " >>"));
}

QByteArray RasterTestPage::addMeshShading(const QByteArray& entries, const RasterTestMeshData& mesh, int componentCount, bool isFlag)
{
    return addResource("Shading", addStream(entries + " " + mesh.getEntries(componentCount, isFlag), mesh.getData()));
}

QByteArray RasterTestPage::addPatternOfShading(const QByteArray& shading, const QByteArray& entries)
{
    return addResource("Pattern", addObject("<< /Type /Pattern /PatternType 2 /Shading " + m_resourceTexts["Shading"].value(shading.mid(1)) + " " + entries + " >>"));
}

QByteArray RasterTestPage::addShadingPattern(const QByteArray& shading, const QByteArray& entries)
{
    return addResource("Pattern", addObject("<< /Type /Pattern /PatternType 2 /Shading << " + shading + " >> " + entries + " >>"));
}

QByteArray RasterTestPage::addType3Font(const std::vector<QByteArray>& glyphs)
{
    QByteArray procedures;
    QByteArray differences;
    QByteArray widths;
    for (size_t i = 0; i < glyphs.size(); ++i)
    {
        const QByteArray name = "/glyph" + QByteArray::number(i);
        procedures += name + " " + addStream(QByteArray(), glyphs[i]) + " ";
        differences += name + " ";
        widths += "1 ";
    }

    return addResource("Font", addObject("<< /Type /Font /Subtype /Type3 /FontBBox [0 0 1 1] /FontMatrix [1 0 0 1 0 0] /CharProcs << " + procedures +
                                         ">> /Encoding << /Type /Encoding /Differences [65 " + differences + "] >> /FirstChar 65 /LastChar " +
                                         QByteArray::number(qsizetype(64 + glyphs.size())) + " /Widths [" + widths + "] /Resources " +
                                         QByteArray::number(m_resources.objectNumber) + " " + QByteArray::number(m_resources.generation) + " R >>"));
}

QByteArray RasterTestPage::addSquareFont()
{
    return addType3Font({ "1 0 0 0 1 1 d1 0 0 1 1 re f" });
}

QByteArray RasterTestPage::createOutlineFontProgram()
{
    auto add16 = [](QByteArray& data, int value)
    {
        data.append(char((value >> 8) & 0xFF));
        data.append(char(value & 0xFF));
    };
    auto add32 = [](QByteArray& data, quint32 value)
    {
        for (int shift = 24; shift >= 0; shift -= 8)
        {
            data.append(char((value >> shift) & 0xFF));
        }
    };
    auto addAll16 = [&add16](QByteArray& data, std::initializer_list<int> values)
    {
        for (int value : values)
        {
            add16(data, value);
        }
    };

    // The glyph 0 (.notdef) is empty, the glyph 1 is the square 0 - 1000 of 1000 units per em
    QByteArray glyf;
    addAll16(glyf, { 1, 0, 0, 1000, 1000, 3, 0 });                      // One contour, the box, the last point, no instructions
    glyf.append(QByteArray(4, char(0x01)));                             // Four points on the curve
    addAll16(glyf, { 0, 0, 1000, 0, 0, 1000, 0, -1000 });               // The differences of x (0, 0, 1000, 1000) and of y (0, 1000, 1000, 0)

    QByteArray loca;
    addAll16(loca, { 0, 0, int(glyf.size() / 2) });

    QByteArray head;
    add32(head, 0x00010000);                                            // Version, revision, the sum (filled by nobody: no reader of a PDF font checks it), the magic number
    add32(head, 0x00010000);
    add32(head, 0);
    add32(head, 0x5F0F3CF5);
    addAll16(head, { 0, 1000 });                                        // Flags, units per em
    head.append(QByteArray(16, char(0)));                               // Dates
    addAll16(head, { 0, 0, 1000, 1000, 0, 8, 2, 0, 0 });                // Box, style, the smallest size, direction, short offsets, format

    QByteArray hhea;
    add32(hhea, 0x00010000);
    addAll16(hhea, { 1000, 0, 0, 1000, 0, 0, 1000, 1, 0, 0, 0, 0, 0, 0, 0, 2 });

    QByteArray hmtx;
    addAll16(hmtx, { 1000, 0, 1000, 0 });

    QByteArray maxp;
    add32(maxp, 0x00010000);
    addAll16(maxp, { 2, 4, 1, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0 });

    // The character A (65) is the glyph 1: the format 4 with one segment and the end mark, for Windows Unicode
    QByteArray cmap;
    addAll16(cmap, { 0, 1, 3, 1 });
    add32(cmap, 12);
    addAll16(cmap, { 4, 32, 0, 4, 4, 1, 0, 65, 0xFFFF, 0, 65, 0xFFFF, 1 - 65, 1, 0, 0 });

    QByteArray post;
    add32(post, 0x00030000);
    post.append(QByteArray(28, char(0)));

    const std::array<std::pair<const char*, QByteArray>, 8> tables = { { { "cmap", cmap }, { "glyf", glyf }, { "head", head }, { "hhea", hhea },
                                                                         { "hmtx", hmtx }, { "loca", loca }, { "maxp", maxp }, { "post", post } } };
    QByteArray font;
    add32(font, 0x00010000);
    addAll16(font, { int(tables.size()), 128, 3, 0 });
    QByteArray body;
    const qsizetype bodyOffset = 12 + 16 * qsizetype(tables.size());
    for (const auto& [name, table] : tables)
    {
        QByteArray padded = table;
        while (padded.size() % 4 != 0)
        {
            padded.append(char(0));
        }
        quint32 sum = 0;
        for (qsizetype i = 0; i < padded.size(); i += 4)
        {
            sum += (quint32(quint8(padded[i])) << 24) | (quint32(quint8(padded[i + 1])) << 16) | (quint32(quint8(padded[i + 2])) << 8) | quint32(quint8(padded[i + 3]));
        }
        font.append(name, 4);
        add32(font, sum);
        add32(font, quint32(bodyOffset + body.size()));
        add32(font, quint32(table.size()));
        body += padded;
    }
    return font + body;
}

QByteArray RasterTestPage::addOutlineFont()
{
    const QByteArray program = createOutlineFontProgram();
    const QByteArray file = addStream("/Length1 " + QByteArray::number(program.size()), program);
    const QByteArray descriptor = addObject("<< /Type /FontDescriptor /FontName /AAAAAA+Square /Flags 32 /FontBBox [0 0 1000 1000] /ItalicAngle 0 /Ascent 1000 /Descent 0 /CapHeight 1000 /StemV 100 /FontFile2 " + file + " >>");
    return addResource("Font", addObject("<< /Type /Font /Subtype /TrueType /BaseFont /AAAAAA+Square /FirstChar 65 /LastChar 65 /Widths [1000] /Encoding /WinAnsiEncoding /FontDescriptor " + descriptor + " >>"));
}

QByteArray RasterTestPage::addLayer(bool isVisible)
{
    const QByteArray layer = addObject("<< /Type /OCG /Name (Layer " + QByteArray::number(m_layers.size() + 1) + ") >>");
    m_layers << layer;
    if (!isVisible)
    {
        m_hiddenLayers << layer;
    }
    return addResource("Properties", layer);
}

QByteArray RasterTestPage::addLayerMembership(const QByteArrayList& layers, const QByteArray& policy)
{
    QByteArrayList references;
    for (const QByteArray& layer : layers)
    {
        references << m_resourceTexts["Properties"].value(layer.mid(1));
    }
    return addResource("Properties", addObject("<< /Type /OCMD /OCGs [" + references.join(' ') + "] /P " + policy + " >>"));
}

QByteArray RasterTestPage::createSoftMask(const QByteArray& type, const QByteArray& group, const QByteArray& entries)
{
    return "<< /Type /Mask /S /" + type + " /G " + m_resourceTexts["XObject"].value(group.mid(1)) + " " + entries + " >>";
}

QByteArray RasterTestPage::createExponentialFunction(const std::vector<double>& c0, const std::vector<double>& c1, double exponent)
{
    return "<< /FunctionType 2 /Domain [0 1] /C0 [" + numbers(c0) + "] /C1 [" + numbers(c1) + "] /N " + number(exponent) + " >>";
}

QByteArray RasterTestPage::createSeparation(const QByteArray& name, const QByteArray& alternateSpace, const std::vector<double>& noTint, const std::vector<double>& fullTint)
{
    return "[/Separation /" + name + " " + alternateSpace + " " + createExponentialFunction(noTint, fullTint) + "]";
}

QByteArray RasterTestPage::createDeviceN(const QByteArrayList& names, const std::vector<std::vector<double>>& inks)
{
    // The tints t_0 ... t_(n-1) are on the stack. Each result is computed below the results before it: the tint i is
    // copied by "index" from the depth, which grows by the results and by the sum that is being computed.
    const int inkCount = int(inks.size());
    QByteArray program = "{ ";
    for (int component = 0; component < 4; ++component)
    {
        program += "0 ";
        for (int ink = 0; ink < inkCount; ++ink)
        {
            // Above the tint: the tints after it, the results before this one and the sum
            const int depth = (inkCount - 1 - ink) + component + 1;
            program += QByteArray::number(depth) + " index " + number(inks[size_t(ink)].at(size_t(component))) + " mul add ";
        }
    }

    // The results are moved under the tints and the tints are removed
    program += QByteArray::number(inkCount + 4) + " 4 roll ";
    for (int ink = 0; ink < inkCount; ++ink)
    {
        program += "pop ";
    }
    program += "}";

    QByteArray domain;
    for (int ink = 0; ink < inkCount; ++ink)
    {
        domain += "0 1 ";
    }
    const QByteArray function = addStream("/FunctionType 4 /Domain [" + domain + "] /Range [0 1 0 1 0 1 0 1]", program);
    return "[/DeviceN [/" + names.join(" /") + "] /DeviceCMYK " + function + "]";
}

QByteArray RasterTestPage::createIccBased(const QByteArray& profile, int componentCount)
{
    return "[/ICCBased " + addStream("/N " + QByteArray::number(componentCount), profile) + "]";
}

QByteArray RasterTestPage::createIndexed(const QByteArray& baseSpace, const std::vector<unsigned char>& table, int componentCount)
{
    const QByteArray bytes(reinterpret_cast<const char*>(table.data()), qsizetype(table.size()));
    return "[/Indexed " + baseSpace + " " + QByteArray::number(qsizetype(table.size()) / componentCount - 1) + " <" + bytes.toHex() + ">]";
}

// ---------------------------------------------------------------------------------------------------------------------
//  Drawing
// ---------------------------------------------------------------------------------------------------------------------

QByteArrayList RasterTestImage::getProcessChannels(RasterColorSpace::Model model)
{
    switch (model)
    {
        case RasterColorSpace::Model::Gray:
            return { "Gray" };
        case RasterColorSpace::Model::RGB:
            return { "Red", "Green", "Blue" };
        case RasterColorSpace::Model::CMYK:
            return { "Cyan", "Magenta", "Yellow", "Black" };
    }

    throw std::logic_error("unknown model of a color space");
}

pdf::PDFCMSPointer RasterTestDrawer::createColorManagement(const pdf::PDFDocument& document, RasterTestDrawOptions::ColorManagement colorManagement)
{
    // The manager reads the profiles of the system, which takes long, so it is made only when it is needed
    if (colorManagement == RasterTestDrawOptions::ColorManagement::Simple)
    {
        return pdf::PDFCMSPointer(new pdf::PDFCMSGeneric());
    }

    // The folder of the settings has the profile of DeviceCMYK
    static const QString profileName = "pdf4qt-test-cmyk.icc";
    static const std::unique_ptr<const QTemporaryDir> profileDirectory = []()
    {
        std::unique_ptr<QTemporaryDir> directory = std::make_unique<QTemporaryDir>();
        QFile file(directory->filePath(profileName));
        const QByteArray profile = RasterTestProfiles::createCmyk();
        if (!file.open(QFile::WriteOnly) || file.write(profile) != profile.size())
        {
            throw std::runtime_error("the profile of the tests cannot be written");
        }
        return directory;
    }();

    pdf::PDFCMSManager manager(nullptr);
    manager.setDocument(&document);
    pdf::PDFCMSSettings settings;
    settings.profileDirectory = profileDirectory->path();
    manager.setSettings(settings);
    settings = manager.getDefaultSettings();
    settings.system = pdf::PDFCMSSettings::System::LittleCMS2;
    settings.profileDirectory = profileDirectory->path();

    // The profiles installed in the system can be before it
    const pdf::PDFColorProfileIdentifiers profiles = manager.getCMYKProfiles();
    const auto it = std::find_if(profiles.cbegin(), profiles.cend(), [](const pdf::PDFColorProfileIdentifier& identifier) { return identifier.id.endsWith(profileName); });
    if (it == profiles.cend())
    {
        throw std::runtime_error("the color management does not have the profile of the tests");
    }
    settings.deviceCMYK = it->id;
    manager.setSettings(settings);
    return manager.getCurrentCMS();
}

/// The ways of drawing of the normal view
class RasterTestNormalDrawer : public RasterTestDrawer
{
public:
    enum class Way
    {
        PainterDirect,
        PainterCompiled,
        Blend2DCompiled
    };

    explicit RasterTestNormalDrawer(Way way) : m_way(way) { }

    virtual QString getName() const override
    {
        switch (m_way)
        {
            case Way::PainterDirect:
                return "QPainter";
            case Way::PainterCompiled:
                return "Compiled page, QPainter";
            case Way::Blend2DCompiled:
                return "Compiled page, Blend2D";
        }
        return QString();
    }

    virtual RasterTestImage::Kind getKind() const override { return RasterTestImage::Kind::Paper; }

    virtual RasterTestImage draw(const pdf::PDFDocument& document, pdf::PDFInteger pageIndex, const RasterTestDrawOptions& options) const override
    {
        // The caches take a document, which they do not change
        pdf::PDFOptionalContentActivity activity(&document, pdf::OCUsage::View, nullptr);
        const pdf::PDFModifiedDocument modifiedDocument(const_cast<pdf::PDFDocument*>(&document), &activity);
        pdf::PDFFontCache fontCache(pdf::DEFAULT_FONT_CACHE_LIMIT, pdf::DEFAULT_REALIZED_FONT_CACHE_LIMIT);
        pdf::PDFICCProfileCache iccProfileCache;
        fontCache.setDocument(modifiedDocument);
        iccProfileCache.setDocument(modifiedDocument);

        const pdf::PDFCMSPointer cms = createColorManagement(document, options.colorManagement);

        const pdf::PDFRenderer::Features features = pdf::PDFRenderer::Antialiasing | pdf::PDFRenderer::TextAntialiasing | pdf::PDFRenderer::ClipToCropBox;
        pdf::PDFRenderer renderer(&document, &fontCache, &iccProfileCache, cms.data(), &activity, features, pdf::PDFMeshQualitySettings());
        renderer.setOperationControl(options.control);
        const pdf::PDFPage* page = document.getCatalog()->getPage(size_t(pageIndex));

        QImage image;
        QList<pdf::PDFRenderError> errors;
        if (m_way == Way::PainterDirect)
        {
            image = QImage(options.size, QImage::Format_ARGB32_Premultiplied);
            image.fill(Qt::white);
            QPainter painter(&image);
            errors = renderer.render(&painter, QRectF(QPointF(0, 0), QSizeF(options.size)), size_t(pageIndex));
        }
        else
        {
            pdf::PDFPrecompiledPage compiledPage;
            renderer.compile(&compiledPage, size_t(pageIndex));
            errors = compiledPage.getErrors();

            pdf::PDFRasterizer rasterizer(nullptr);
            rasterizer.reset(m_way == Way::Blend2DCompiled ? pdf::RendererEngine::Blend2D_SingleThread : pdf::RendererEngine::QPainter);
            image = rasterizer.render(pageIndex, page, &compiledPage, options.size, features, nullptr, cms.data(), pdf::PageRotation::None);
        }

        RasterTestImage result = createImage(image);
        for (const pdf::PDFRenderError& error : errors)
        {
            result.errors << error.message;
        }
        return result;
    }

private:
    static RasterTestImage createImage(const QImage& sourceImage)
    {
        RasterTestImage result;
        if (sourceImage.isNull())
        {
            result.errors << "The image is empty.";
            return result;
        }

        const QImage image = sourceImage.convertToFormat(QImage::Format_ARGB32);
        result.kind = RasterTestImage::Kind::Paper;
        result.width = image.width();
        result.height = image.height();
        result.channels = RasterTestImage::getProcessChannels(RasterColorSpace::Model::RGB);
        result.values.reserve(size_t(image.width()) * size_t(image.height()) * 3);
        for (int y = 0; y < image.height(); ++y)
        {
            const QRgb* row = reinterpret_cast<const QRgb*>(image.constScanLine(y));
            for (int x = 0; x < image.width(); ++x)
            {
                result.values.push_back(float(qRed(row[x])) / 255.0f);
                result.values.push_back(float(qGreen(row[x])) / 255.0f);
                result.values.push_back(float(qBlue(row[x])) / 255.0f);
            }
        }
        return result;
    }

    Way m_way;
};

RasterTestDrawer::Drawers RasterTestDrawer::createNormalDrawers()
{
    Drawers drawers;
    drawers.push_back(std::make_unique<RasterTestNormalDrawer>(RasterTestNormalDrawer::Way::PainterDirect));
    drawers.push_back(std::make_unique<RasterTestNormalDrawer>(RasterTestNormalDrawer::Way::PainterCompiled));
    drawers.push_back(std::make_unique<RasterTestNormalDrawer>(RasterTestNormalDrawer::Way::Blend2DCompiled));
    return drawers;
}

// ---------------------------------------------------------------------------------------------------------------------
//  Comparison
// ---------------------------------------------------------------------------------------------------------------------

QRect RasterTestComparison::getPixels(const QRectF& area, const QTransform& matrix, double margin, const RasterTestImage& image)
{
    // The pixels that are completely inside of the area, at least the margin from its edge. The small constant
    // absorbs the rounding of the matrix.
    constexpr double EPSILON = 1e-6;
    const QRectF deviceRect = matrix.mapRect(area).adjusted(margin, margin, -margin, -margin);
    const int left = std::max(0, qCeil(deviceRect.left() - EPSILON));
    const int top = std::max(0, qCeil(deviceRect.top() - EPSILON));
    const int right = std::min(image.width, qFloor(deviceRect.right() + EPSILON));
    const int bottom = std::min(image.height, qFloor(deviceRect.bottom() + EPSILON));
    return QRect(left, top, std::max(0, right - left), std::max(0, bottom - top));
}

QString RasterTestComparison::compareAreas(const RasterTestImage& image, const pdf::PDFPage* page, const std::vector<RasterTestArea>& areas, double tolerance)
{
    if (!image.isValid())
    {
        return QString("The page was not drawn: %1").arg(image.errors.join("; "));
    }
    if (areas.empty())
    {
        return QString("There is no area to compare.");
    }

    const QTransform matrix = pdf::PDFRenderer::createPagePointToDevicePointMatrix(page, QRectF(0, 0, image.width, image.height));
    const bool isPageGroup = image.kind == RasterTestImage::Kind::PageGroup;

    if (std::all_of(areas.cbegin(), areas.cend(), [](const RasterTestArea& area) { return area.isIllConditioned; }))
    {
        return QString("No area can be compared, all are ill-conditioned.");
    }

    QStringList differences;
    int differentAreas = 0;
    for (const RasterTestArea& area : areas)
    {
        if (area.isIllConditioned)
        {
            continue;
        }

        const QString areaText = QString("area [%1 %2 %3 %4] %5").arg(area.rect.left()).arg(area.rect.top()).arg(area.rect.right()).arg(area.rect.bottom()).arg(area.description);

        // The expected values in the order of the channels
        std::vector<double> expected;
        double alpha = 1.0;
        if (isPageGroup && area.pageGroup)
        {
            expected = area.pageGroup->process;
            expected.insert(expected.end(), area.pageGroup->spots.cbegin(), area.pageGroup->spots.cend());
            alpha = area.pageGroup->alpha;
            expected.push_back(alpha);
        }
        else if (!isPageGroup && area.paper)
        {
            expected = *area.paper;
        }
        else
        {
            return areaText + ": the expected color for this kind of image is missing";
        }
        if (qsizetype(expected.size()) != image.channels.size())
        {
            return areaText + QString(": %1 expected values, but the image has %2 channels (%3)").arg(expected.size()).arg(image.channels.size()).arg(QString::fromLatin1(image.channels.join(' ')));
        }

        const QRect pixels = getPixels(area.rect, matrix, area.margin, image);
        if (pixels.isEmpty())
        {
            return areaText + ": no pixel is inside of the area";
        }

        bool isDifferent = false;
        for (int y = pixels.top(); y <= pixels.bottom() && !isDifferent; ++y)
        {
            for (int x = pixels.left(); x <= pixels.right() && !isDifferent; ++x)
            {
                for (qsizetype channel = 0; channel < image.channels.size(); ++channel)
                {
                    // The color is undefined for the alpha 0, and its error grows with 1 / alpha
                    const bool isAlpha = isPageGroup && channel == image.channels.size() - 1;
                    const double channelTolerance = isAlpha || alpha >= 1.0 ? tolerance : tolerance / std::max(alpha, 1e-12);
                    if (!isAlpha && alpha < 1.0 && channelTolerance >= 1.0)
                    {
                        continue;
                    }

                    const double value = double(image.getValue(x, y, channel));
                    // A value that is not a number is a difference too
                    if (!(std::abs(value - expected[size_t(channel)]) <= channelTolerance))
                    {
                        QStringList texts;
                        for (qsizetype i = 0; i < image.channels.size(); ++i)
                        {
                            texts << QString("%1 %2 (expected %3)").arg(QString::fromLatin1(image.channels[i])).arg(double(image.getValue(x, y, i)), 0, 'f', 4).arg(expected[size_t(i)], 0, 'f', 4);
                        }
                        if (differences.size() < MAXIMUM_DIFFERENCES)
                        {
                            differences << QString("%1, pixel (%2, %3): %4").arg(areaText).arg(x).arg(y).arg(texts.join(", "));
                        }
                        isDifferent = true;
                        break;
                    }
                }
            }
        }
        differentAreas += isDifferent ? 1 : 0;
    }

    if (differentAreas == 0)
    {
        return QString();
    }
    return QString("%1 of %2 areas differ (tolerance %3):\n%4").arg(differentAreas).arg(areas.size()).arg(tolerance).arg(differences.join('\n'));
}

QString RasterTestComparison::compareImages(const RasterTestImage& image, const RasterTestImage& expected, const pdf::PDFPage* page, const std::vector<QRectF>& areas, double tolerance, double margin)
{
    if (!image.isValid() || !expected.isValid())
    {
        return QString("A page was not drawn: %1").arg((image.errors + expected.errors).join("; "));
    }
    if (image.width != expected.width || image.height != expected.height || image.kind != expected.kind || image.channels != expected.channels)
    {
        return QString("The pictures have different sizes or channels.");
    }

    std::vector<QRect> pixelRects;
    if (areas.empty())
    {
        pixelRects.push_back(QRect(0, 0, image.width, image.height));
    }
    const QTransform matrix = pdf::PDFRenderer::createPagePointToDevicePointMatrix(page, QRectF(0, 0, image.width, image.height));
    for (const QRectF& area : areas)
    {
        pixelRects.push_back(getPixels(area, matrix, margin, image));
        if (pixelRects.back().isEmpty())
        {
            return QString("No pixel is inside of the area [%1 %2 %3 %4].").arg(area.left()).arg(area.top()).arg(area.right()).arg(area.bottom());
        }
    }

    QStringList differences;
    qint64 differentPixels = 0;
    for (const QRect& pixels : pixelRects)
    {
        for (int y = pixels.top(); y <= pixels.bottom(); ++y)
        {
            for (int x = pixels.left(); x <= pixels.right(); ++x)
            {
                bool isDifferent = false;
                for (qsizetype channel = 0; channel < image.channels.size(); ++channel)
                {
                    const double value = double(image.getValue(x, y, channel));
                    const double expectedValue = double(expected.getValue(x, y, channel));
                    if (!(std::abs(value - expectedValue) <= tolerance))
                    {
                        if (!isDifferent && differences.size() < MAXIMUM_DIFFERENCES)
                        {
                            differences << QString("pixel (%1, %2): %3 %4, expected %5").arg(x).arg(y).arg(QString::fromLatin1(image.channels[channel])).arg(value, 0, 'f', 4).arg(expectedValue, 0, 'f', 4);
                        }
                        isDifferent = true;
                    }
                }
                differentPixels += isDifferent ? 1 : 0;
            }
        }
    }

    if (differentPixels == 0)
    {
        return QString();
    }
    return QString("%1 pixels differ (tolerance %2):\n%3").arg(differentPixels).arg(tolerance).arg(differences.join('\n'));
}

/// Reads a page and paints nothing
class RasterTestPageReader : public pdf::PDFPageContentProcessor
{
public:
    using pdf::PDFPageContentProcessor::PDFPageContentProcessor;
};

QStringList RasterTestComparison::getPageErrors(const pdf::PDFDocument& document, pdf::PDFInteger pageIndex)
{
    pdf::PDFOptionalContentActivity activity(&document, pdf::OCUsage::View, nullptr);
    const pdf::PDFModifiedDocument modifiedDocument(const_cast<pdf::PDFDocument*>(&document), &activity);
    pdf::PDFFontCache fontCache(pdf::DEFAULT_FONT_CACHE_LIMIT, pdf::DEFAULT_REALIZED_FONT_CACHE_LIMIT);
    pdf::PDFICCProfileCache iccProfileCache;
    fontCache.setDocument(modifiedDocument);
    iccProfileCache.setDocument(modifiedDocument);
    pdf::PDFCMSGeneric cms;

    RasterTestPageReader reader(document.getCatalog()->getPage(size_t(pageIndex)), &document, &fontCache, &iccProfileCache, &cms, &activity, QTransform(), pdf::PDFMeshQualitySettings());
    QStringList result;
    for (const pdf::PDFRenderError& error : reader.processContents())
    {
        result << error.message;
    }
    return result;
}

}   // namespace pdftest
