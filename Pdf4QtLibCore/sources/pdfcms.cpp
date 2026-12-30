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

#include "pdfcms.h"
#include "pdfdocument.h"
#include "pdfexecutionpolicy.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStringList>
#include <QBuffer>
#include <QCoreApplication>
#include <QReadWriteLock>
#include <QSet>

#include <array>
#include <atomic>
#include <cmath>
#include <deque>
#include <limits>
#include <memory>
#include <tuple>

#include "pdfdbgheap.h"

#ifdef PDF4QT_COMPILER_CLANG
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wregister"
#endif

#ifdef PDF4QT_COMPILER_MSVC
#pragma warning(push)
#pragma warning(disable:5033)
#endif
#ifndef CMS_NO_REGISTER_KEYWORD
#define CMS_NO_REGISTER_KEYWORD
#endif
#include <lcms2.h>
#include <lcms2_plugin.h>
#ifdef PDF4QT_COMPILER_MSVC
#pragma warning(pop)
#endif

#ifdef PDF4QT_COMPILER_CLANG
#pragma clang diagnostic pop
#endif

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#include <Icm.h>
#if defined(PDF4QT_USE_PRAGMA_LIB)
#pragma comment(lib, "Mscms")
#endif
#endif

#include <QMutex>
#include <QMutexLocker>

#include <atomic>
#include <map>
#include <unordered_map>
#include <iterator>
#include <string>

namespace pdf
{

QString getInfoFromProfile(cmsHPROFILE profile, cmsInfoType infoType);

#if defined(Q_OS_WIN)
static QStringList parseMultiString(const wchar_t* string)
{
    QStringList result;
    const wchar_t* current = string;
    while (current && *current)
    {
        const QString value = QString::fromWCharArray(current);
        if (!value.isEmpty())
        {
            result << value;
        }
        current += value.size() + 1;
    }

    return result;
}

static QByteArray getWindowsColorProfileData(const QString& profileName)
{
    std::wstring profileNameW = profileName.toStdWString();

    PROFILE profile = { };
    profile.dwType = PROFILE_FILENAME;
    profile.pProfileData = profileNameW.data();
    profile.cbDataSize = DWORD((profileNameW.size() + 1) * sizeof(wchar_t));

    HPROFILE profileHandle = OpenColorProfileW(&profile, PROFILE_READ, FILE_SHARE_READ, OPEN_EXISTING);
    if (!profileHandle)
    {
        return { };
    }

    DWORD profileSize = 0;
    QByteArray result;
    if (!GetColorProfileFromHandle(profileHandle, nullptr, &profileSize) && GetLastError() != ERROR_INSUFFICIENT_BUFFER)
    {
        CloseColorProfile(profileHandle);
        return { };
    }

    if (profileSize > 0)
    {
        result.resize(int(profileSize));
        if (!GetColorProfileFromHandle(profileHandle, reinterpret_cast<PBYTE>(result.data()), &profileSize))
        {
            result.clear();
        }
        else
        {
            result.resize(int(profileSize));
        }
    }

    CloseColorProfile(profileHandle);
    return result;
}

static HPROFILE openWindowsColorProfile(const QString& profileName)
{
    std::wstring profileNameW = profileName.toStdWString();

    PROFILE profile = { };
    profile.dwType = PROFILE_FILENAME;
    profile.pProfileData = profileNameW.data();
    profile.cbDataSize = DWORD((profileNameW.size() + 1) * sizeof(wchar_t));

    return OpenColorProfileW(&profile, PROFILE_READ, FILE_SHARE_READ, OPEN_EXISTING);
}

static PDFColorProfileIdentifier::Type getWindowsColorProfileType(HPROFILE profileHandle)
{
    PROFILEHEADER header = { };
    if (!GetColorProfileHeader(profileHandle, &header))
    {
        return PDFColorProfileIdentifier::Type::Invalid;
    }

    switch (header.phDataColorSpace)
    {
        case SPACE_GRAY:
            return PDFColorProfileIdentifier::Type::WindowsSystemGray;

        case SPACE_RGB:
            return PDFColorProfileIdentifier::Type::WindowsSystemRGB;

        case SPACE_CMYK:
            return PDFColorProfileIdentifier::Type::WindowsSystemCMYK;

        default:
            break;
    }

    return PDFColorProfileIdentifier::Type::Invalid;
}

static PDFColorProfileIdentifiers getInstalledWindowsColorProfiles()
{
    PDFColorProfileIdentifiers result;

    ENUMTYPEW enumRecord = { };
    enumRecord.dwSize = sizeof(ENUMTYPEW);
    enumRecord.dwVersion = ENUM_TYPE_VERSION;

    DWORD bufferSize = 0;
    DWORD profileCount = 0;
    if (!EnumColorProfilesW(nullptr, &enumRecord, nullptr, &bufferSize, &profileCount) && GetLastError() != ERROR_INSUFFICIENT_BUFFER)
    {
        return result;
    }

    if (bufferSize == 0)
    {
        return result;
    }

    QByteArray buffer(int(bufferSize), Qt::Uninitialized);
    if (!EnumColorProfilesW(nullptr, &enumRecord, reinterpret_cast<PBYTE>(buffer.data()), &bufferSize, &profileCount))
    {
        return result;
    }

    for (const QString& profileName : parseMultiString(reinterpret_cast<const wchar_t*>(buffer.constData())))
    {
        HPROFILE profileHandle = openWindowsColorProfile(profileName);
        if (!profileHandle)
        {
            continue;
        }

        const PDFColorProfileIdentifier::Type csiType = getWindowsColorProfileType(profileHandle);
        CloseColorProfile(profileHandle);

        if (csiType != PDFColorProfileIdentifier::Type::Invalid)
        {
            QString description = QFileInfo(profileName).completeBaseName();
            result.emplace_back(PDFColorProfileIdentifier::createWindowsSystem(csiType, qMove(description), profileName));
        }
    }

    return result;
}
#endif

// Buffers of the colors of a single call, which are not in the cache of the converted colors, reused by
// the threads converting the rows of an image.
static thread_local std::vector<float> s_missedColors;
static thread_local std::vector<unsigned char> s_missedOutput;
static thread_local std::vector<std::pair<size_t, quint64>> s_missedPixels;

/// Cache of the colors converted by one transform to 8-bit RGB. The samples of an image have mostly 8 bits
/// or less and their colors repeat (a scanned page has millions of pixels, but only a few colors), while the
/// conversion of one pixel by Little CMS is slow. Each color is converted by the transform once, so the
/// result is the same as without the cache. A color, which is not a multiple of 1/255 (samples of 16 bits),
/// is always converted.
///
/// The cache has a fixed size, a new color replaces the old one at its place. An entry is a single atomic
/// number with the color and its result, so it is always consistent and the threads need no lock.
class PDFLittleCMSColorCache
{
public:
    explicit PDFLittleCMSColorCache() : m_entries(size_t(1) << INDEX_BITS) { }

    /// Converts the colors
    /// \param transform Transform to 8-bit RGB (the same one for each call)
    /// \param colors Colors, components are in the range [0, 1]
    /// \param channels Number of the components of a color (1 - 4)
    /// \param scale Scale of the components of the input of the transform
    /// \param pixels Number of the colors
    /// \param outputBuffer Output buffer in format RGB_888
    void convert(cmsHTRANSFORM transform, const float* colors, size_t channels, float scale, size_t pixels, unsigned char* outputBuffer);

private:
    static constexpr int INDEX_BITS = 18;
    static constexpr quint64 VALID_FLAG = quint64(1) << 63;     ///< The entry (or the key) is valid
    static constexpr int COLOR_SHIFT = 24;                      ///< The color is above the 24 bits of the result

    /// Returns the key of the color (the valid flag and the color, the bits of the result are zero),
    /// or zero, if a component is not a multiple of 1/255.
    static inline quint64 getKey(const float* color, size_t channels);

    /// Returns the index of the entry of the key
    static inline size_t getIndex(quint64 key) { return (quint32(key >> COLOR_SHIFT) * quint32(2654435769u)) >> (32 - INDEX_BITS); }

    std::vector<std::atomic<quint64>> m_entries;
};

quint64 PDFLittleCMSColorCache::getKey(const float* color, size_t channels)
{
    // The rounding error of the samples in the float format is about 1e-5 (in the units of 1/255),
    // the samples of 16 bits differ by at least 1/257 from the multiples, which they are not equal to.
    constexpr float TOLERANCE = 1e-4f;

    quint32 packedColor = 0;
    for (size_t i = 0; i < channels; ++i)
    {
        const float value = color[i] * 255.0f;
        if (!(value >= 0.0f && value <= 255.0f))
        {
            return 0;
        }

        const quint32 sample = static_cast<quint32>(value + 0.5f);
        if (std::abs(value - float(sample)) > TOLERANCE)
        {
            return 0;
        }

        packedColor = (packedColor << 8) | sample;
    }

    return VALID_FLAG | (quint64(packedColor) << COLOR_SHIFT);
}

void PDFLittleCMSColorCache::convert(cmsHTRANSFORM transform, const float* colors, size_t channels, float scale, size_t pixels, unsigned char* outputBuffer)
{
    Q_ASSERT(channels >= 1 && channels <= 4);

    s_missedColors.clear();
    s_missedPixels.clear();

    bool isPreviousConverted = false;
    for (size_t i = 0; i < pixels; ++i)
    {
        const float* color = colors + i * channels;

        // Neighboring pixels have often the same color (the paper of a scanned page)
        if (isPreviousConverted && std::equal(color, color + channels, color - channels))
        {
            unsigned char* output = outputBuffer + i * 3;
            std::copy(output - 3, output, output);
            continue;
        }

        const quint64 key = getKey(color, channels);

        if (key)
        {
            const quint64 entry = m_entries[getIndex(key)].load(std::memory_order_relaxed);
            if ((entry >> COLOR_SHIFT) == (key >> COLOR_SHIFT))
            {
                unsigned char* output = outputBuffer + i * 3;
                output[0] = static_cast<unsigned char>(entry >> 16);
                output[1] = static_cast<unsigned char>(entry >> 8);
                output[2] = static_cast<unsigned char>(entry);
                isPreviousConverted = true;
                continue;
            }
        }

        isPreviousConverted = false;
        s_missedPixels.emplace_back(i, key);
        for (size_t j = 0; j < channels; ++j)
        {
            s_missedColors.push_back(color[j] * scale);
        }
    }

    if (s_missedPixels.empty())
    {
        return;
    }

    s_missedOutput.resize(s_missedPixels.size() * 3);
    cmsDoTransform(transform, s_missedColors.data(), s_missedOutput.data(), static_cast<cmsUInt32Number>(s_missedPixels.size()));

    const unsigned char* result = s_missedOutput.data();
    for (const auto& [pixel, key] : s_missedPixels)
    {
        std::copy(result, result + 3, outputBuffer + pixel * 3);
        if (key)
        {
            const quint64 entry = key | (quint64(result[0]) << 16) | (quint64(result[1]) << 8) | quint64(result[2]);
            m_entries[getIndex(key)].store(entry, std::memory_order_relaxed);
        }
        result += 3;
    }
}

/// Color management by Little CMS 2. Each instance has its own context of Little CMS (B200, R7-16 of the plan
/// of step 7 of phase 2): the alarm codes of the gamut check (PDFCMSSettings::outOfGamutColor) are a value of
/// a context, which a transform reads from its own context at the moment of the conversion; with the global
/// context, two color managements of different alarm colors (the view of a tab and the run of Soft Proofing,
/// two tabs) would overwrite each other from their threads. So every profile and every transform of an
/// instance is created by the ...THR functions with the context of the instance, the alarm codes are set by
/// cmsSetAlarmCodesTHR before the first transform, and the context is deleted after the last transform and
/// the last profile (the destructor). The context has the optimization plugin of PDF4QT (a new context does
/// not inherit the plugins of the global one). The conversions are thread-safe (cmsFLAGS_NOCACHE, the caches
/// of the transforms under their locks).
class PDFLittleCMS : public PDFCMS
{
public:
    explicit PDFLittleCMS(const PDFCMSManager* manager,
                          const PDFCMSSettings& settings,
                          const PDFColorConvertor& colorConvertor);
    virtual ~PDFLittleCMS() override;

    virtual bool isCompatible(const PDFCMSSettings& settings) const override;
    virtual QColor getPaperColor() const override;
    virtual QColor getColorFromDeviceGray(const PDFColor& color, RenderingIntent intent, PDFRenderErrorReporter* reporter) const override;
    virtual QColor getColorFromDeviceRGB(const PDFColor& color, RenderingIntent intent, PDFRenderErrorReporter* reporter) const override;
    virtual QColor getColorFromDeviceCMYK(const PDFColor& color, RenderingIntent intent, PDFRenderErrorReporter* reporter) const override;
    virtual QColor getColorFromXYZ(const PDFColor3& whitePoint, const PDFColor3& color, RenderingIntent intent, PDFRenderErrorReporter* reporter) const override;
    virtual QColor getColorFromICC(const PDFColor& color, RenderingIntent renderingIntent, const QByteArray& iccID, const QByteArray& iccData, PDFRenderErrorReporter* reporter) const override;
    virtual bool fillRGBBufferFromDeviceGray(const std::vector<float>& colors, RenderingIntent intent, unsigned char* outputBuffer, PDFRenderErrorReporter* reporter) const override;
    virtual bool fillRGBBufferFromDeviceRGB(const std::vector<float>& colors, RenderingIntent intent, unsigned char* outputBuffer, PDFRenderErrorReporter* reporter) const override;
    virtual bool fillRGBBufferFromDeviceCMYK(const std::vector<float>& colors, RenderingIntent intent, unsigned char* outputBuffer, PDFRenderErrorReporter* reporter) const override;
    virtual bool fillRGBBufferFromXYZ(const PDFColor3& whitePoint, const std::vector<float>& colors, RenderingIntent intent, unsigned char* outputBuffer, PDFRenderErrorReporter* reporter) const override;
    virtual bool fillRGBBufferFromICC(const std::vector<float>& colors, RenderingIntent renderingIntent, unsigned char* outputBuffer, const QByteArray& iccID, const QByteArray& iccData, PDFRenderErrorReporter* reporter) const override;
    virtual bool transformColorSpace(const ColorSpaceTransformParams& params) const override;
    virtual PDFColorConvertor getColorConvertor() const override;
    virtual QString getDeviceProfileName(ColorSpaceType type) const override;

private:
    void init();

    /// The optimization plugin of PDF4QT for the context of an instance (one static structure; Little CMS
    /// copies what it needs into the context)
    static cmsPluginOptimization* getOptimizationPlugin();

    static cmsBool optimizePipeline(cmsPipeline** Lut,
                                    cmsUInt32Number  Intent,
                                    cmsUInt32Number* InputFormat,
                                    cmsUInt32Number* OutputFormat,
                                    cmsUInt32Number* dwFlags);

    enum Profile
    {
        Output,
        Gray,
        RGB,
        CMYK,
        XYZ,
        SoftProofing,
        ProfileCount
    };

    /// Returns true, if we are doing soft-proofing
    bool isSoftProofing() const;

    /// Creates a profile using provided id and a list of profile descriptors.
    /// If profile can't be created, then null handle is returned. If \p preferOutputProfile
    /// is set to true, and given profile is not output profile, then first output profile
    /// is being selected.
    /// \param id Id of color profile
    /// \param profileDescriptors Profile descriptor list
    /// \param preferOutputProfile
    cmsHPROFILE createProfile(const QString& id, const PDFColorProfileIdentifiers& profileDescriptors, bool preferOutputProfile) const;

    /// The identifier createProfile uses for the arguments (the same choice); nullptr, when there is none
    static const PDFColorProfileIdentifier* findProfileIdentifier(const QString& id, const PDFColorProfileIdentifiers& profileDescriptors, bool preferOutputProfile);

    /// Gets transform from cache. If transform doesn't exist, then it is created.
    /// \param profile Color profile
    /// \param intent Rendering intent
    /// \param isRGB888Buffer If true, 8-bit RGB output buffer is used, otherwise FLOAT RGB output buffer is used
    cmsHTRANSFORM getTransform(Profile profile, RenderingIntent intent, bool isRGB888Buffer) const;

    /// Gets transform for ICC profile from cache. If transform doesn't exist, then it is created.
    /// \param iccData Data of icc profile
    /// \param iccID Icc profile id
    /// \param renderingIntent Rendering intent
    /// \param isRGB888Buffer If true, 8-bit RGB output buffer is used, otherwise FLOAT RGB output buffer is used
    cmsHTRANSFORM getTransformFromICCProfile(const QByteArray& iccData, const QByteArray& iccID, RenderingIntent renderingIntent, bool isRGB888Buffer) const;

    /// Returns transformation flags according to the current settings
    cmsUInt32Number getTransformationFlags() const;

    /// Calculates effective rendering intent. If rendering intent is auto,
    /// then \p intent is used, otherwise intent is overriden.
    RenderingIntent getEffectiveRenderingIntent(RenderingIntent intent) const;

    /// Gets transform from cache key.
    /// \param profile Color profile
    /// \param intent Rendering intent
    /// \param isRGB888Buffer If true, 8-bit RGB output buffer is used, otherwise FLOAT RGB output buffer is used
    static constexpr int getCacheKey(Profile profile, RenderingIntent intent, bool isRGB888Buffer) { return ((int(intent) * ProfileCount + profile) << 1) + (isRGB888Buffer ? 1 : 0); }

    /// Returns little CMS rendering intent
    /// \param intent Rendering intent
    static cmsUInt32Number getLittleCMSRenderingIntent(RenderingIntent intent);

    /// Returns little CMS data format for profile
    /// \param profile Color profile handle
    static cmsUInt32Number getProfileDataFormat(cmsHPROFILE profile);

    /// Returns color from output color. Clamps invalid rgb output values to range [0.0, 1.0].
    /// \param color01 Rgb color (range 0-1 is assumed).
    static QColor getColorFromOutputColor(std::array<float, 3> color01);

    /// Returns transform key for transformation between various color spaces
    static QByteArray getTransformColorSpaceKey(const ColorSpaceTransformParams& params);

    cmsHTRANSFORM getTransformBetweenColorSpaces(const ColorSpaceTransformParams& params) const;

    /// Returns the cache of the colors converted by the transform. If it doesn't exist, then it is created.
    /// \param transform Transform from the caches of this instance, with 8-bit RGB output buffer
    PDFLittleCMSColorCache* getColorCache(cmsHTRANSFORM transform) const;

    const PDFCMSManager* m_manager;
    PDFCMSSettings m_settings;
    cmsContext m_context = nullptr;     ///< Own context of Little CMS (B200); created first, deleted last
    QColor m_paperColor;
    std::array<cmsHPROFILE, ProfileCount> m_profiles;
    std::array<QString, ProfileCount> m_profileNames;   ///< The name of the identifier of each profile, which was created (getDeviceProfileName)
    PDFColorConvertor m_colorConvertor;

    mutable QReadWriteLock m_transformationCacheLock;
    mutable std::unordered_map<int, cmsHTRANSFORM> m_transformationCache;

    mutable QReadWriteLock m_customIccProfileCacheLock;
    mutable std::map<std::pair<QByteArray, RenderingIntent>, cmsHTRANSFORM> m_customIccProfileCache;

    mutable QReadWriteLock m_transformColorSpaceCacheLock;
    mutable std::map<QByteArray, cmsHTRANSFORM> m_transformColorSpaceCache;

    // The transforms live as long as this instance, so they can be the keys
    mutable QReadWriteLock m_colorCachesLock;
    mutable std::unordered_map<cmsHTRANSFORM, std::unique_ptr<PDFLittleCMSColorCache>> m_colorCaches;
};

PDFLittleCMSColorCache* PDFLittleCMS::getColorCache(cmsHTRANSFORM transform) const
{
    {
        QReadLocker lock(&m_colorCachesLock);
        auto it = m_colorCaches.find(transform);
        if (it != m_colorCaches.cend())
        {
            return it->second.get();
        }
    }

    QWriteLocker lock(&m_colorCachesLock);
    std::unique_ptr<PDFLittleCMSColorCache>& cache = m_colorCaches[transform];
    if (!cache)
    {
        cache = std::make_unique<PDFLittleCMSColorCache>();
    }
    return cache.get();
}

bool PDFLittleCMS::fillRGBBufferFromDeviceGray(const std::vector<float>& colors,
                                               RenderingIntent intent,
                                               unsigned char* outputBuffer,
                                               PDFRenderErrorReporter* reporter) const
{
    cmsHTRANSFORM transform = getTransform(Gray, getEffectiveRenderingIntent(intent), true);

    if (!transform)
    {
        reporter->reportRenderErrorOnce(RenderErrorType::Error, PDFTranslationContext::tr("Conversion from gray to output device using CMS failed."));
        return false;
    }

    if (cmsGetTransformInputFormat(transform) == TYPE_GRAY_FLT)
    {
        Q_ASSERT(cmsGetTransformOutputFormat(transform) == TYPE_RGB_8);
        getColorCache(transform)->convert(transform, colors.data(), 1, 1.0f, colors.size(), outputBuffer);
        return true;
    }
    else
    {
        reporter->reportRenderErrorOnce(RenderErrorType::Error, PDFTranslationContext::tr("Conversion from gray to output device using CMS failed - invalid data format."));
    }

    return false;
}

bool PDFLittleCMS::fillRGBBufferFromDeviceRGB(const std::vector<float>& colors, RenderingIntent intent, unsigned char* outputBuffer, PDFRenderErrorReporter* reporter) const
{
    cmsHTRANSFORM transform = getTransform(RGB, getEffectiveRenderingIntent(intent), true);

    if (!transform)
    {
        reporter->reportRenderErrorOnce(RenderErrorType::Error, PDFTranslationContext::tr("Conversion from RGB to output device using CMS failed."));
        return false;
    }

    const cmsUInt32Number inputFormat = cmsGetTransformInputFormat(transform);
    if (inputFormat == TYPE_RGB_FLT && (colors.size()) % T_CHANNELS(inputFormat) == 0)
    {
        Q_ASSERT(cmsGetTransformOutputFormat(transform) == TYPE_RGB_8);
        getColorCache(transform)->convert(transform, colors.data(), T_CHANNELS(inputFormat), 1.0f, colors.size() / T_CHANNELS(inputFormat), outputBuffer);
        return true;
    }
    else
    {
        reporter->reportRenderErrorOnce(RenderErrorType::Error, PDFTranslationContext::tr("Conversion from RGB to output device using CMS failed - invalid data format."));
    }

    return false;
}

bool PDFLittleCMS::fillRGBBufferFromDeviceCMYK(const std::vector<float>& colors, RenderingIntent intent, unsigned char* outputBuffer, PDFRenderErrorReporter* reporter) const
{
    cmsHTRANSFORM transform = getTransform(CMYK, getEffectiveRenderingIntent(intent), true);

    if (!transform)
    {
        reporter->reportRenderErrorOnce(RenderErrorType::Error, PDFTranslationContext::tr("Conversion from CMYK to output device using CMS failed."));
        return false;
    }

    const cmsUInt32Number inputFormat = cmsGetTransformInputFormat(transform);
    if (inputFormat == TYPE_CMYK_FLT && (colors.size()) % T_CHANNELS(inputFormat) == 0)
    {
        Q_ASSERT(cmsGetTransformOutputFormat(transform) == TYPE_RGB_8);
        getColorCache(transform)->convert(transform, colors.data(), T_CHANNELS(inputFormat), 100.0f, colors.size() / T_CHANNELS(inputFormat), outputBuffer);
        return true;
    }
    else
    {
        reporter->reportRenderErrorOnce(RenderErrorType::Error, PDFTranslationContext::tr("Conversion from CMYK to output device using CMS failed - invalid data format."));
    }

    return false;
}

bool PDFLittleCMS::fillRGBBufferFromXYZ(const PDFColor3& whitePoint, const std::vector<float>& colors, RenderingIntent intent, unsigned char* outputBuffer, PDFRenderErrorReporter* reporter) const
{
    cmsHTRANSFORM transform = getTransform(XYZ, getEffectiveRenderingIntent(intent), true);

    if (!transform)
    {
        reporter->reportRenderErrorOnce(RenderErrorType::Error, PDFTranslationContext::tr("Conversion from XYZ to output device using CMS failed."));
        return false;
    }

    const cmsUInt32Number inputFormat = cmsGetTransformInputFormat(transform);
    if (inputFormat == TYPE_XYZ_FLT && (colors.size()) % T_CHANNELS(inputFormat) == 0)
    {
        Q_ASSERT(cmsGetTransformOutputFormat(transform) == TYPE_RGB_8);

        PDFColorComponentMatrix_3x3 adaptationMatrix = PDFChromaticAdaptationXYZ::createWhitepointChromaticAdaptation(getDefaultXYZWhitepoint(), whitePoint, m_settings.colorAdaptationXYZ);
        std::vector<float> fixedColors = colors;

        const size_t count = fixedColors.size() / 3;
        for (size_t i = 0; i < count; ++i)
        {
            const size_t indexX = i * 3;
            const size_t indexY = i * 3 + 1;
            const size_t indexZ = i * 3 + 2;
            const PDFColor3 sourceXYZ = { fixedColors[indexX], fixedColors[indexY], fixedColors[indexZ] };
            const PDFColor3 adaptedXYZ = adaptationMatrix * sourceXYZ;
            fixedColors[indexX] = adaptedXYZ[0];
            fixedColors[indexY] = adaptedXYZ[1];
            fixedColors[indexZ] = adaptedXYZ[2];
        }

        cmsDoTransform(transform, fixedColors.data(), outputBuffer, static_cast<cmsUInt32Number>(colors.size()) / T_CHANNELS(inputFormat));
        return true;
    }
    else
    {
        reporter->reportRenderErrorOnce(RenderErrorType::Error, PDFTranslationContext::tr("Conversion from XYZ to output device using CMS failed - invalid data format."));
    }

    return false;
}

bool PDFLittleCMS::fillRGBBufferFromICC(const std::vector<float>& colors, RenderingIntent renderingIntent, unsigned char* outputBuffer, const QByteArray& iccID, const QByteArray& iccData, PDFRenderErrorReporter* reporter) const
{
    cmsHTRANSFORM transform = getTransformFromICCProfile(iccData, iccID, renderingIntent, true);

    if (!transform)
    {
        reporter->reportRenderErrorOnce(RenderErrorType::Error, PDFTranslationContext::tr("Conversion from icc profile space to output device using CMS failed."));
        return false;
    }

    const cmsUInt32Number format = cmsGetTransformInputFormat(transform);
    const cmsUInt32Number channels = T_CHANNELS(format);
    const cmsUInt32Number colorSpace = T_COLORSPACE(format);
    const bool isCMYK = colorSpace == PT_CMYK;

    if (colors.size() % channels == 0)
    {
        getColorCache(transform)->convert(transform, colors.data(), channels, isCMYK ? 100.0f : 1.0f, colors.size() / channels, outputBuffer);
        return true;
    }
    else
    {
        reporter->reportRenderErrorOnce(RenderErrorType::Error, PDFTranslationContext::tr("Conversion from icc profile space to output device using CMS failed - invalid data format."));
    }

    return false;
}

bool PDFLittleCMS::transformColorSpace(const PDFCMS::ColorSpaceTransformParams& params) const
{
    PDFCMS::ColorSpaceTransformParams transformedParams = params;
    transformedParams.intent = getEffectiveRenderingIntent(transformedParams.intent);

    cmsHTRANSFORM transform = getTransformBetweenColorSpaces(transformedParams);
    if (!transform)
    {
        return false;
    }

    const cmsUInt32Number inputProfileFormat = cmsGetTransformInputFormat(transform);
    const cmsUInt32Number inputChannels = T_CHANNELS(inputProfileFormat);
    const cmsUInt32Number inputColorSpace = T_COLORSPACE(inputProfileFormat);
    const bool isInputCMYK = inputColorSpace == PT_CMYK;
    const float* inputColors = params.input.begin();
    std::vector<float> cmykColors;

    const cmsUInt32Number outputProfileFormat = cmsGetTransformOutputFormat(transform);
    const cmsUInt32Number outputChannels = T_CHANNELS(outputProfileFormat);
    const cmsUInt32Number outputColorSpace = T_COLORSPACE(outputProfileFormat);
    const bool isOutputCMYK = outputColorSpace == PT_CMYK;

    if (isInputCMYK)
    {
        cmykColors = std::vector<float>(params.input.cbegin(), params.input.cend());
        for (size_t i = 0; i < cmykColors.size(); ++i)
        {
            cmykColors[i] = cmykColors[i] * 100.0f;
        }
        inputColors = cmykColors.data();
    }

    const cmsUInt32Number inputPixelCount = static_cast<cmsUInt32Number>(params.input.size()) / inputChannels;
    const cmsUInt32Number outputPixelCount = static_cast<cmsUInt32Number>(params.output.size()) / outputChannels;

    if (params.input.size() % inputChannels == 0 &&
        params.output.size() % outputChannels == 0 &&
        inputPixelCount == outputPixelCount)
    {
        PDFColorBuffer outputBuffer = params.output;

        if (inputPixelCount > params.multithreadingThreshold)
        {
            struct TransformInfo
            {
                inline TransformInfo(const float* source, float* target, cmsUInt32Number pixelCount) :
                    source(source),
                    target(target),
                    pixelCount(pixelCount)
                {

                }

                const float* source = nullptr;
                float* target = nullptr;
                cmsUInt32Number pixelCount = 0;
            };

            const cmsUInt32Number blockSize = 4096;
            std::vector<TransformInfo> infos;
            infos.reserve(inputPixelCount / blockSize + 1);

            const float* sourcePointer = inputColors;
            float* targetPointer = outputBuffer.begin();

            cmsUInt32Number remainingPixelCount = inputPixelCount;
            while (remainingPixelCount > 0)
            {
                const cmsUInt32Number currentPixelCount = qMin(blockSize, remainingPixelCount);
                infos.emplace_back(sourcePointer, targetPointer, currentPixelCount);
                sourcePointer += currentPixelCount * inputChannels;
                targetPointer += currentPixelCount * outputChannels;
                remainingPixelCount -= currentPixelCount;
            }

            auto processEntry = [transform](const TransformInfo& info)
            {
                cmsDoTransform(transform, info.source, info.target, info.pixelCount);
            };
            PDFExecutionPolicy::execute(PDFExecutionPolicy::Scope::Content, infos.begin(), infos.end(), processEntry);
        }
        else
        {
            // Single-threaded transform
            cmsDoTransform(transform, inputColors, outputBuffer.begin(), inputPixelCount);
        }

        if (isOutputCMYK)
        {
            const PDFColorComponent colorQuotient = 1.0f / 100.0f;
            for (PDFColorComponent& color : outputBuffer)
            {
                color *= colorQuotient;
            }
        }

        return true;
    }
    else
    {
        return false;
    }

    return false;
}

PDFColorConvertor PDFLittleCMS::getColorConvertor() const
{
    return m_colorConvertor;
}

PDFLittleCMS::PDFLittleCMS(const PDFCMSManager* manager,
                           const PDFCMSSettings& settings,
                           const PDFColorConvertor& colorConvertor) :
    m_manager(manager),
    m_settings(settings),
    m_context(cmsCreateContext(getOptimizationPlugin(), nullptr)),
    m_paperColor(Qt::white),
    m_profiles(),
    m_colorConvertor(colorConvertor)
{
    init();
}

PDFLittleCMS::~PDFLittleCMS()
{
    // The transforms and the profiles belong to the context: they go first, the context last (R7-16)
    for (const auto& transformItem : m_transformationCache)
    {
        cmsHTRANSFORM transform = transformItem.second;
        if (transform)
        {
            cmsDeleteTransform(transform);
        }
    }

    for (const auto& transformItem : m_customIccProfileCache)
    {
        cmsHTRANSFORM transform = transformItem.second;
        if (transform)
        {
            cmsDeleteTransform(transform);
        }
    }

    for (const auto& transformItem : m_transformColorSpaceCache)
    {
        cmsHTRANSFORM transform = transformItem.second;
        if (transform)
        {
            cmsDeleteTransform(transform);
        }
    }

    for (cmsHPROFILE profile : m_profiles)
    {
        if (profile)
        {
            cmsCloseProfile(profile);
        }
    }

    if (m_context)
    {
        cmsDeleteContext(m_context);
    }
}

bool PDFLittleCMS::isCompatible(const PDFCMSSettings& settings) const
{
    return m_settings == settings;
}

QColor PDFLittleCMS::getPaperColor() const
{
    return m_paperColor;
}

QColor PDFLittleCMS::getColorFromDeviceGray(const PDFColor& color, RenderingIntent intent, PDFRenderErrorReporter* reporter) const
{
    cmsHTRANSFORM transform = getTransform(Gray, getEffectiveRenderingIntent(intent), false);

    if (!transform)
    {
        reporter->reportRenderErrorOnce(RenderErrorType::Error, PDFTranslationContext::tr("Conversion from gray to output device using CMS failed."));
        return QColor();
    }

    if (cmsGetTransformInputFormat(transform) == TYPE_GRAY_FLT && color.size() == 1)
    {
        Q_ASSERT(cmsGetTransformOutputFormat(transform) == TYPE_RGB_FLT);

        const float grayColor = color[0];
        std::array<float, 3> rgbOutputColor = { };
        cmsDoTransform(transform, &grayColor, rgbOutputColor.data(), 1);
        return getColorFromOutputColor(rgbOutputColor);
    }
    else
    {
        reporter->reportRenderErrorOnce(RenderErrorType::Error, PDFTranslationContext::tr("Conversion from gray to output device using CMS failed - invalid data format."));
    }

    return QColor();
}

QColor PDFLittleCMS::getColorFromDeviceRGB(const PDFColor& color, RenderingIntent intent, PDFRenderErrorReporter* reporter) const
{
    cmsHTRANSFORM transform = getTransform(RGB, getEffectiveRenderingIntent(intent), false);

    if (!transform)
    {
        reporter->reportRenderErrorOnce(RenderErrorType::Error, PDFTranslationContext::tr("Conversion from RGB to output device using CMS failed."));
        return QColor();
    }

    if (cmsGetTransformInputFormat(transform) == TYPE_RGB_FLT && color.size() == 3)
    {
        Q_ASSERT(cmsGetTransformOutputFormat(transform) == TYPE_RGB_FLT);

        std::array<float, 3> rgbInputColor = { color[0], color[1], color[2] };
        std::array<float, 3> rgbOutputColor = { };
        cmsDoTransform(transform, rgbInputColor.data(), rgbOutputColor.data(), 1);
        return getColorFromOutputColor(rgbOutputColor);
    }
    else
    {
        reporter->reportRenderErrorOnce(RenderErrorType::Error, PDFTranslationContext::tr("Conversion from RGB to output device using CMS failed - invalid data format."));
    }

    return QColor();
}

QColor PDFLittleCMS::getColorFromDeviceCMYK(const PDFColor& color, RenderingIntent intent, PDFRenderErrorReporter* reporter) const
{
    cmsHTRANSFORM transform = getTransform(CMYK, getEffectiveRenderingIntent(intent), false);

    if (!transform)
    {
        reporter->reportRenderErrorOnce(RenderErrorType::Error, PDFTranslationContext::tr("Conversion from CMYK to output device using CMS failed."));
        return QColor();
    }

    if (cmsGetTransformInputFormat(transform) == TYPE_CMYK_FLT && color.size() == 4)
    {
        Q_ASSERT(cmsGetTransformOutputFormat(transform) == TYPE_RGB_FLT);

        std::array<float, 4> cmykInputColor = { color[0] * 100.0f, color[1] * 100.0f, color[2] * 100.0f, color[3] * 100.0f };
        std::array<float, 3> rgbOutputColor = { };
        cmsDoTransform(transform, cmykInputColor.data(), rgbOutputColor.data(), 1);
        return getColorFromOutputColor(rgbOutputColor);
    }
    else
    {
        reporter->reportRenderErrorOnce(RenderErrorType::Error, PDFTranslationContext::tr("Conversion from CMYK to output device using CMS failed - invalid data format."));
    }

    return QColor();
}

QColor PDFLittleCMS::getColorFromXYZ(const PDFColor3& whitePoint, const PDFColor3& color, RenderingIntent intent, PDFRenderErrorReporter* reporter) const
{
    cmsHTRANSFORM transform = getTransform(XYZ, getEffectiveRenderingIntent(intent), false);

    if (!transform)
    {
        reporter->reportRenderErrorOnce(RenderErrorType::Error, PDFTranslationContext::tr("Conversion from XYZ to output device using CMS failed."));
        return QColor();
    }

    if (cmsGetTransformInputFormat(transform) == TYPE_XYZ_FLT && color.size() == 3)
    {
        Q_ASSERT(cmsGetTransformOutputFormat(transform) == TYPE_RGB_FLT);

        const PDFColorComponentMatrix_3x3 adaptationMatrix = PDFChromaticAdaptationXYZ::createWhitepointChromaticAdaptation(getDefaultXYZWhitepoint(), whitePoint, m_settings.colorAdaptationXYZ);
        const PDFColor3 xyzInputColor = adaptationMatrix * color;
        std::array<float, 3> rgbOutputColor = { };
        cmsDoTransform(transform, xyzInputColor.data(), rgbOutputColor.data(), 1);
        return getColorFromOutputColor(rgbOutputColor);
    }
    else
    {
        reporter->reportRenderErrorOnce(RenderErrorType::Error, PDFTranslationContext::tr("Conversion from XYZ to output device using CMS failed - invalid data format."));
    }

    return QColor();
}

cmsHTRANSFORM PDFLittleCMS::getTransformFromICCProfile(const QByteArray& iccData, const QByteArray& iccID, RenderingIntent renderingIntent, bool isRGB888Buffer) const
{
    RenderingIntent effectiveRenderingIntent = getEffectiveRenderingIntent(renderingIntent);
    const auto key = std::make_pair(iccID + (isRGB888Buffer ? "RGB_888" : "FLT"), effectiveRenderingIntent);
    QReadLocker lock(&m_customIccProfileCacheLock);
    auto it = m_customIccProfileCache.find(key);
    if (it == m_customIccProfileCache.cend())
    {
        lock.unlock();
        QWriteLocker writeLock(&m_customIccProfileCacheLock);

        // Now, we have locked cache for writing. We must find out,
        // if some other thread doesn't created the transformation already.
        it = m_customIccProfileCache.find(key);
        if (it == m_customIccProfileCache.cend())
        {
            cmsHTRANSFORM transform = cmsHTRANSFORM();
            cmsHPROFILE profile = cmsOpenProfileFromMemTHR(m_context, iccData.data(), cmsUInt32Number(iccData.size()));
            if (profile)
            {
                if (const cmsUInt32Number inputDataFormat = getProfileDataFormat(profile))
                {
                    cmsUInt32Number lcmsIntent = getLittleCMSRenderingIntent(effectiveRenderingIntent);

                    if (isSoftProofing())
                    {
                        cmsHPROFILE proofingProfile = m_profiles[SoftProofing];
                        RenderingIntent proofingIntent = m_settings.proofingIntent;
                        if (m_settings.proofingIntent == RenderingIntent::Auto)
                        {
                            proofingIntent = effectiveRenderingIntent;
                        }

                        transform = cmsCreateProofingTransformTHR(m_context, profile, inputDataFormat, m_profiles[Output], isRGB888Buffer ? TYPE_RGB_8 : TYPE_RGB_FLT, proofingProfile,
                                                                  lcmsIntent, getLittleCMSRenderingIntent(proofingIntent), getTransformationFlags());
                    }
                    else
                    {
                        transform = cmsCreateTransformTHR(m_context, profile, inputDataFormat, m_profiles[Output], isRGB888Buffer ? TYPE_RGB_8 : TYPE_RGB_FLT, lcmsIntent, getTransformationFlags());
                    }
                }
                cmsCloseProfile(profile);
            }

            it = m_customIccProfileCache.insert(std::make_pair(key, transform)).first;
        }

        return it->second;
    }
    else
    {
        return it->second;
    }

    return cmsHTRANSFORM();
}

QColor PDFLittleCMS::getColorFromICC(const PDFColor& color, RenderingIntent renderingIntent, const QByteArray& iccID, const QByteArray& iccData, PDFRenderErrorReporter* reporter) const
{
    cmsHTRANSFORM transform = getTransformFromICCProfile(iccData, iccID, renderingIntent, false);

    if (!transform)
    {
        reporter->reportRenderErrorOnce(RenderErrorType::Error, PDFTranslationContext::tr("Conversion from icc profile space to output device using CMS failed."));
        return QColor();
    }

    std::array<float, 4> inputBuffer = { };
    const cmsUInt32Number format = cmsGetTransformInputFormat(transform);
    const cmsUInt32Number channels = T_CHANNELS(format);
    const cmsUInt32Number colorSpace = T_COLORSPACE(format);
    const bool isCMYK = colorSpace == PT_CMYK;
    if (channels == color.size() && channels <= inputBuffer.size())
    {
        for (size_t i = 0; i < color.size(); ++i)
        {
            inputBuffer[i] = isCMYK ? color[i] * 100.0f : color[i];
        }

        std::array<float, 3> rgbOutputColor = { };
        cmsDoTransform(transform, inputBuffer.data(), rgbOutputColor.data(), 1);
        return getColorFromOutputColor(rgbOutputColor);
    }
    else
    {
        reporter->reportRenderErrorOnce(RenderErrorType::Error, PDFTranslationContext::tr("Conversion from icc profile space to output device using CMS failed - invalid data format."));
    }

    return QColor();
}

void PDFLittleCMS::init()
{
    // B200: the alarm codes belong to the context of this instance; they are set before the first
    // transform (the paper color below), the transforms read them at each conversion
    const QColor outOfGamutColor = m_settings.outOfGamutColor.isValid() ? m_settings.outOfGamutColor.toRgb() : QColor(Qt::red);
    cmsUInt16Number alarmCodes[cmsMAXCHANNELS] = { };
    alarmCodes[0] = cmsUInt16Number(qRound(qBound(0.0f, outOfGamutColor.redF(), 1.0f) * 0xFFFF));
    alarmCodes[1] = cmsUInt16Number(qRound(qBound(0.0f, outOfGamutColor.greenF(), 1.0f) * 0xFFFF));
    alarmCodes[2] = cmsUInt16Number(qRound(qBound(0.0f, outOfGamutColor.blueF(), 1.0f) * 0xFFFF));
    cmsSetAlarmCodesTHR(m_context, alarmCodes);

    // Jakub Melka: initialize all color profiles
    m_profiles[Output] = createProfile(m_settings.outputCS, m_manager->getOutputProfiles(), false);
    m_profiles[Gray] = createProfile(m_settings.deviceGray, m_manager->getGrayProfiles(), m_settings.isConsiderOutputIntent);
    m_profiles[RGB] = createProfile(m_settings.deviceRGB, m_manager->getRGBProfiles(), m_settings.isConsiderOutputIntent);
    m_profiles[CMYK] = createProfile(m_settings.deviceCMYK, m_manager->getCMYKProfiles(), m_settings.isConsiderOutputIntent);
    m_profiles[XYZ] = cmsCreateXYZProfileTHR(m_context);

    // The names of the device profiles (getDeviceProfileName): of the identifier each profile was created from
    const std::array<std::tuple<Profile, const QString*, const PDFColorProfileIdentifiers*>, 3> deviceProfiles = { std::make_tuple(Gray, &m_settings.deviceGray, &m_manager->getGrayProfiles()),
                                                                                                                  std::make_tuple(RGB, &m_settings.deviceRGB, &m_manager->getRGBProfiles()),
                                                                                                                  std::make_tuple(CMYK, &m_settings.deviceCMYK, &m_manager->getCMYKProfiles()) };
    for (const auto& item : deviceProfiles)
    {
        const PDFColorProfileIdentifier* identifier = findProfileIdentifier(*std::get<1>(item), *std::get<2>(item), m_settings.isConsiderOutputIntent);
        m_profileNames[std::get<0>(item)] = (m_profiles[std::get<0>(item)] && identifier) ? identifier->name : QString();
    }

    // The profile of the proof: an empty identifier is the first CMYK output intent of the document
    // (PDFCMSSettings::softProofingProfile); only when the proof or the gamut check is on
    if (m_settings.isSoftProofing || m_settings.isGamutChecking)
    {
        m_profiles[SoftProofing] = createProfile(m_manager->getEffectiveSoftProofingProfile(m_settings), m_manager->getCMYKProfiles(), false);
    }

    if (m_settings.isWhitePaperColorTransformed)
    {
        PDFRenderErrorReporterDummy reporter;
        m_paperColor = getColorFromDeviceRGB(PDFColor(1.0f, 1.0f, 1.0f), RenderingIntent::AbsoluteColorimetric, &reporter);

        // We must check color of the paper, it can be invalid, if error occurs...
        if (!m_paperColor.isValid())
        {
            m_paperColor = QColor(Qt::white);
        }
    }

    // 64 should be enough, because we can have 4 input color spaces (gray, RGB, CMYK and XYZ),
    // and 4 rendering intents. We have 4 * 4 = 16 input tables, so 64 will suffice enough
    // (because we then have 25% load factor).
    m_transformationCache.reserve(64);
}

cmsPluginOptimization* PDFLittleCMS::getOptimizationPlugin()
{
    // Initialized once (a thread-safe static), never changed afterwards: the contexts of the
    // instances read it at their creation from any thread
    static cmsPluginOptimization optimizationPlugin = []()
    {
        cmsPluginOptimization plugin = { };
        plugin.base.Magic = cmsPluginMagicNumber;
        plugin.base.Type = cmsPluginOptimizationSig;
        plugin.base.Next = nullptr;
        plugin.base.ExpectedVersion = LCMS_VERSION;
        plugin.OptimizePtr = &PDFLittleCMS::optimizePipeline;
        return plugin;
    }();

    return &optimizationPlugin;
}

cmsBool PDFLittleCMS::optimizePipeline(cmsPipeline** Lut, cmsUInt32Number Intent, cmsUInt32Number* InputFormat, cmsUInt32Number* OutputFormat, cmsUInt32Number* dwFlags)
{
    if (!(*dwFlags & cmsFLAGS_LOWRESPRECALC))
    {
        // Optimize only on low resolution precalculation
        return FALSE;
    }

    Q_UNUSED(Intent);

    // We will find, if we can optimize...
    bool shouldOptimize = false;
    for (auto stage = cmsPipelineGetPtrToFirstStage(*Lut); stage; stage = cmsStageNext(stage))
    {
        if (cmsStageType(stage) == cmsSigCurveSetElemType)
        {
            _cmsStageToneCurvesData* data = reinterpret_cast<_cmsStageToneCurvesData*>(cmsStageData(stage));
            for (cmsUInt32Number i = 0; i < data->nCurves; ++i)
            {
                const cmsToneCurve* curve = data->TheCurves[i];
                const cmsInt32Number type = cmsGetToneCurveParametricType(curve);

                if (type != 0 && !cmsIsToneCurveMultisegment(curve))
                {
                    shouldOptimize = true;
                }
            }
        }
    }

    if (shouldOptimize)
    {
        cmsContext contextId = cmsGetPipelineContextID(*Lut);
        cmsPipeline* pipeline = cmsPipelineAlloc(contextId, T_CHANNELS(*InputFormat), T_CHANNELS(*OutputFormat));

        if (!pipeline)
        {
            return FALSE;
        }

        for (auto stage = cmsPipelineGetPtrToFirstStage(*Lut); stage; stage = cmsStageNext(stage))
        {
            if (cmsStageType(stage) == cmsSigCurveSetElemType)
            {
                _cmsStageToneCurvesData* data = reinterpret_cast<_cmsStageToneCurvesData*>(cmsStageData(stage));
                std::vector<cmsToneCurve*> curves(data->nCurves, nullptr);

                for (cmsUInt32Number i = 0; i < data->nCurves; ++i)
                {
                    const cmsToneCurve* curve = data->TheCurves[i];
                    const cmsInt32Number type = cmsGetToneCurveParametricType(curve);

                    if (type != 0)
                    {
                        const cmsUInt32Number tableEntryCount = cmsGetToneCurveEstimatedTableEntries(curve);
                        const cmsUInt16Number* tableEntries = cmsGetToneCurveEstimatedTable(curve);

                        if (tableEntryCount > 0)
                        {
                            curves[i] = cmsBuildTabulatedToneCurve16(contextId, tableEntryCount, tableEntries);
                        }
                        else
                        {
                            curves[i] = cmsDupToneCurve(curve);
                        }
                    }
                    else
                    {
                        curves[i] = cmsDupToneCurve(curve);
                    }
                }

                cmsStageAllocToneCurves(contextId, cmsFloat32Number(curves.size()), curves.data());

                for (cmsToneCurve* curve : curves)
                {
                    cmsFreeToneCurve(curve);
                }
            }
            else
            {
                cmsPipelineInsertStage(pipeline, cmsAT_END, cmsStageDup(stage));
            }
        }

        cmsPipelineFree(*Lut);
        *Lut = pipeline;
    }

    return FALSE;
}

bool PDFLittleCMS::isSoftProofing() const
{
    return (m_settings.isSoftProofing || m_settings.isGamutChecking) && m_profiles[SoftProofing];
}

const PDFColorProfileIdentifier* PDFLittleCMS::findProfileIdentifier(const QString& id, const PDFColorProfileIdentifiers& profileDescriptors, bool preferOutputProfile)
{
    auto it = std::find_if(profileDescriptors.cbegin(), profileDescriptors.cend(), [&id](const PDFColorProfileIdentifier& identifier) { return identifier.id == id; });
    if (preferOutputProfile && it != profileDescriptors.end())
    {
        const PDFColorProfileIdentifier& identifier = *it;
        if (!identifier.isOutputIntentProfile)
        {
            // Find first output intent color profile
            auto itOutputIntentColorProfile = std::find_if(profileDescriptors.cbegin(), profileDescriptors.cend(), [](const PDFColorProfileIdentifier& identifier) { return identifier.isOutputIntentProfile; });
            if (itOutputIntentColorProfile != profileDescriptors.end())
            {
                it = itOutputIntentColorProfile;
            }
        }
    }
    return it != profileDescriptors.cend() ? &*it : nullptr;
}

QString PDFLittleCMS::getDeviceProfileName(ColorSpaceType type) const
{
    switch (type)
    {
        case ColorSpaceType::DeviceGray:
            return m_profileNames[Gray];
        case ColorSpaceType::DeviceRGB:
            return m_profileNames[RGB];
        case ColorSpaceType::DeviceCMYK:
            return m_profileNames[CMYK];
        default:
            return QString();
    }
}

cmsHPROFILE PDFLittleCMS::createProfile(const QString& id, const PDFColorProfileIdentifiers& profileDescriptors, bool preferOutputProfile) const
{
    const PDFColorProfileIdentifier* found = findProfileIdentifier(id, profileDescriptors, preferOutputProfile);
    auto it = found ? profileDescriptors.cbegin() + (found - profileDescriptors.data()) : profileDescriptors.cend();

    if (it != profileDescriptors.cend())
    {
        const PDFColorProfileIdentifier& identifier = *it;
        switch (identifier.type)
        {
            case PDFColorProfileIdentifier::Type::Gray:
            {
                cmsCIExyY whitePoint{ };
                if (cmsWhitePointFromTemp(&whitePoint, identifier.temperature))
                {
                    cmsToneCurve* gammaCurve = cmsBuildGamma(m_context, identifier.gamma);
                    cmsHPROFILE profile = cmsCreateGrayProfileTHR(m_context, &whitePoint, gammaCurve);
                    cmsFreeToneCurve(gammaCurve);
                    return profile;
                }
                break;
            }

            case PDFColorProfileIdentifier::Type::sRGB:
                return cmsCreate_sRGBProfileTHR(m_context);

            case PDFColorProfileIdentifier::Type::RGB:
            {
                cmsCIExyY whitePoint{ };
                if (cmsWhitePointFromTemp(&whitePoint, identifier.temperature))
                {
                    cmsCIExyYTRIPLE primaries;
                    primaries.Red = { identifier.primaryR.x(), identifier.primaryR.y(), 1.0 };
                    primaries.Green = { identifier.primaryG.x(), identifier.primaryG.y(), 1.0 };
                    primaries.Blue = { identifier.primaryB.x(), identifier.primaryB.y(), 1.0 };
                    cmsToneCurve* gammaCurve = cmsBuildGamma(m_context, identifier.gamma);
                    cmsToneCurve* toneCurves[3] = { gammaCurve, cmsDupToneCurve(gammaCurve), cmsDupToneCurve(gammaCurve) };
                    cmsHPROFILE profile = cmsCreateRGBProfileTHR(m_context, &whitePoint, &primaries, toneCurves);
                    cmsFreeToneCurveTriple(toneCurves);
                    return profile;
                }
                break;
            }
            case PDFColorProfileIdentifier::Type::FileGray:
            case PDFColorProfileIdentifier::Type::FileRGB:
            case PDFColorProfileIdentifier::Type::FileCMYK:
            {
                QFile file(PDFCMSManager::getProfileFilePath(identifier.id));
                if (file.open(QFile::ReadOnly))
                {
                    QByteArray fileContent = file.readAll();
                    file.close();

                    return cmsOpenProfileFromMemTHR(m_context, fileContent.data(), cmsUInt32Number(fileContent.size()));
                }

                break;
            }

            case PDFColorProfileIdentifier::Type::WindowsSystemGray:
            case PDFColorProfileIdentifier::Type::WindowsSystemRGB:
            case PDFColorProfileIdentifier::Type::WindowsSystemCMYK:
            {
#if defined(Q_OS_WIN)
                QByteArray fileContent = getWindowsColorProfileData(identifier.id);
                if (!fileContent.isEmpty())
                {
                    return cmsOpenProfileFromMemTHR(m_context, fileContent.data(), cmsUInt32Number(fileContent.size()));
                }
#endif

                break;
            }

            case PDFColorProfileIdentifier::Type::MemoryGray:
            case PDFColorProfileIdentifier::Type::MemoryRGB:
            case PDFColorProfileIdentifier::Type::MemoryCMYK:
                return cmsOpenProfileFromMemTHR(m_context, identifier.profileMemoryData.data(), cmsUInt32Number(identifier.profileMemoryData.size()));

            default:
                Q_ASSERT(false);
                break;
        }
    }

    return cmsHPROFILE();
}

cmsHTRANSFORM PDFLittleCMS::getTransform(Profile profile, RenderingIntent intent, bool isRGB888Buffer) const
{
    const int key = getCacheKey(profile, intent, isRGB888Buffer);

    QReadLocker lock(&m_transformationCacheLock);
    auto it = m_transformationCache.find(key);
    if (it == m_transformationCache.cend())
    {
        lock.unlock();
        QWriteLocker writeLock(&m_transformationCacheLock);

        // Now, we have locked cache for writing. We must find out,
        // if some other thread doesn't created the transformation already.
        it = m_transformationCache.find(key);
        if (it == m_transformationCache.cend())
        {
            cmsHTRANSFORM transform = cmsHTRANSFORM();
            cmsHPROFILE input = m_profiles[profile];
            cmsHPROFILE output = m_profiles[Output];

            if (input && output)
            {
                if (isSoftProofing())
                {
                    cmsHPROFILE proofingProfile = m_profiles[SoftProofing];
                    RenderingIntent proofingIntent = m_settings.proofingIntent;
                    if (m_settings.proofingIntent == RenderingIntent::Auto)
                    {
                        proofingIntent = intent;
                    }

                    transform = cmsCreateProofingTransformTHR(m_context, input, getProfileDataFormat(input), output, isRGB888Buffer ? TYPE_RGB_8 : TYPE_RGB_FLT, proofingProfile,
                                                              getLittleCMSRenderingIntent(intent), getLittleCMSRenderingIntent(proofingIntent), getTransformationFlags());
                }
                else
                {
                    transform = cmsCreateTransformTHR(m_context, input, getProfileDataFormat(input), output, isRGB888Buffer ? TYPE_RGB_8 : TYPE_RGB_FLT, getLittleCMSRenderingIntent(intent), getTransformationFlags());
                }
            }

            it = m_transformationCache.insert(std::make_pair(key, transform)).first;
        }

        // We must return it here to avoid race condition (after current block,
        // lock is not locked, because we unlocked lock for reading).
        return it->second;
    }

    return it->second;
}

cmsUInt32Number PDFLittleCMS::getTransformationFlags() const
{
    // Flag cmsFLAGS_NONEGATIVES is used here to avoid invalid transformation
    // between CMYK color space and RGB color space in the Ghent output suite examples.
    cmsUInt32Number flags = cmsFLAGS_NOCACHE | cmsFLAGS_NONEGATIVES;

    if (m_settings.isBlackPointCompensationActive)
    {
        flags |= cmsFLAGS_BLACKPOINTCOMPENSATION;
    }

    switch (m_settings.accuracy)
    {
        case PDFCMSSettings::Accuracy::Low:
            flags |= cmsFLAGS_LOWRESPRECALC;
            break;

        case PDFCMSSettings::Accuracy::Medium:
            break;

        case PDFCMSSettings::Accuracy::High:
            flags |= cmsFLAGS_HIGHRESPRECALC;
            break;

        default:
            Q_ASSERT(false);
            break;
    }

    if (m_settings.isGamutChecking)
    {
        flags |= cmsFLAGS_GAMUTCHECK;
    }

    if (m_settings.isSoftProofing)
    {
        flags |= cmsFLAGS_SOFTPROOFING;
    }

    return flags;
}

RenderingIntent PDFLittleCMS::getEffectiveRenderingIntent(RenderingIntent intent) const
{
    if (m_settings.intent != RenderingIntent::Auto)
    {
        return m_settings.intent;
    }

    return intent;
}

cmsUInt32Number PDFLittleCMS::getLittleCMSRenderingIntent(RenderingIntent intent)
{
    switch (intent)
    {
        case RenderingIntent::Perceptual:
            return INTENT_PERCEPTUAL;

        case RenderingIntent::AbsoluteColorimetric:
            return INTENT_ABSOLUTE_COLORIMETRIC;

        case RenderingIntent::RelativeColorimetric:
            return INTENT_RELATIVE_COLORIMETRIC;

        case RenderingIntent::Saturation:
            return INTENT_SATURATION;

        default:
            Q_ASSERT(false);
            break;
    }

    return INTENT_PERCEPTUAL;
}

cmsUInt32Number PDFLittleCMS::getProfileDataFormat(cmsHPROFILE profile)
{
    cmsColorSpaceSignature signature = cmsGetColorSpace(profile);
    switch (signature)
    {
        case cmsSigGrayData:
            return TYPE_GRAY_FLT;

        case cmsSigRgbData:
            return TYPE_RGB_FLT;

        case cmsSigCmykData:
            return TYPE_CMYK_FLT;

        case cmsSigXYZData:
            return TYPE_XYZ_FLT;

        default:
            break;
    }

    return 0;
}

QColor PDFLittleCMS::getColorFromOutputColor(std::array<float, 3> color01)
{
    QColor color(QColor::Rgb);
    color.setRgbF(qBound(0.0f, color01[0], 1.0f), qBound(0.0f, color01[1], 1.0f), qBound(0.0f, color01[2], 1.0f));
    return color;
}

QByteArray PDFLittleCMS::getTransformColorSpaceKey(const PDFCMS::ColorSpaceTransformParams& params)
{
    QByteArray key;

    QBuffer buffer(&key);
    buffer.open(QBuffer::WriteOnly);

    QDataStream stream(&buffer);
    stream << params.sourceType;
    stream << params.sourceIccId;
    stream << params.targetType;
    stream << params.targetIccId;
    stream << params.intent;

    buffer.close();

    return key;
}

cmsHTRANSFORM PDFLittleCMS::getTransformBetweenColorSpaces(const PDFCMS::ColorSpaceTransformParams& params) const
{
    QByteArray key = getTransformColorSpaceKey(params);
    QReadLocker lock(&m_transformColorSpaceCacheLock);
    auto it = m_transformColorSpaceCache.find(key);
    if (it == m_transformColorSpaceCache.cend())
    {
        lock.unlock();
        QWriteLocker writeLock(&m_transformColorSpaceCacheLock);

        // Now, we have locked cache for writing. We must find out,
        // if some other thread doesn't created the transformation already.
        it = m_transformColorSpaceCache.find(key);
        if (it == m_transformColorSpaceCache.cend())
        {
            cmsHPROFILE inputProfile = cmsHPROFILE();
            cmsHPROFILE outputProfile = cmsHPROFILE();
            cmsHTRANSFORM transform = cmsHTRANSFORM();

            switch (params.sourceType)
            {
                case ColorSpaceType::DeviceGray:
                    inputProfile = m_profiles[Gray];
                    break;

                case ColorSpaceType::DeviceRGB:
                    inputProfile = m_profiles[RGB];
                    break;

                case ColorSpaceType::DeviceCMYK:
                    inputProfile = m_profiles[CMYK];
                    break;

                case ColorSpaceType::XYZ:
                    inputProfile = m_profiles[XYZ];
                    break;

                case ColorSpaceType::ICC:
                    inputProfile = cmsOpenProfileFromMemTHR(m_context, params.sourceIccData.data(), cmsUInt32Number(params.sourceIccData.size()));
                    break;

                default:
                    Q_ASSERT(false);
                    break;
            }

            switch (params.targetType)
            {
                case ColorSpaceType::DeviceGray:
                    outputProfile = m_profiles[Gray];
                    break;

                case ColorSpaceType::DeviceRGB:
                    outputProfile = m_profiles[RGB];
                    break;

                case ColorSpaceType::DeviceCMYK:
                    outputProfile = m_profiles[CMYK];
                    break;

                case ColorSpaceType::XYZ:
                    outputProfile = m_profiles[XYZ];
                    break;

                case ColorSpaceType::ICC:
                    outputProfile = cmsOpenProfileFromMemTHR(m_context, params.targetIccData.data(), cmsUInt32Number(params.targetIccData.size()));
                    break;

                default:
                    Q_ASSERT(false);
                    break;
            }

            if (inputProfile && outputProfile)
            {
                transform = cmsCreateTransformTHR(m_context, inputProfile, getProfileDataFormat(inputProfile), outputProfile, getProfileDataFormat(outputProfile), getLittleCMSRenderingIntent(params.intent), getTransformationFlags());
            }

            if (params.sourceType == ColorSpaceType::ICC && inputProfile)
            {
                cmsCloseProfile(inputProfile);
            }

            if (params.targetType == ColorSpaceType::ICC && outputProfile)
            {
                cmsCloseProfile(outputProfile);
            }

            it = m_transformColorSpaceCache.insert(std::make_pair(key, transform)).first;
        }

        return it->second;
    }
    else
    {
        return it->second;
    }

    return cmsHTRANSFORM();
}

QString getInfoFromProfile(cmsHPROFILE profile, cmsInfoType infoType)
{
    QLocale locale;
    QString country = QLocale::territoryToString(locale.territory());
    QString language = QLocale::languageToString(locale.language());

    char countryCode[3] = { };
    char languageCode[3] = { };
    if (country.size() == 2)
    {
        countryCode[0] = country[0].toLatin1();
        countryCode[1] = country[1].toLatin1();
    }
    if (language.size() == 2)
    {
        languageCode[0] = language[0].toLatin1();
        languageCode[1] = language[1].toLatin1();
    }

    // Jakub Melka: try to get profile info from current language/country.
    // If it fails, then pick any language/any country.
    cmsUInt32Number bufferSize = cmsGetProfileInfo(profile, infoType, languageCode, countryCode, nullptr, 0);
    if (bufferSize)
    {
        std::vector<wchar_t> buffer(bufferSize, 0);
        cmsGetProfileInfo(profile, infoType, languageCode, countryCode, buffer.data(), static_cast<cmsUInt32Number>(buffer.size()));
        return QString::fromWCharArray(buffer.data());
    }

    bufferSize = cmsGetProfileInfo(profile, infoType, cmsNoLanguage, cmsNoCountry, nullptr, 0);
    if (bufferSize)
    {
        std::vector<wchar_t> buffer(bufferSize, 0);
        cmsGetProfileInfo(profile, infoType, cmsNoLanguage, cmsNoCountry, buffer.data(), static_cast<cmsUInt32Number>(buffer.size()));
        return QString::fromWCharArray(buffer.data());
    }

    return QString();
}

/// Helpers of the lists of the profiles of PDFCMSManager
class PDFCMSManagerHelper
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFCMSManager)

public:
    PDFCMSManagerHelper() = delete;

    /// The printing condition of an output intent (ISO 32000-2, 14.11.5, Table 401): /OutputConditionIdentifier,
    /// else /OutputCondition, else /Info, else "Output intent N"
    static QString getOutputCondition(const PDFOutputIntent& outputIntent, size_t index)
    {
        for (const QString* text : { &outputIntent.getOutputConditionIdentifier(), &outputIntent.getOutputCondition(), &outputIntent.getInfo() })
        {
            if (!text->trimmed().isEmpty())
            {
                return text->trimmed();
            }
        }
        return tr("Output intent %1").arg(index + 1);
    }

    /// Why an output intent without a stream of /DestOutputProfile has no profile of a proof: PDF 2.0 allows
    /// /DestOutputProfileRef (a profile outside of the document, which PDF4QT never fetches), PDF/X allows only
    /// the name of a registered printing condition (Table 401)
    static QString getMissingProfileReason(const PDFOutputIntent& outputIntent)
    {
        const PDFOutputIntentICCProfileInfo& reference = outputIntent.getOutputProfileInfo();
        if (!reference.getProfileName().isEmpty() || !reference.getChecksum().isEmpty() || !reference.getUrls().isNull())
        {
            return tr("The output intent refers to a profile outside of the document – no profile is embedded");
        }
        return tr("The output intent names the printing condition only – no profile is embedded");
    }

    /// The file of a profile of the system or of the profile folder is in the folder \p profileDirectory
    static bool isInDirectory(const QString& filePath, const QString& profileDirectory)
    {
        if (profileDirectory.isEmpty())
        {
            return false;
        }
        const QString fileDirectory = QFileInfo(filePath).absolutePath();
        const QString directory = QDir(profileDirectory).absolutePath();
#if defined(Q_OS_WIN)
        constexpr Qt::CaseSensitivity caseSensitivity = Qt::CaseInsensitive;
#else
        constexpr Qt::CaseSensitivity caseSensitivity = Qt::CaseSensitive;
#endif
        return QDir::cleanPath(fileDirectory).compare(QDir::cleanPath(directory), caseSensitivity) == 0;
    }

    /// The profile is an RGB matrix profile with the primaries of sRGB adapted to the white point D50 of the
    /// profile connection space (ISO 15076-1, IEC 61966-2-1) and its transfer curves. A profile made of
    /// tables only (ICC sRGB v4 preference) has no primaries: its description decides.
    static bool isSRGBProfile(cmsHPROFILE profile, const QString& description)
    {
        if (cmsGetColorSpace(profile) != cmsSigRgbData)
        {
            return false;
        }

        struct Channel { cmsTagSignature colorant; cmsTagSignature curve; double x; double y; double z; };
        const Channel channels[] = { { cmsSigRedColorantTag, cmsSigRedTRCTag, 0.4361, 0.2225, 0.0139 },
                                     { cmsSigGreenColorantTag, cmsSigGreenTRCTag, 0.3851, 0.7169, 0.0971 },
                                     { cmsSigBlueColorantTag, cmsSigBlueTRCTag, 0.1431, 0.0606, 0.7141 } };
        for (const Channel& channel : channels)
        {
            const cmsCIEXYZ* colorant = static_cast<const cmsCIEXYZ*>(cmsReadTag(profile, channel.colorant));
            const cmsToneCurve* curve = static_cast<const cmsToneCurve*>(cmsReadTag(profile, channel.curve));
            if (!colorant || !curve)
            {
                return description.contains(QLatin1String("sRGB"), Qt::CaseInsensitive);
            }

            constexpr double COLORANT_TOLERANCE = 0.003;
            if (qAbs(colorant->X - channel.x) > COLORANT_TOLERANCE || qAbs(colorant->Y - channel.y) > COLORANT_TOLERANCE || qAbs(colorant->Z - channel.z) > COLORANT_TOLERANCE)
            {
                return false;
            }

            // The transfer function of IEC 61966-2-1: ((V + 0.055) / 1.055) ^ 2.4; a pure gamma 2.2 is
            // darker near the black
            for (const double value : { 0.1, 0.5 })
            {
                constexpr double CURVE_TOLERANCE = 0.0025;
                const double expected = std::pow((value + 0.055) / 1.055, 2.4);
                if (qAbs(double(cmsEvalToneCurveFloat(curve, cmsFloat32Number(value))) - expected) > CURVE_TOLERANCE)
                {
                    return false;
                }
            }
        }
        return true;
    }
};

PDFCMSGeneric::PDFCMSGeneric(const PDFColorConvertor& colorConvertor) :
    m_colorConvertor(colorConvertor)
{

}

bool PDFCMSGeneric::isCompatible(const PDFCMSSettings& settings) const
{
    return settings.system == PDFCMSSettings::System::Generic;
}

QColor PDFCMSGeneric::getPaperColor() const
{
    return QColor(Qt::white);
}

QColor PDFCMSGeneric::getColorFromDeviceGray(const PDFColor& color, RenderingIntent intent, PDFRenderErrorReporter* reporter) const
{
    Q_UNUSED(color);
    Q_UNUSED(intent);
    Q_UNUSED(reporter);
    return QColor();
}

QColor PDFCMSGeneric::getColorFromDeviceRGB(const PDFColor& color, RenderingIntent intent, PDFRenderErrorReporter* reporter) const
{
    Q_UNUSED(color);
    Q_UNUSED(intent);
    Q_UNUSED(reporter);
    return QColor();
}

QColor PDFCMSGeneric::getColorFromDeviceCMYK(const PDFColor& color, RenderingIntent intent, PDFRenderErrorReporter* reporter) const
{
    Q_UNUSED(color);
    Q_UNUSED(intent);
    Q_UNUSED(reporter);
    return QColor();
}

QColor PDFCMSGeneric::getColorFromXYZ(const PDFColor3& whitePoint, const PDFColor3& color, RenderingIntent intent, PDFRenderErrorReporter* reporter) const
{
    Q_UNUSED(color);
    Q_UNUSED(intent);
    Q_UNUSED(reporter);
    Q_UNUSED(whitePoint);
    return QColor();
}

QColor PDFCMSGeneric::getColorFromICC(const PDFColor& color,
                                      RenderingIntent renderingIntent,
                                      const QByteArray& iccID,
                                      const QByteArray& iccData,
                                      PDFRenderErrorReporter* reporter) const
{
    Q_UNUSED(color);
    Q_UNUSED(renderingIntent);
    Q_UNUSED(iccID);
    Q_UNUSED(iccData);
    Q_UNUSED(reporter);
    return QColor();
}

bool PDFCMSGeneric::fillRGBBufferFromDeviceGray(const std::vector<float>& colors, RenderingIntent intent, unsigned char* outputBuffer, PDFRenderErrorReporter* reporter) const
{
    Q_UNUSED(intent);
    Q_UNUSED(reporter);

    for (float gray : colors)
    {
        const unsigned char value = static_cast<unsigned char>(qRound(qBound(0.0f, gray, 1.0f) * 255.0f));
        *outputBuffer++ = value;
        *outputBuffer++ = value;
        *outputBuffer++ = value;
    }

    return true;
}

bool PDFCMSGeneric::fillRGBBufferFromDeviceRGB(const std::vector<float>& colors, RenderingIntent intent, unsigned char* outputBuffer, PDFRenderErrorReporter* reporter) const
{
    Q_UNUSED(intent);
    Q_UNUSED(reporter);

    if (colors.size() % 3 != 0)
    {
        return false;
    }

    for (float component : colors)
    {
        *outputBuffer++ = static_cast<unsigned char>(qRound(qBound(0.0f, component, 1.0f) * 255.0f));
    }

    return true;
}

bool PDFCMSGeneric::fillRGBBufferFromDeviceCMYK(const std::vector<float>& colors, RenderingIntent intent, unsigned char* outputBuffer, PDFRenderErrorReporter* reporter) const
{
    Q_UNUSED(intent);
    Q_UNUSED(reporter);

    if (colors.size() % 4 != 0)
    {
        return false;
    }

    for (size_t i = 0, count = colors.size(); i < count; i += 4)
    {
        const float c = qBound(0.0f, colors[i + 0], 1.0f);
        const float m = qBound(0.0f, colors[i + 1], 1.0f);
        const float y = qBound(0.0f, colors[i + 2], 1.0f);
        const float k = qBound(0.0f, colors[i + 3], 1.0f);

        const float r = (1.0f - c) * (1.0f - k);
        const float g = (1.0f - m) * (1.0f - k);
        const float b = (1.0f - y) * (1.0f - k);

        *outputBuffer++ = static_cast<unsigned char>(qRound(r * 255.0f));
        *outputBuffer++ = static_cast<unsigned char>(qRound(g * 255.0f));
        *outputBuffer++ = static_cast<unsigned char>(qRound(b * 255.0f));
    }

    return true;
}

bool PDFCMSGeneric::fillRGBBufferFromXYZ(const PDFColor3& whitePoint, const std::vector<float>& colors, RenderingIntent intent, unsigned char* outputBuffer, PDFRenderErrorReporter* reporter) const
{
    Q_UNUSED(whitePoint);
    Q_UNUSED(colors);
    Q_UNUSED(intent);
    Q_UNUSED(outputBuffer);
    Q_UNUSED(reporter);
    return false;
}

bool PDFCMSGeneric::fillRGBBufferFromICC(const std::vector<float>& colors, RenderingIntent renderingIntent, unsigned char* outputBuffer, const QByteArray& iccID, const QByteArray& iccData, PDFRenderErrorReporter* reporter) const
{
    Q_UNUSED(colors);
    Q_UNUSED(renderingIntent);
    Q_UNUSED(outputBuffer);
    Q_UNUSED(iccID);
    Q_UNUSED(iccData);
    Q_UNUSED(reporter);
    return false;
}

bool PDFCMSGeneric::transformColorSpace(const PDFCMS::ColorSpaceTransformParams& params) const
{
    Q_UNUSED(params);
    return false;
}

PDFColorConvertor PDFCMSGeneric::getColorConvertor() const
{
    return m_colorConvertor;
}

PDFCMSManager::PDFCMSManager(QObject* parent) :
    BaseClass(parent),
    m_document(nullptr),
    m_mutex()
{

}

void PDFCMSManager::finalize()
{
    cmsUnregisterPlugins();
}

PDFCMSPointer PDFCMSManager::getCurrentCMS() const
{
    QMutexLocker lock(&m_mutex);
    return m_CMS.get(this, &PDFCMSManager::getCurrentCMSImpl);
}

void PDFCMSManager::setSettings(const PDFCMSSettings& settings)
{
    if (m_settings != settings)
    {
        // We must ensure, that mutex is not locked, while we are
        // sending signal about CMS change.
        {
            QMutexLocker lock(&m_mutex);
            m_settings = settings;
            clearCache();
        }

        Q_EMIT colorManagementSystemChanged();
    }
}

PDFColorConvertor PDFCMSManager::getColorConvertor() const
{
    QMutexLocker lock(&m_mutex);

    PDFColorConvertor colorConvertor;
    colorConvertor.setBackgroundColor(m_settings.backgroundColor);
    colorConvertor.setForegroundColor(m_settings.foregroundColor);
    colorConvertor.setHighContrastBrightnessFactor(m_settings.sigmoidSlopeFactor);
    colorConvertor.setBitonalThreshold(m_settings.bitonalThreshold);
    return colorConvertor;
}

const PDFColorProfileIdentifiers& PDFCMSManager::getOutputProfiles() const
{
    QMutexLocker lock(&m_mutex);
    return m_outputProfiles.get(this, &PDFCMSManager::getOutputProfilesImpl);
}

const PDFColorProfileIdentifiers& PDFCMSManager::getGrayProfiles() const
{
    QMutexLocker lock(&m_mutex);
    return m_grayProfiles.get(this, &PDFCMSManager::getGrayProfilesImpl);
}

const PDFColorProfileIdentifiers& PDFCMSManager::getRGBProfiles() const
{
    QMutexLocker lock(&m_mutex);
    return m_RGBProfiles.get(this, &PDFCMSManager::getRGBProfilesImpl);
}

const PDFColorProfileIdentifiers& PDFCMSManager::getCMYKProfiles() const
{
    QMutexLocker lock(&m_mutex);
    return m_CMYKProfiles.get(this, &PDFCMSManager::getCMYKProfilesImpl);
}

const PDFColorProfileIdentifiers& PDFCMSManager::getExternalProfiles() const
{
    // Jakub Melka: do not protect this by mutex, this function is private
    // and must be called only from mutex-protected code.
    return m_externalProfiles.get(this, &PDFCMSManager::getExternalProfilesImpl);
}

PDFCMSSettings PDFCMSManager::getDefaultSettings() const
{
    PDFCMSSettings settings;

    auto getFirstProfileId = [](const PDFColorProfileIdentifiers& identifiers)
    {
        if (!identifiers.empty())
        {
            return identifiers.front().id;
        }
        return QString();
    };

    settings.system = PDFCMSSettings::System::LittleCMS2;
    settings.outputCS = getFirstProfileId(getOutputProfiles());
    settings.deviceGray = getFirstProfileId(getGrayProfiles());
    settings.deviceRGB = getFirstProfileId(getRGBProfiles());
    settings.deviceCMYK = getFirstProfileId(getCMYKProfiles());

    return settings;
}

void PDFCMSManager::setDocument(const PDFDocument* document)
{
    std::optional<QMutexLocker<QRecursiveMutex>> lock;
    lock.emplace(&m_mutex);

    if (m_document == document)
    {
        return;
    }

    m_document = document;

    int i = 0;
    PDFColorProfileIdentifiers outputIntentProfiles;
    PDFSoftProofingProfiles outputIntentProofingProfiles;

    if (m_document)
    {
        const std::vector<PDFOutputIntent>& outputIntents = m_document->getCatalog()->getOutputIntents();
        const size_t outputIntentCount = qMin(outputIntents.size(), MAXIMUM_OUTPUT_INTENTS);
        for (size_t outputIntentIndex = 0; outputIntentIndex < outputIntentCount; ++outputIntentIndex)
        {
            const PDFOutputIntent& outputIntent = outputIntents[outputIntentIndex];

            // The output intent as a profile of the soft proof (FP-6): every output intent is in the menu,
            // the ones, which cannot be the profile of a proof, with their reasons (14.11.5, Table 401)
            PDFSoftProofingProfile proofingProfile;
            proofingProfile.source = PDFSoftProofingProfile::Source::OutputIntent;
            proofingProfile.outputCondition = PDFCMSManagerHelper::getOutputCondition(outputIntent, outputIntentIndex);
            proofingProfile.name = proofingProfile.outputCondition;
            proofingProfile.isAvailable = false;

            QByteArray content;
            bool isDamaged = false;

            try
            {
                // Try to read the profile from the output intent stream. If it fails, then do nothing.
                PDFObject outputProfileObject = m_document->getObject(outputIntent.getOutputProfile());
                if (outputProfileObject.isStream())
                {
                    content = m_document->getDecodedStream(outputProfileObject.getStream());
                    isDamaged = content.isEmpty();
                }
                else if (!outputProfileObject.isNull())
                {
                    // /DestOutputProfile, which is not a stream
                    isDamaged = true;
                }
            }
            catch (const PDFException&)
            {
                isDamaged = true;
            }

            if (content.isEmpty())
            {
                // Decoding of output profile failed (or there is none). Continue
                // with next output profile.
                proofingProfile.reason = isDamaged ? tr("The profile of the output intent is damaged") : PDFCMSManagerHelper::getMissingProfileReason(outputIntent);
                outputIntentProofingProfiles.push_back(std::move(proofingProfile));
                continue;
            }

            cmsHPROFILE profile = cmsOpenProfileFromMem(content.data(), cmsUInt32Number(content.size()));
            if (profile)
            {
                PDFColorProfileIdentifier::Type csiType = PDFColorProfileIdentifier::Type::Invalid;
                const cmsColorSpaceSignature colorSpace = cmsGetColorSpace(profile);
                switch (colorSpace)
                {
                    case cmsSigGrayData:
                        csiType = PDFColorProfileIdentifier::Type::MemoryGray;
                        proofingProfile.reason = tr("A gray profile – a soft proof needs a CMYK profile");
                        break;

                    case cmsSigRgbData:
                        csiType = PDFColorProfileIdentifier::Type::MemoryRGB;
                        proofingProfile.reason = tr("An RGB profile – a soft proof needs a CMYK profile");
                        break;

                    case cmsSigCmykData:
                        csiType = PDFColorProfileIdentifier::Type::MemoryCMYK;
                        proofingProfile.isAvailable = true;
                        break;

                    default:
                        proofingProfile.reason = tr("Not a CMYK profile – a soft proof needs a CMYK profile");
                        break;
                }

                QString description = getInfoFromProfile(profile, cmsInfoDescription);
                cmsCloseProfile(profile);

                if (!description.trimmed().isEmpty())
                {
                    proofingProfile.name = description;
                }

                // If we have a valid profile, then add it
                if (csiType != PDFColorProfileIdentifier::Type::Invalid)
                {
                    QString id = QString("@@OUTPUT_INTENT_PROFILE_%1").arg(++i);
                    if (proofingProfile.isAvailable)
                    {
                        proofingProfile.id = id;
                    }
                    outputIntentProfiles.emplace_back(PDFColorProfileIdentifier::createOutputIntent(csiType, qMove(description), qMove(id), qMove(content)));
                }
            }
            else
            {
                proofingProfile.reason = tr("The profile of the output intent is damaged");
            }

            outputIntentProofingProfiles.push_back(std::move(proofingProfile));
        }
    }

    bool outputIntentProfilesChanged = false;
    if (m_outputIntentProfiles != outputIntentProfiles || m_outputIntentProofingProfiles != outputIntentProofingProfiles)
    {
        m_outputIntentProfiles = qMove(outputIntentProfiles);
        m_outputIntentProofingProfiles = qMove(outputIntentProofingProfiles);
        clearCache();
        outputIntentProfilesChanged = true;
    }

    if (outputIntentProfilesChanged)
    {
        lock = std::nullopt;
        Q_EMIT colorManagementSystemChanged();
    }
}

PDFICCProfileInfo PDFCMSManager::getICCProfileInfo(const QByteArray& data)
{
    PDFICCProfileInfo info;
    if (data.isEmpty() || data.size() > (std::numeric_limits<int>::max)())
    {
        return info;
    }

    cmsHPROFILE profile = cmsOpenProfileFromMem(data.data(), cmsUInt32Number(data.size()));
    if (!profile)
    {
        return info;
    }

    const cmsColorSpaceSignature colorSpace = cmsGetColorSpace(profile);
    info.isValid = true;
    info.description = getInfoFromProfile(profile, cmsInfoDescription).trimmed();
    info.componentCount = int(cmsChannelsOf(colorSpace));
    info.version = QString::number(double(cmsGetProfileVersion(profile)), 'f', 1);
    switch (colorSpace)
    {
        case cmsSigGrayData:
            info.colorModel = QStringLiteral("Gray");
            break;
        case cmsSigRgbData:
            info.colorModel = QStringLiteral("RGB");
            break;
        case cmsSigCmykData:
            info.colorModel = QStringLiteral("CMYK");
            break;
        case cmsSigLabData:
            info.colorModel = QStringLiteral("Lab");
            break;
        default:
        {
            // The signature of the header: four characters ("2CLR", "XYZ ")
            const quint32 signature = quint32(colorSpace);
            for (int shift = 24; shift >= 0; shift -= 8)
            {
                const char character = char((signature >> shift) & 0xFF);
                info.colorModel += character > 0x20 && character < 0x7F ? QLatin1Char(character) : QLatin1Char(' ');
            }
            info.colorModel = info.colorModel.trimmed();
            break;
        }
    }
    info.isSRGB = PDFCMSManagerHelper::isSRGBProfile(profile, info.description);
    cmsCloseProfile(profile);
    return info;
}

QString PDFCMSManager::getSystemName(PDFCMSSettings::System system)
{
    switch (system)
    {
        case PDFCMSSettings::System::Generic:
            return tr("Generic");

        case PDFCMSSettings::System::LittleCMS2:
        {
            const int major = LCMS_VERSION / 1000;
            const int minor = (LCMS_VERSION % 1000) / 10;
            return tr("Little CMS %1.%2").arg(major).arg(minor);
        }

        default:
        {
            Q_ASSERT(false);
            break;
        }
    }

    return QString();
}

PDFSoftProofingProfiles PDFCMSManager::getSoftProofingProfiles() const
{
    QMutexLocker lock(&m_mutex);
    return m_softProofingProfiles.get(this, &PDFCMSManager::getSoftProofingProfilesImpl);
}

QString PDFCMSManager::getEffectiveSoftProofingProfile(const PDFCMSSettings& settings) const
{
    if (!settings.softProofingProfile.isEmpty())
    {
        return settings.softProofingProfile;
    }

    // The first CMYK output intent of the document (the output intents are in the order of the document)
    QMutexLocker lock(&m_mutex);
    for (const PDFSoftProofingProfile& profile : m_outputIntentProofingProfiles)
    {
        if (profile.isAvailable)
        {
            return profile.id;
        }
    }
    return QString();
}

QString PDFCMSManager::getProfileFilePath(const QString& id)
{
    // The identifiers of the files of the profiles are relative to the folder of the application
    // (getExternalColorProfiles; the stored settings keep them so): the file is found there, not in
    // the current folder of the process
    return QDir(QCoreApplication::applicationDirPath()).absoluteFilePath(id);
}

PDFSoftProofingProfiles PDFCMSManager::getSoftProofingProfilesImpl() const
{
    PDFSoftProofingProfiles result = m_outputIntentProofingProfiles;

    // The installed CMYK profiles of the system and the CMYK profiles of the profile folder (Q7.11: no
    // built-in profiles); getFilteredExternalProfiles keeps them only when they could be read as CMYK
    for (const PDFColorProfileIdentifier& identifier : getFilteredExternalProfiles(PDFColorProfileIdentifier::Type::FileCMYK))
    {
        PDFSoftProofingProfile profile;
        profile.id = identifier.id;
        profile.name = identifier.name.trimmed();

        switch (identifier.type)
        {
            case PDFColorProfileIdentifier::Type::WindowsSystemCMYK:
            {
                profile.source = PDFSoftProofingProfile::Source::System;
                profile.fileName = QFileInfo(identifier.id).fileName();

#if defined(Q_OS_WIN)
                // The list of the system has only the file name: the description of the profile is read here
                const QByteArray data = getWindowsColorProfileData(identifier.id);
                if (cmsHPROFILE handle = !data.isEmpty() ? cmsOpenProfileFromMem(data.data(), cmsUInt32Number(data.size())) : cmsHPROFILE())
                {
                    const QString description = getInfoFromProfile(handle, cmsInfoDescription).trimmed();
                    cmsCloseProfile(handle);
                    if (!description.isEmpty())
                    {
                        profile.name = description;
                    }
                }
#endif
                break;
            }

            default:
            {
                const QString filePath = getProfileFilePath(identifier.id);
                profile.source = PDFCMSManagerHelper::isInDirectory(filePath, m_settings.profileDirectory) ? PDFSoftProofingProfile::Source::ProfileFolder : PDFSoftProofingProfile::Source::System;
                profile.fileName = QFileInfo(filePath).fileName();
                break;
            }
        }

        if (profile.name.isEmpty())
        {
            profile.name = profile.fileName;
        }
        result.push_back(std::move(profile));
    }

    return result;
}

PDFCMSPointer PDFCMSManager::getCurrentCMSImpl() const
{
    switch (m_settings.system)
    {
        case PDFCMSSettings::System::Generic:
            return PDFCMSPointer(new PDFCMSGeneric(getColorConvertor()));

        case PDFCMSSettings::System::LittleCMS2:
            return PDFCMSPointer(new PDFLittleCMS(this, m_settings, getColorConvertor()));

        default:
            Q_ASSERT(false);
            break;
    }

    return PDFCMSPointer(new PDFCMSGeneric());
}

void PDFCMSManager::clearCache()
{
    QMutexLocker lock(&m_mutex);
    m_CMS.dirty();
    m_outputProfiles.dirty();
    m_grayProfiles.dirty();
    m_RGBProfiles.dirty();
    m_CMYKProfiles.dirty();
    m_externalProfiles.dirty();
    m_softProofingProfiles.dirty();
}

PDFColorProfileIdentifiers PDFCMSManager::getOutputProfilesImpl() const
{
    // Currently, we only support sRGB output color profile.
    return { PDFColorProfileIdentifier::createSRGB() };
}

PDFColorProfileIdentifiers PDFCMSManager::getGrayProfilesImpl() const
{
    // Jakub Melka: We create gray profiles for temperature 5000K, 6500K and 9300K.
    // We also use linear gamma and gamma value 2.2.
    PDFColorProfileIdentifiers result =
    {
        PDFColorProfileIdentifier::createGray(tr("Gray D65, γ = 2.2"), "@GENERIC_Gray_D65_g22", 6500.0, 2.2),
        PDFColorProfileIdentifier::createGray(tr("Gray D50, γ = 2.2"), "@GENERIC_Gray_D50_g22", 5000.0, 2.2),
        PDFColorProfileIdentifier::createGray(tr("Gray D93, γ = 2.2"), "@GENERIC_Gray_D93_g22", 9300.0, 2.2),
        PDFColorProfileIdentifier::createGray(tr("Gray D65, γ = 1.0 (linear)"), "@GENERIC_Gray_D65_g10", 6500.0, 1.0),
        PDFColorProfileIdentifier::createGray(tr("Gray D50, γ = 1.0 (linear)"), "@GENERIC_Gray_D50_g10", 5000.0, 1.0),
        PDFColorProfileIdentifier::createGray(tr("Gray D93, γ = 1.0 (linear)"), "@GENERIC_Gray_D93_g10", 9300.0, 1.0)
    };

    PDFColorProfileIdentifiers externalGrayProfiles = getFilteredExternalProfiles(PDFColorProfileIdentifier::Type::FileGray);
    result.insert(result.end(), std::make_move_iterator(externalGrayProfiles.begin()), std::make_move_iterator(externalGrayProfiles.end()));
    PDFColorProfileIdentifiers outputIntentRGBProfiles = getFilteredOutputIntentProfiles(PDFColorProfileIdentifier::Type::MemoryGray);
    result.insert(result.end(), std::make_move_iterator(outputIntentRGBProfiles.begin()), std::make_move_iterator(outputIntentRGBProfiles.end()));
    return result;
}

PDFColorProfileIdentifiers PDFCMSManager::getRGBProfilesImpl() const
{
    // Jakub Melka: We create RGB profiles for common standards and also for
    // default standard sRGB. See https://en.wikipedia.org/wiki/Color_spaces_with_RGB_primaries.
    PDFColorProfileIdentifiers result =
    {
        PDFColorProfileIdentifier::createSRGB(),
        PDFColorProfileIdentifier::createRGB(tr("HDTV (ITU-R BT.709)"), "@GENERIC_RGB_HDTV", 6500, QPointF(0.64, 0.33), QPointF(0.30, 0.60), QPointF(0.15, 0.06), 20.0 / 9.0),
        PDFColorProfileIdentifier::createRGB(tr("Adobe RGB 1998"), "@GENERIC_RGB_Adobe1998", 6500, QPointF(0.64, 0.33), QPointF(0.30, 0.60), QPointF(0.15, 0.06), 563.0 / 256.0),
        PDFColorProfileIdentifier::createRGB(tr("PAL / SECAM"), "@GENERIC_RGB_PalSecam", 6500, QPointF(0.64, 0.33), QPointF(0.29, 0.60), QPointF(0.15, 0.06), 14.0 / 5.0),
        PDFColorProfileIdentifier::createRGB(tr("NTSC"), "@GENERIC_RGB_NTSC", 6500, QPointF(0.64, 0.34), QPointF(0.31, 0.595), QPointF(0.155, 0.07), 20.0 / 9.0),
        PDFColorProfileIdentifier::createRGB(tr("Adobe Wide Gamut RGB"), "@GENERIC_RGB_AdobeWideGamut", 5000, QPointF(0.735, 0.265), QPointF(0.115, 0.826), QPointF(0.157, 0.018), 563.0 / 256.0),
        PDFColorProfileIdentifier::createRGB(tr("ProPhoto RGB"), "@GENERIC_RGB_ProPhoto", 5000, QPointF(0.7347, 0.2653), QPointF(0.1596, 0.8404), QPointF(0.0366, 0.0001), 9.0 / 5.0)
    };

    PDFColorProfileIdentifiers externalRGBProfiles = getFilteredExternalProfiles(PDFColorProfileIdentifier::Type::FileRGB);
    result.insert(result.end(), externalRGBProfiles.begin(), externalRGBProfiles.end());
    PDFColorProfileIdentifiers outputIntentRGBProfiles = getFilteredOutputIntentProfiles(PDFColorProfileIdentifier::Type::MemoryRGB);
    result.insert(result.end(), std::make_move_iterator(outputIntentRGBProfiles.begin()), std::make_move_iterator(outputIntentRGBProfiles.end()));
    return result;
}

PDFColorProfileIdentifiers PDFCMSManager::getCMYKProfilesImpl() const
{
    PDFColorProfileIdentifiers result;

    PDFColorProfileIdentifiers externalCMYKProfiles = getFilteredExternalProfiles(PDFColorProfileIdentifier::Type::FileCMYK);
    result.insert(result.end(), externalCMYKProfiles.begin(), externalCMYKProfiles.end());
    PDFColorProfileIdentifiers outputIntentCMYKProfiles = getFilteredOutputIntentProfiles(PDFColorProfileIdentifier::Type::MemoryCMYK);
    result.insert(result.end(), std::make_move_iterator(outputIntentCMYKProfiles.begin()), std::make_move_iterator(outputIntentCMYKProfiles.end()));

    return result;
}

PDFColorProfileIdentifiers PDFCMSManager::readExternalColorProfiles(const QStringList& filePaths) const
{
    PDFColorProfileIdentifiers result;

    QDir applicationDirectory(QCoreApplication::applicationDirPath());
    for (const QString& absoluteFilePath : filePaths)
    {
        QString filePath = QDir::cleanPath(applicationDirectory.relativeFilePath(absoluteFilePath));

        // Try to read the profile from the file. If it fails, then do nothing. The identifier is
        // relative to the folder of the application, not to the current folder of the process.
        QFile file(absoluteFilePath);
        if (file.open(QFile::ReadOnly))
        {
            QByteArray content = file.readAll();
            file.close();

            cmsHPROFILE profile = cmsOpenProfileFromMem(content.data(), content.size());
            if (profile)
            {
                PDFColorProfileIdentifier::Type csiType = PDFColorProfileIdentifier::Type::Invalid;
                const cmsColorSpaceSignature colorSpace = cmsGetColorSpace(profile);
                switch (colorSpace)
                {
                    case cmsSigGrayData:
                        csiType = PDFColorProfileIdentifier::Type::FileGray;
                        break;

                    case cmsSigRgbData:
                        csiType = PDFColorProfileIdentifier::Type::FileRGB;
                        break;

                    case cmsSigCmykData:
                        csiType = PDFColorProfileIdentifier::Type::FileCMYK;
                        break;

                    default:
                        break;
                }

                QString description = getInfoFromProfile(profile, cmsInfoDescription);
                cmsCloseProfile(profile);

                // If we have a valid profile, then add it
                if (csiType != PDFColorProfileIdentifier::Type::Invalid)
                {
                    result.emplace_back(PDFColorProfileIdentifier::createFile(csiType, qMove(description), filePath));
                }
            }
        }
    }

    return result;
}

PDFCMSManager::ProfilePlatform PDFCMSManager::getCurrentProfilePlatform()
{
#if defined(Q_OS_WIN)
    return ProfilePlatform::Windows;
#elif defined(Q_OS_MACOS)
    return ProfilePlatform::MacOS;
#elif defined(Q_OS_UNIX)
    return ProfilePlatform::Linux;
#else
    static_assert(false, "Implement this for another OS!");
#endif
}

QStringList PDFCMSManager::getSystemProfileDirectories(ProfilePlatform platform, const QString& homeDirectory, const QString& dataHome, const QString& dataDirectories)
{
    // A pure function of its arguments: the paths of Linux and macOS are absolute when they start with '/'
    // (so a test on Windows checks them too); a duplicate keeps its first place
    QStringList directories;
    auto addDirectory = [&directories](const QString& path)
    {
        const QString cleanPath = QDir::cleanPath(path);
        if (!directories.contains(cleanPath))
        {
            directories << cleanPath;
        }
    };
    auto isAbsolute = [](const QString& path) { return path.startsWith(QLatin1Char('/')); };

    const QString home = isAbsolute(homeDirectory) ? QDir::cleanPath(homeDirectory) : QString();
    switch (platform)
    {
        case ProfilePlatform::Windows:
            // The color system of Windows lists its profiles (getInstalledWindowsColorProfiles)
            break;

        case ProfilePlatform::Linux:
        {
            // ICC Profiles in X and colord: the folder of the system; XDG Base Directory specification: the
            // folder of the data of the user ($XDG_DATA_HOME, default ~/.local/share; a relative value is
            // invalid and ignored) and the folders of the data of the system ($XDG_DATA_DIRS, default
            // /usr/local/share:/usr/share; a relative entry is ignored); the legacy folder of the user
            addDirectory(QStringLiteral("/usr/share/color/icc"));

            QString userData = isAbsolute(dataHome) ? dataHome : QString();
            if (userData.isEmpty() && !home.isEmpty())
            {
                userData = home + QStringLiteral("/.local/share");
            }
            if (!userData.isEmpty())
            {
                addDirectory(userData + QStringLiteral("/icc"));
            }

            QStringList systemData = dataDirectories.split(QLatin1Char(':'), Qt::SkipEmptyParts);
            if (systemData.isEmpty())
            {
                systemData = QStringList({ QStringLiteral("/usr/local/share"), QStringLiteral("/usr/share") });
            }
            for (const QString& data : systemData)
            {
                if (isAbsolute(data))
                {
                    addDirectory(data + QStringLiteral("/color/icc"));
                }
            }

            if (!home.isEmpty())
            {
                addDirectory(home + QStringLiteral("/.color/icc"));
            }
            addDirectory(QStringLiteral("/var/lib/colord/icc"));
            break;
        }

        case ProfilePlatform::MacOS:
        {
            // The folders of ColorSync: of the user, of the computer, of the system, of the network
            if (!home.isEmpty())
            {
                addDirectory(home + QStringLiteral("/Library/ColorSync/Profiles"));
            }
            addDirectory(QStringLiteral("/Library/ColorSync/Profiles"));
            addDirectory(QStringLiteral("/System/Library/ColorSync/Profiles"));
            addDirectory(QStringLiteral("/Network/Library/ColorSync/Profiles"));
            break;
        }
    }

    return directories;
}

QStringList PDFCMSManager::getSystemProfileDirectories()
{
    return getSystemProfileDirectories(getCurrentProfilePlatform(), QDir::homePath(), qEnvironmentVariable("XDG_DATA_HOME"), qEnvironmentVariable("XDG_DATA_DIRS"));
}

QStringList PDFCMSManager::findProfileFiles(const QStringList& directories, const QStringList& nameFilters, int maximumDepth, int maximumFiles)
{
    QStringList files;
    QSet<QString> visitedDirectories;
    QSet<QString> visitedFiles;

    // Breadth first and iterative (a deep tree never deepens the stack); the queue holds at most the folders,
    // which may still be read
    std::deque<std::pair<QString, int>> queue;
    for (const QString& directory : directories)
    {
        if (!directory.isEmpty() && queue.size() < size_t(MAXIMUM_PROFILE_DIRECTORIES))
        {
            queue.emplace_back(QDir(directory).absolutePath(), 0);
        }
    }

    int readDirectories = 0;
    while (!queue.empty() && files.size() < maximumFiles && readDirectories < MAXIMUM_PROFILE_DIRECTORIES)
    {
        const auto [path, depth] = queue.front();
        queue.pop_front();

        // One visited set of the canonical paths for the whole walk: a cycle of symbolic links, a folder
        // given twice or reached by two paths is read once
        const QFileInfo info(path);
        const QString canonicalPath = info.isDir() ? info.canonicalFilePath() : QString();
        if (canonicalPath.isEmpty() || visitedDirectories.contains(canonicalPath))
        {
            continue;
        }
        visitedDirectories.insert(canonicalPath);
        ++readDirectories;

        const QDir directory(path);
        for (const QString& fileName : directory.entryList(nameFilters, QDir::Files | QDir::Readable | QDir::NoDotAndDotDot, QDir::Name))
        {
            const QString filePath = directory.absoluteFilePath(fileName);
            const QString canonicalFilePath = QFileInfo(filePath).canonicalFilePath();
            if (canonicalFilePath.isEmpty() || visitedFiles.contains(canonicalFilePath))
            {
                continue;
            }
            visitedFiles.insert(canonicalFilePath);
            files << filePath;

            if (files.size() >= maximumFiles)
            {
                break;
            }
        }

        if (depth < maximumDepth)
        {
            for (const QString& subdirectory : directory.entryList(QDir::Dirs | QDir::Readable | QDir::NoDotAndDotDot, QDir::Name))
            {
                if (readDirectories + int(queue.size()) >= MAXIMUM_PROFILE_DIRECTORIES)
                {
                    break;
                }
                queue.emplace_back(directory.absoluteFilePath(subdirectory), depth + 1);
            }
        }
    }

    return files;
}

/// Cache of the external profiles of the process (PDFCMSManager::setExternalProfilesCacheEnabled)
class PDFCMSExternalProfilesCache
{
public:
    /// Largest number of the profile directories kept
    static constexpr size_t MAXIMUM_DIRECTORIES = 8;

    static PDFCMSExternalProfilesCache& getInstance()
    {
        static PDFCMSExternalProfilesCache cache;
        return cache;
    }

    std::atomic_bool isEnabled = false;
    QMutex mutex;
    std::map<QString, PDFColorProfileIdentifiers> profiles;
};

void PDFCMSManager::setExternalProfilesCacheEnabled(bool enabled)
{
    PDFCMSExternalProfilesCache& cache = PDFCMSExternalProfilesCache::getInstance();
    cache.isEnabled = enabled;
    if (!enabled)
    {
        clearExternalProfilesCache();
    }
}

bool PDFCMSManager::isExternalProfilesCacheEnabled()
{
    return PDFCMSExternalProfilesCache::getInstance().isEnabled;
}

void PDFCMSManager::clearExternalProfilesCache()
{
    PDFCMSExternalProfilesCache& cache = PDFCMSExternalProfilesCache::getInstance();
    QMutexLocker locker(&cache.mutex);
    cache.profiles.clear();
}

PDFColorProfileIdentifiers PDFCMSManager::getExternalProfilesImpl() const
{
    PDFCMSExternalProfilesCache& cache = PDFCMSExternalProfilesCache::getInstance();
    if (!cache.isEnabled)
    {
        return listExternalProfiles();
    }

    // The profiles are listed once (also by the managers of other threads, which
    // wait for the list); the lock of a manager is never taken under this lock.
    // The key is every folder, which the list reads: the folder of the settings and
    // the folders of the system (they depend on the home folder and the environment)
    QMutexLocker locker(&cache.mutex);
    const QString key = QStringList(QStringList({ m_settings.profileDirectory }) + getSystemProfileDirectories()).join(QChar(0));
    auto it = cache.profiles.find(key);
    if (it != cache.profiles.end())
    {
        return it->second;
    }

    if (cache.profiles.size() >= PDFCMSExternalProfilesCache::MAXIMUM_DIRECTORIES)
    {
        cache.profiles.clear();
    }

    PDFColorProfileIdentifiers result = listExternalProfiles();
    cache.profiles[key] = result;
    return result;
}

PDFColorProfileIdentifiers PDFCMSManager::listExternalProfiles() const
{
    PDFColorProfileIdentifiers result;

#if defined(Q_OS_WIN)
    PDFColorProfileIdentifiers windowsProfiles = getInstalledWindowsColorProfiles();
    result.insert(result.end(), std::make_move_iterator(windowsProfiles.begin()), std::make_move_iterator(windowsProfiles.end()));
#endif

    // The folder of the settings: its own files *.icc (Settings › Color management checks its limits), then the
    // folders of the system with their subfolders (Linux, macOS; owner 18. 11. 2026) - a file reached by both
    // is read once
    QStringList files = findProfileFiles(QStringList({ m_settings.profileDirectory }), QStringList({ QStringLiteral("*.icc") }), 0, MAXIMUM_PROFILE_FILES);
    QSet<QString> canonicalFiles;
    for (const QString& file : files)
    {
        canonicalFiles.insert(QFileInfo(file).canonicalFilePath());
    }

    const QStringList systemFiles = findProfileFiles(getSystemProfileDirectories(), QStringList({ QStringLiteral("*.icc"), QStringLiteral("*.icm") }),
                                                     MAXIMUM_PROFILE_DIRECTORY_DEPTH, MAXIMUM_PROFILE_FILES - int(files.size()));
    for (const QString& file : systemFiles)
    {
        if (!canonicalFiles.contains(QFileInfo(file).canonicalFilePath()))
        {
            files << file;
        }
    }

    PDFColorProfileIdentifiers externalProfiles = readExternalColorProfiles(files);
    result.insert(result.end(), std::make_move_iterator(externalProfiles.begin()), std::make_move_iterator(externalProfiles.end()));
    return result;
}

PDFColorProfileIdentifiers PDFCMSManager::getFilteredExternalProfiles(PDFColorProfileIdentifier::Type type) const
{
    PDFColorProfileIdentifiers result;
    const PDFColorProfileIdentifiers& externalProfiles = getExternalProfiles();
    auto isMatchingProfileType = [type](const PDFColorProfileIdentifier& identifier)
    {
        if (identifier.type == type)
        {
            return true;
        }

        switch (type)
        {
            case PDFColorProfileIdentifier::Type::FileGray:
                return identifier.type == PDFColorProfileIdentifier::Type::WindowsSystemGray;

            case PDFColorProfileIdentifier::Type::FileRGB:
                return identifier.type == PDFColorProfileIdentifier::Type::WindowsSystemRGB;

            case PDFColorProfileIdentifier::Type::FileCMYK:
                return identifier.type == PDFColorProfileIdentifier::Type::WindowsSystemCMYK;

            default:
                break;
        }

        return false;
    };
    std::copy_if(externalProfiles.cbegin(), externalProfiles.cend(), std::back_inserter(result), isMatchingProfileType);
    return result;
}

PDFColorProfileIdentifiers PDFCMSManager::getFilteredOutputIntentProfiles(PDFColorProfileIdentifier::Type type) const
{
    PDFColorProfileIdentifiers result;
    std::copy_if(m_outputIntentProfiles.cbegin(), m_outputIntentProfiles.cend(), std::back_inserter(result), [type](const PDFColorProfileIdentifier& identifier) { return identifier.type == type; });
    return result;
}

PDFColorProfileIdentifier PDFColorProfileIdentifier::createGray(QString name, QString id, PDFReal temperature, PDFReal gamma)
{
    PDFColorProfileIdentifier result;
    result.type = Type::Gray;
    result.name = qMove(name);
    result.id = qMove(id);
    result.temperature = temperature;
    result.gamma = gamma;
    return result;
}

PDFColorProfileIdentifier PDFColorProfileIdentifier::createSRGB()
{
    PDFColorProfileIdentifier result;
    result.type = Type::sRGB;
    result.name = PDFCMSManager::tr("sRGB");
    result.id = "@GENERIC_sRGB";
    return result;
}

PDFColorProfileIdentifier PDFColorProfileIdentifier::createRGB(QString name, QString id, PDFReal temperature, QPointF primaryR, QPointF primaryG, QPointF primaryB, PDFReal gamma)
{
    PDFColorProfileIdentifier result;
    result.type = Type::RGB;
    result.name = qMove(name);
    result.id = qMove(id);
    result.temperature = temperature;
    result.primaryR = primaryR;
    result.primaryG = primaryG;
    result.primaryB = primaryB;
    result.gamma = gamma;
    return result;
}

PDFColorProfileIdentifier PDFColorProfileIdentifier::createFile(Type type, QString name, QString id)
{
    PDFColorProfileIdentifier result;
    result.type = type;
    result.name = qMove(name);
    result.id = qMove(id);
    return result;
}

PDFColorProfileIdentifier PDFColorProfileIdentifier::createWindowsSystem(Type type, QString name, QString id)
{
    PDFColorProfileIdentifier result;
    result.type = type;
    result.name = qMove(name);
    result.id = qMove(id);
    return result;
}

PDFColorProfileIdentifier PDFColorProfileIdentifier::createOutputIntent(PDFColorProfileIdentifier::Type type, QString name, QString id, QByteArray profileData)
{
    PDFColorProfileIdentifier result;
    result.type = type;
    result.name = qMove(name);
    result.id = qMove(id);
    result.profileMemoryData = qMove(profileData);
    result.isOutputIntentProfile = true;
    return result;
}

PDFColor3 PDFCMS::getDefaultXYZWhitepoint()
{
    const cmsCIEXYZ* whitePoint = cmsD50_XYZ();
    return PDFColor3{ PDFColorComponent(whitePoint->X), PDFColorComponent(whitePoint->Y), PDFColorComponent(whitePoint->Z) };
}

PDFColorComponentMatrix_3x3 PDFChromaticAdaptationXYZ::createWhitepointChromaticAdaptation(const PDFColor3& targetWhitePoint,
                                                                                           const PDFColor3& sourceWhitePoint,
                                                                                           PDFCMSSettings::ColorAdaptationXYZ method)
{
    PDFColorComponentMatrix_3x3 matrix;
    matrix.makeIdentity();

    switch (method)
    {
        case pdf::PDFCMSSettings::ColorAdaptationXYZ::None:
            // No scaling performed, just return identity matrix
            break;

        case pdf::PDFCMSSettings::ColorAdaptationXYZ::XYZScaling:
            matrix.makeDiagonal(std::array{ targetWhitePoint[0] / sourceWhitePoint[0],
                                  targetWhitePoint[1] / sourceWhitePoint[1],
                                  targetWhitePoint[2] / sourceWhitePoint[2]
                                });
            break;

        case pdf::PDFCMSSettings::ColorAdaptationXYZ::CAT97:
        {
            // CAT97 matrix, as defined in https://en.wikipedia.org/wiki/LMS_color_space
            constexpr PDFColorComponentMatrix_3x3 cat97Matrix(
                         0.8562f,  0.3372f, -0.1934f,
                        -0.8360f,  1.8327f,  0.0033f,
                         0.0357f, -0.0469f,  1.0112f);

            // Inverse of CAT97 matrix (using wxMaxima to compute it)
            constexpr PDFColorComponentMatrix_3x3 inverseCat97Matrix(
                         0.9873999149199271f,   -0.1768250198556842f,   0.1894251049357571f,
                         0.4504351090445315f,    0.464932897752711f,    0.08463199320275755f,
                        -0.01396832510725165f,   0.027806572501434f,    0.9861617526058175f);

            PDFColor3 adaptedTargetWhitePoint = cat97Matrix * targetWhitePoint;
            PDFColor3 adaptedSourceWhitePoint = cat97Matrix * sourceWhitePoint;
            PDFColor3 gain = {
                adaptedTargetWhitePoint[0] / adaptedSourceWhitePoint[0],
                adaptedTargetWhitePoint[1] / adaptedSourceWhitePoint[1],
                adaptedTargetWhitePoint[2] / adaptedSourceWhitePoint[2]
            };

            PDFColorComponentMatrix_3x3 gainMatrix;
            gainMatrix.makeDiagonal(gain);

            matrix = inverseCat97Matrix * gainMatrix * cat97Matrix;
            break;
        }

        case pdf::PDFCMSSettings::ColorAdaptationXYZ::CAT02:
        {
            // CAT02 matrix, as defined in https://en.wikipedia.org/wiki/LMS_color_space
            constexpr PDFColorComponentMatrix_3x3 cat02Matrix(
                         0.7328f,  0.4296f, -0.1624f,
                        -0.7036f,  1.6975f,  0.0061f,
                         0.0030f,  0.0136f,  0.9834f);

            // Inverse of CAT02 matrix (using wxMaxima to compute it)
            constexpr PDFColorComponentMatrix_3x3 inverseCat02Matrix(
                        1.096123820835514f,     -0.2788690002182872f,   0.182745179382773f,
                        0.4543690419753592f,     0.4735331543074117f,   0.0720978037172291f,
                       -0.009627608738429352f,  -0.005698031216113419f, 1.015325639954543f);

            PDFColor3 adaptedTargetWhitePoint = cat02Matrix * targetWhitePoint;
            PDFColor3 adaptedSourceWhitePoint = cat02Matrix * sourceWhitePoint;
            PDFColor3 gain = {
                adaptedTargetWhitePoint[0] / adaptedSourceWhitePoint[0],
                adaptedTargetWhitePoint[1] / adaptedSourceWhitePoint[1],
                adaptedTargetWhitePoint[2] / adaptedSourceWhitePoint[2]
            };

            PDFColorComponentMatrix_3x3 gainMatrix;
            gainMatrix.makeDiagonal(gain);

            matrix = inverseCat02Matrix * gainMatrix * cat02Matrix;
            break;
        }

        case pdf::PDFCMSSettings::ColorAdaptationXYZ::Bradford:
        {
            // Bradford matrix, as defined in https://en.wikipedia.org/wiki/LMS_color_space
            constexpr PDFColorComponentMatrix_3x3 bradfordMatrix(
                 0.8951f,  0.2264f, -0.1614f,
                -0.7502f,  1.7135f,  0.0367f,
                 0.0389f, -0.0685f,  1.0296f);

            // Inverse of bradford matrix (using wxMaxima to compute it)
            constexpr PDFColorComponentMatrix_3x3 inverseBradfordMatrix(
                    1.004360519274085f,     -0.1262294327613208f,   0.1619428982062721f,
                    0.4399123264001572f,     0.527481594455384f,    0.05015858096782513f,
                   -0.008678739162151443f,   0.03986287311053728f,  0.9684695843590444f);

            PDFColor3 adaptedTargetWhitePoint = bradfordMatrix * targetWhitePoint;
            PDFColor3 adaptedSourceWhitePoint = bradfordMatrix * sourceWhitePoint;
            PDFColor3 gain = {
                adaptedTargetWhitePoint[0] / adaptedSourceWhitePoint[0],
                adaptedTargetWhitePoint[1] / adaptedSourceWhitePoint[1],
                adaptedTargetWhitePoint[2] / adaptedSourceWhitePoint[2]
            };

            PDFColorComponentMatrix_3x3 gainMatrix;
            gainMatrix.makeDiagonal(gain);

            matrix = inverseBradfordMatrix * gainMatrix * bradfordMatrix;
            break;
        }

        default:
            Q_ASSERT(false);
            break;
    }

    return matrix;
}

}   // namespace pdf

#include "moc_pdfcms.cpp"
