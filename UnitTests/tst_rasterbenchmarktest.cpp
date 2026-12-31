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


// The benchmark of the page rendering (roadmap/transparency-renderer-speed.md, chapter 7, "Benchmark"). It uses only the
// public interface of the library. Without RasterBenchmarkTileRenderer, the source measures also the version before the new
// transparency renderer. It measures only with
//
//     PDF4QT_RASTER_BENCHMARK=<file.csv>               the result, one line for each page, size, renderer and threads
//
// (in Release, on a machine that does nothing else); optionally
//
//     PDF4QT_RENDERING_CORPUS=<folder>                 also the first pages of the PDF files of the folder (only the time)
//     PDF4QT_RASTER_BENCHMARK_COMPARE=<older.csv>      prints the ratio to an older result
//     PDF4QT_RASTER_BENCHMARK_FILTER=<regex>           only the matching "<page>/<renderer>"
//     PDF4QT_RASTER_BENCHMARK_REPETITIONS=<n>          drawings of one line (5)
//     PDF4QT_RASTER_BENCHMARK_LIMIT=<seconds>          time limit of one line (2); a drawing over it is canceled and not
//                                                      tried for a larger picture. The old renderer needs about 60.
//     PDF4QT_RASTER_BENCHMARK_MEMORY=<GiB>             a drawing that would need more is not started (8)
//
// The other functions check the benchmark itself; they are what ctest runs.
//
// How to add a renderer: derive from RasterBenchmarkRenderer and add it to RasterBenchmarkHelper::createRenderers.

#include <QtTest>

#include "rastertestpages.h"

#include "pdfcatalog.h"
#include "pdfcms.h"
#include "pdfcolorspaces.h"
#include "pdfconstants.h"
#include "pdfdocument.h"
#include "pdfdocumentreader.h"
#include "pdfexecutionpolicy.h"
#include "pdffont.h"
#include "pdfmeshqualitysettings.h"
#include "pdfoperationcontrol.h"
#include "pdfoptionalcontent.h"
#include "pdfpage.h"
#include "pdfpainter.h"
#include "pdfrasterdrawlist.h"
#include "pdfrasterscenerecorder.h"
#include "pdfrastersink.h"
#include "pdfrastersources.h"
#include "pdfrenderer.h"
#include "pdftilerenderer.h"
#include "pdftransparencyrenderer.h"

#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QImage>
#include <QMap>
#include <QPainter>
#include <QRegularExpression>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <functional>
#include <memory>
#include <optional>
#include <thread>

#if defined(__GLIBC__)
#include <malloc.h>
#endif

#ifdef Q_OS_WIN
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#include <Psapi.h>
#endif

using namespace pdftest;

/// Cancels a drawing after a time limit
class RasterBenchmarkControl : public pdf::PDFOperationControl
{
public:
    explicit RasterBenchmarkControl(qint64 limitMilliseconds) : m_limit(limitMilliseconds) { m_timer.start(); }

    /// Asked by the drawing; from the first answer "yes" the drawing is not complete
    virtual bool isOperationCanceled() const override
    {
        if (!m_isCanceled && isLimitExceeded())
        {
            m_isCanceled = true;
        }
        return m_isCanceled;
    }

    /// Was the drawing told to end? A drawing that never asked after the limit is complete, only slow.
    bool wasCanceled() const { return m_isCanceled; }

    bool isLimitExceeded() const { return m_timer.elapsed() >= m_limit; }

private:
    QElapsedTimer m_timer;
    qint64 m_limit = 0;
    mutable std::atomic_bool m_isCanceled = false;
};

/// Measures the peak of the memory of the process above the memory at the beginning. The operating system has only a peak
/// of the whole life of the process, so the memory is read repeatedly in a thread.
class RasterBenchmarkMemory
{
public:
    RasterBenchmarkMemory() :
        m_begin(getMemoryAtBegin()),
        m_peak(m_begin),
        m_thread([this]() { run(); })
    {

    }

    ~RasterBenchmarkMemory() { stop(); }

    RasterBenchmarkMemory(const RasterBenchmarkMemory&) = delete;
    RasterBenchmarkMemory& operator=(const RasterBenchmarkMemory&) = delete;

    /// Ends the measurement, returns the peak in bytes
    qint64 stop()
    {
        if (m_thread.joinable())
        {
            m_isStopped = true;
            m_thread.join();
        }
        return m_peak - m_begin;
    }

    /// The memory allocated by the process; 0, if it is not known on this system
    static qint64 getUsedMemory()
    {
#if defined(Q_OS_WIN)
        PROCESS_MEMORY_COUNTERS_EX counters = { };
        counters.cb = sizeof(counters);
        if (GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&counters), sizeof(counters)))
        {
            return qint64(counters.PrivateUsage);
        }
#elif defined(Q_OS_LINUX)
        // Pages: the whole size, the resident part, ...; the resident part does not contain memory that was only reserved
        QFile file("/proc/self/statm");
        if (file.open(QFile::ReadOnly))
        {
            const QByteArrayList values = file.readAll().split(' ');
            return values.size() > 1 ? values[1].toLongLong() * 4096 : 0;
        }
#endif
        return 0;
    }

private:
    /// The allocator of glibc keeps released memory, and a new block taken from it does not make the process larger. So the
    /// free memory is returned to the system first, otherwise the peak would depend on what was drawn before.
    static qint64 getMemoryAtBegin()
    {
#if defined(__GLIBC__)
        malloc_trim(0);
#endif
        return getUsedMemory();
    }

    void run()
    {
        while (!m_isStopped)
        {
            m_peak = std::max(m_peak.load(), getUsedMemory());
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    }

    qint64 m_begin = 0;
    std::atomic<qint64> m_peak = 0;
    std::atomic_bool m_isStopped = false;
    std::thread m_thread;
};

/// A document with the caches that its drawing needs
class RasterBenchmarkDocument
{
public:
    explicit RasterBenchmarkDocument(pdf::PDFDocument document) :
        document(std::move(document)),
        activity(&this->document, pdf::OCUsage::View, nullptr),
        fontCache(pdf::DEFAULT_FONT_CACHE_LIMIT, pdf::DEFAULT_REALIZED_FONT_CACHE_LIMIT),
        cms(RasterTestDrawer::createColorManagement(this->document, RasterTestDrawOptions::ColorManagement::LittleCms)),
        inkMapper(nullptr, &this->document)
    {
        const pdf::PDFModifiedDocument modifiedDocument(&this->document, &activity);
        fontCache.setDocument(modifiedDocument);
        iccProfileCache.setDocument(modifiedDocument);
        inkMapper.createSpotColors(true);
    }

    const pdf::PDFPage* getPage(int index) const { return document.getCatalog()->getPage(size_t(index)); }

    /// The size of the picture of the page with the height
    QSize getImageSize(int pageIndex, int height) const
    {
        const QSizeF size = getPage(pageIndex)->getRotatedMediaBox().size();
        return QSize(std::max(1, int(size.width() * height / std::max(1.0, size.height()))), height);
    }

    pdf::PDFDocument document;
    pdf::PDFOptionalContentActivity activity;
    pdf::PDFFontCache fontCache;
    pdf::PDFICCProfileCache iccProfileCache;
    pdf::PDFCMSPointer cms;
    pdf::PDFInkMapper inkMapper;
};

/// One way of drawing
class RasterBenchmarkRenderer
{
public:
    RasterBenchmarkRenderer() = default;
    virtual ~RasterBenchmarkRenderer() = default;
    RasterBenchmarkRenderer(const RasterBenchmarkRenderer&) = delete;
    RasterBenchmarkRenderer& operator=(const RasterBenchmarkRenderer&) = delete;

    virtual QString getName() const = 0;

    /// Has the number of threads an influence?
    virtual bool isParallel() const = 0;

    /// The memory of one drawing in bytes, if it is known to be large
    virtual qint64 getMemoryEstimate(const RasterBenchmarkDocument& document, int groupDepth, QSize size) const
    {
        Q_UNUSED(document);
        Q_UNUSED(groupDepth);
        Q_UNUSED(size);
        return 0;
    }

    /// What is done once for a page, independently of the size (the compilation); measured separately. Returns false for
    /// a rendering error.
    virtual bool prepare(const RasterBenchmarkDocument& document, int pageIndex, const pdf::PDFOperationControl* control)
    {
        Q_UNUSED(document);
        Q_UNUSED(pageIndex);
        Q_UNUSED(control);
        return true;
    }

    /// Draws the page, returns false for a rendering error (then something of the page can be missing) or no picture
    virtual bool draw(const RasterBenchmarkDocument& document, int pageIndex, QSize size, bool isMultithreaded, const pdf::PDFOperationControl* control) = 0;

protected:
    /// Warnings do not matter: a warning says that the document is not right, not that something is not drawn
    static bool isWithoutError(const QList<pdf::PDFRenderError>& errors)
    {
        return std::none_of(errors.cbegin(), errors.cend(), [](const pdf::PDFRenderError& error) { return error.type == pdf::RenderErrorType::Error; });
    }
};

/// The normal view: QPainter directly, or a compiled page by QPainter or Blend2D
class RasterBenchmarkNormalRenderer : public RasterBenchmarkRenderer
{
public:
    enum class Way
    {
        PainterDirect,
        PainterCompiled,
        Blend2DCompiled
    };

    explicit RasterBenchmarkNormalRenderer(Way way) : m_way(way) { }

    virtual QString getName() const override
    {
        return m_way == Way::PainterDirect ? "QPainter direct" : m_way == Way::PainterCompiled ? "QPainter compiled" : "Blend2D compiled";
    }

    virtual bool isParallel() const override { return m_way == Way::Blend2DCompiled; }

    virtual bool prepare(const RasterBenchmarkDocument& document, int pageIndex, const pdf::PDFOperationControl* control) override
    {
        m_compiledPage = pdf::PDFPrecompiledPage();
        if (m_way != Way::PainterDirect)
        {
            createRenderer(document, control).compile(&m_compiledPage, size_t(pageIndex));
        }
        return isWithoutError(m_compiledPage.getErrors());
    }

    virtual bool draw(const RasterBenchmarkDocument& document, int pageIndex, QSize size, bool isMultithreaded, const pdf::PDFOperationControl* control) override
    {
        if (m_way == Way::PainterDirect)
        {
            QImage image(size, QImage::Format_ARGB32_Premultiplied);
            image.fill(Qt::white);
            QPainter painter(&image);
            const QList<pdf::PDFRenderError> errors = createRenderer(document, control).render(&painter, QRectF(QPointF(0, 0), QSizeF(size)), size_t(pageIndex));
            return !image.isNull() && isWithoutError(errors);
        }

        pdf::PDFRasterizer rasterizer(nullptr);
        rasterizer.reset(m_way == Way::PainterCompiled ? pdf::RendererEngine::QPainter : isMultithreaded ? pdf::RendererEngine::Blend2D_MultiThread : pdf::RendererEngine::Blend2D_SingleThread);
        return !rasterizer.render(pageIndex, document.getPage(pageIndex), &m_compiledPage, size, getFeatures(), nullptr, document.cms.data(), pdf::PageRotation::None).isNull();
    }

private:
    static pdf::PDFRenderer::Features getFeatures() { return pdf::PDFRenderer::Antialiasing | pdf::PDFRenderer::TextAntialiasing | pdf::PDFRenderer::ClipToCropBox; }

    static pdf::PDFRenderer createRenderer(const RasterBenchmarkDocument& document, const pdf::PDFOperationControl* control)
    {
        pdf::PDFRenderer renderer(&document.document, &document.fontCache, &document.iccProfileCache, document.cms.data(), &document.activity, getFeatures(), pdf::PDFMeshQualitySettings());
        renderer.setOperationControl(control);
        return renderer;
    }

    Way m_way;
    pdf::PDFPrecompiledPage m_compiledPage;
};

/// PDFTransparencyRenderer in the settings of Output Preview: the process space DeviceCMYK with all spot inks
class RasterBenchmarkTransparencyRenderer : public RasterBenchmarkRenderer
{
public:
    virtual QString getName() const override { return "PDFTransparencyRenderer"; }
    virtual bool isParallel() const override { return true; }

    virtual qint64 getMemoryEstimate(const RasterBenchmarkDocument& document, int groupDepth, QSize size) const override
    {
        // About three bitmaps of floats of the whole page for each level of the groups: the process components, the spot
        // inks, the shape and the opacity
        const qint64 channels = 6 + qint64(document.inkMapper.getActiveSpotColorCount());
        return qint64(size.width()) * size.height() * channels * qint64(sizeof(float)) * 3 * (groupDepth + 1);
    }

    virtual bool draw(const RasterBenchmarkDocument& document, int pageIndex, QSize size, bool isMultithreaded, const pdf::PDFOperationControl* control) override
    {
        pdf::PDFTransparencyRendererSettings settings;
        settings.flags.setFlag(pdf::PDFTransparencyRendererSettings::MultithreadedPathSampler, isMultithreaded);
        settings.flags.setFlag(pdf::PDFTransparencyRendererSettings::SeparationSimulation, true);
        const pdf::PDFPage* page = document.getPage(pageIndex);
        const QTransform matrix = pdf::PDFRenderer::createPagePointToDevicePointMatrix(page, QRect(QPoint(0, 0), size));
        pdf::PDFTransparencyRenderer renderer(page, &document.document, &document.fontCache, &document.iccProfileCache, document.cms.data(), &document.activity, &document.inkMapper, settings, matrix);
        renderer.setProcessColorSpace(pdf::PDFAbstractColorSpace::createDeviceColorSpaceByName(nullptr, &document.document, &document.iccProfileCache, "DeviceCMYK"));
        renderer.setDeviceColorSpace(pdf::PDFAbstractColorSpace::createDeviceColorSpaceByName(nullptr, &document.document, &document.iccProfileCache, "DeviceRGB"));
        renderer.setOperationControl(control);
        renderer.beginPaint(size);
        const QList<pdf::PDFRenderError> errors = renderer.processContents();
        renderer.endPaint();
        return !renderer.toImage(false, true, pdf::PDFRGB{ 1.0f, 1.0f, 1.0f }).isNull() && isWithoutError(errors);
    }
};

/// The new transparency renderer, one thread: the recording of the scene is measured as the preparation, the draw list belongs to
/// the drawing, because it depends on the size. With the inks, it does the same as RasterBenchmarkTransparencyRenderer: all spot inks have
/// their planes, and the picture is made from the amounts of the inks.
class RasterBenchmarkTileRenderer : public RasterBenchmarkRenderer
{
public:
    explicit RasterBenchmarkTileRenderer(int tileSize, bool isWithInks = false) : m_tileSize(tileSize), m_isWithInks(isWithInks) { }

    virtual QString getName() const override { return QString("PDFTileRenderer %1%2").arg(m_tileSize).arg(m_isWithInks ? " with inks" : ""); }
    virtual bool isParallel() const override { return false; }

    virtual bool prepare(const RasterBenchmarkDocument& document, int pageIndex, const pdf::PDFOperationControl* control) override
    {
        QList<pdf::PDFRenderError> errors;
        m_scene = pdf::PDFRasterSceneRecorder::record(document.getPage(pageIndex), &document.document, &document.fontCache, &document.iccProfileCache, document.cms.data(), &document.activity, control, &errors);
        return m_scene && isWithoutError(errors);
    }

    virtual bool draw(const RasterBenchmarkDocument& document, int pageIndex, QSize size, bool isMultithreaded, const pdf::PDFOperationControl* control) override
    {
        Q_UNUSED(isMultithreaded);
        if (!m_scene)
        {
            return false;
        }

        pdf::PDFRasterDrawListSettings settings;
        settings.size = size;
        settings.toDevice = pdf::PDFRenderer::createPagePointToDevicePointMatrix(document.getPage(pageIndex), QRectF(QPointF(0, 0), QSizeF(size)));
        settings.tileSize = m_tileSize;
        settings.cms = document.cms;
        pdf::PDFRasterInkPicture::Settings pictureSettings;
        for (const pdf::PDFInkMapper::ColorInfo& ink : document.inkMapper.getSpotColors())
        {
            if (m_isWithInks && ink.active)
            {
                settings.inks.push_back(ink.name);
                pictureSettings.inks.push_back(pdf::PDFRasterInkPicture::Ink{ ink.name, ink.colorSpace, int(ink.colorSpaceIndex) });
            }
        }
        const pdf::PDFRasterContentFactory sourceFactory;
        settings.sourceFactory = &sourceFactory;
        const pdf::PDFRasterDrawList drawList(*m_scene, settings);
        if (m_isWithInks)
        {
            pdf::PDFRasterInkSink inkSink(drawList, pdf::PDFAbstractColorSpace::createDeviceColorSpaceByName(nullptr, &document.document, &document.iccProfileCache, "DeviceCMYK"));
            pdf::PDFTileRenderer inkRenderer(drawList, inkSink);
            const bool isDrawn = inkRenderer.draw(QRect(QPoint(0, 0), size), control);
            pdf::PDFRasterInkPicture picture(inkSink, pictureSettings);
            picture.draw();
            return isDrawn && !picture.getImage().isNull() && isWithoutError(drawList.getErrors());
        }

        pdf::PDFRasterImageSink sink(drawList, pdf::PDFRasterImageSink::Depth::Bits8, pdf::PDFRGB{ 1.0f, 1.0f, 1.0f });
        pdf::PDFTileRenderer renderer(drawList, sink);
        return renderer.draw(QRect(QPoint(0, 0), size), control) && isWithoutError(drawList.getErrors());
    }

private:
    int m_tileSize;
    bool m_isWithInks;
    pdf::PDFRasterScenePointer m_scene;
};

/// A page of the benchmark
struct RasterBenchmarkPage
{
    QString name;
    std::function<pdf::PDFDocument()> createDocument;
    int pageIndex = 0;

    /// The nesting of groups and masks, for the estimate of the memory
    int groupDepth = 1;
};

/// One line of the result
struct RasterBenchmarkResult
{
    QString page;
    int height = 0;
    QString renderer;
    QString threads;        ///< "1" or "all"
    QString status;         ///< ok, failed (a rendering error; the times are those of what was drawn), canceled (over the time limit), skipped-time (canceled already for a smaller picture), skipped-memory (over the memory limit)
    int repetitions = 0;
    double prepareTime = 0.0;
    double medianTime = 0.0;
    double minimumTime = 0.0;
    double peakMemory = 0.0;

    QString getKey() const { return QString("%1/%2/%3/%4").arg(page).arg(height).arg(renderer, threads); }

    static QByteArray getCsvHeader() { return "page,height,renderer,threads,status,repetitions,prepare_ms,draw_median_ms,draw_min_ms,peak_memory_mib\n"; }

    QByteArray toCsv() const
    {
        // The names contain neither a comma nor a quotation mark (getCsvName)
        return QString("%1,%2,%3,%4,%5,%6,%7,%8,%9,%10\n").arg(page).arg(height).arg(renderer, threads, status).arg(repetitions).arg(prepareTime, 0, 'f', 3).arg(medianTime, 0, 'f', 3)
                                                         .arg(minimumTime, 0, 'f', 3).arg(peakMemory, 0, 'f', 1).toUtf8();
    }

    static std::optional<RasterBenchmarkResult> fromCsv(const QByteArray& line)
    {
        const QStringList values = QString::fromUtf8(line).trimmed().split(',');
        if (values.size() != 10 || values[0] == "page")
        {
            return std::nullopt;
        }
        return RasterBenchmarkResult{ values[0], values[1].toInt(), values[2], values[3], values[4], values[5].toInt(), values[6].toDouble(), values[7].toDouble(), values[8].toDouble(), values[9].toDouble() };
    }

    static QString getCsvName(QString name) { return name.replace(',', '_').replace('"', '_'); }
};

/// The pages and the measurement (static members only)
class RasterBenchmarkHelper
{
public:
    RasterBenchmarkHelper() = delete;

    static std::vector<std::unique_ptr<RasterBenchmarkRenderer>> createRenderers()
    {
        std::vector<std::unique_ptr<RasterBenchmarkRenderer>> renderers;
        renderers.push_back(std::make_unique<RasterBenchmarkNormalRenderer>(RasterBenchmarkNormalRenderer::Way::PainterDirect));
        renderers.push_back(std::make_unique<RasterBenchmarkNormalRenderer>(RasterBenchmarkNormalRenderer::Way::PainterCompiled));
        renderers.push_back(std::make_unique<RasterBenchmarkNormalRenderer>(RasterBenchmarkNormalRenderer::Way::Blend2DCompiled));
        renderers.push_back(std::make_unique<RasterBenchmarkTransparencyRenderer>());
        renderers.push_back(std::make_unique<RasterBenchmarkTileRenderer>(64));
        renderers.push_back(std::make_unique<RasterBenchmarkTileRenderer>(128));
        renderers.push_back(std::make_unique<RasterBenchmarkTileRenderer>(256));
        renderers.push_back(std::make_unique<RasterBenchmarkTileRenderer>(128, true));
        return renderers;
    }

    /// \param imageDivisor Divides the sizes of the large images, for a test that only draws them
    static std::vector<RasterBenchmarkPage> createPages(int imageDivisor = 1)
    {
        std::vector<RasterBenchmarkPage> pages;
        const auto add = [&pages](QString name, int groupDepth, std::function<void(RasterTestPage&)> write)
        {
            pages.push_back(RasterBenchmarkPage{ std::move(name), [write = std::move(write)]()
            {
                RasterTestPage page(QRectF(0, 0, WIDTH, HEIGHT));
                page.setGroup("/CS /DeviceCMYK");
                write(page);
                return page.build();
            }, 0, groupDepth });
        };

        add("empty", 0, [](RasterTestPage&) { });
        add("opaque page", 1, [](RasterTestPage& page) { writeOpaquePage(page); });
        add("opaque page with a logo", 2, [](RasterTestPage& page)
        {
            // One small transparent group in the corner
            writeOpaquePage(page);
            const QByteArray state = page.addState("/BM /Multiply /ca 0.6");
            page.add(state + " gs " + page.addGroup("0 0.8 0.9 0 k 500 780 50 30 re f 0.7 0 0 0 k 520 770 40 30 re f", true, false) + " Do");
        });
        add("200 words in one text object", 1, [](RasterTestPage& page)
        {
            QByteArray content = page.addState("/ca 0.9") + " gs BT " + page.addOutlineFont() + " 6 Tf 0 0 0 1 k ";
            for (int i = 0; i < 200; ++i)
            {
                content += getWordMatrix(i) + " Tm (AAAAA) Tj ";
            }
            page.add(content + "ET");
        });
        add("200 text objects", 1, [](RasterTestPage& page)
        {
            const QByteArray font = page.addOutlineFont();
            page.add(page.addState("/ca 0.9") + " gs 0 0 0 1 k");
            for (int i = 0; i < 200; ++i)
            {
                page.add("BT " + font + " 6 Tf " + getWordMatrix(i) + " Tm (AAAAA) Tj ET");
            }
        });
        add("5000 small rectangles", 0, [](RasterTestPage& page)
        {
            page.add(page.addState("/ca 0.7 /BM /Multiply") + " gs");
            for (int i = 0; i < 5000; ++i)
            {
                page.add(RasterTestPage::numbers({ 0.1 * (i % 10), 0.1 * (i / 10 % 10), 0.5, 0.0 }) + " k " + RasterTestPage::rect(QRectF(20.0 + 5.5 * (i % 100), 40.0 + 15.0 * (i / 100), 3.0, 3.0)) + "f");
            }
        });
        add("20 rectangles over the page", 0, [](RasterTestPage& page)
        {
            page.add(page.addState("/ca 0.3 /BM /Multiply") + " gs");
            for (int i = 0; i < 20; ++i)
            {
                page.add(RasterTestPage::numbers({ 0.05 * i, 0.5, 1.0 - 0.05 * i, 0.0 }) + " k " + RasterTestPage::rect(QRectF(i, i, WIDTH - 2 * i, HEIGHT - 2 * i)) + "f");
            }
        });
        add("8 nested groups", 8, [](RasterTestPage& page)
        {
            QByteArray content = "0 1 0 0 k 100 100 10 10 re f ";
            for (int i = 0; i < 8; ++i)
            {
                content = page.addState("/ca 0.9 /BM /Multiply") + " gs " + page.addGroup(content, i % 2 == 0, i % 3 == 0) + " Do ";
            }
            page.add("0.2 0 0.1 0 k 0 0 300 400 re f " + content);
        });
        add("20 soft masks", 2, [](RasterTestPage& page)
        {
            const QByteArray shading = page.addShading("/ShadingType 2 /ColorSpace /DeviceGray /Coords [0 0 100 0] /Extend [true true] /Function " + RasterTestPage::createExponentialFunction({ 0 }, { 1 }));
            const QByteArray state = page.addMaskState(page.createSoftMask("Luminosity", page.addGroup(shading + " sh", true, false, "/DeviceGray", QByteArray(), QRectF(0, 0, 100, 80))));
            for (int i = 0; i < 20; ++i)
            {
                page.add("q 1 0 0 1 " + RasterTestPage::numbers({ 40.0 + 130.0 * (i % 4), 60.0 + 150.0 * (i / 4) }) + " cm " + state + " gs 0.8 0.2 0 0.1 k 0 0 100 80 re f Q");
            }
        });
        add("1000 objects with one soft mask", 2, [](RasterTestPage& page)
        {
            // The mask over the whole page: a grid of 400 gray rectangles
            QByteArray content;
            for (int i = 0; i < 400; ++i)
            {
                content += RasterTestPage::number(0.2 + 0.002 * i) + " g " + RasterTestPage::rect(QRectF(30.0 * (i % 20), 42.0 * (i / 20), 28.0, 40.0)) + "f ";
            }
            page.add(page.addMaskState(page.createSoftMask("Luminosity", page.addGroup(content, true, false, "/DeviceGray", QByteArray(), QRectF(0, 0, WIDTH, HEIGHT)))) + " gs");
            for (int i = 0; i < 1000; ++i)
            {
                page.add(RasterTestPage::numbers({ 0.001 * i, 0.5, 0.2, 0.0 }) + " k " + RasterTestPage::rect(QRectF(10.0 + 14.0 * (i % 40), 20.0 + 32.0 * (i / 40), 24.0, 28.0)) + "f");
            }
        });
        add("100000 small cells of a pattern", 1, [](RasterTestPage& page)
        {
            const double step = std::sqrt(WIDTH * HEIGHT / 100000.0);
            const QByteArray pattern = page.addTilingPattern("0 0.8 0.9 0 k 0.4 0.4 1 1 re f", QRectF(0, 0, step, step), step, step);
            page.add("/Pattern cs " + pattern + " scn " + RasterTestPage::rect(QRectF(0, 0, WIDTH, HEIGHT)) + "f");
        });
        add("30000 small cells with a soft mask", 2, [](RasterTestPage& page)
        {
            const double step = std::sqrt(WIDTH * HEIGHT / 30000.0);
            const QByteArray group = page.addGroup("0.7 g 0 0 3 3 re f", true, false, "/DeviceGray", QByteArray(), QRectF(0, 0, 5, 5));
            const QByteArray state = page.addMaskState(page.createSoftMask("Luminosity", group));
            const QByteArray pattern = page.addTilingPattern(state + " gs 0 0.8 0.9 0 k 0.4 0.4 2.5 2.5 re f", QRectF(0, 0, step, step), step, step);
            page.add("/Pattern cs " + pattern + " scn " + RasterTestPage::rect(QRectF(0, 0, WIDTH, HEIGHT)) + "f");
        });
        add("large cell of a pattern", 1, [](RasterTestPage& page)
        {
            // 3000 small paths of many colors, repeated nine times
            QByteArray content;
            for (int i = 0; i < 3000; ++i)
            {
                const double x = 4.0 * (i % 50);
                const double y = 4.6 * (i / 50);
                content += RasterTestPage::numbers({ 0.01 * (i % 97), 0.01 * (i % 89), 0.01 * (i % 83), 0.0 }) + " k " + RasterTestPage::numbers({ x, y }) + " m " + RasterTestPage::numbers({ x + 6.0, y + 1.0 }) + " l " +
                           RasterTestPage::numbers({ x + 7.0, y + 6.0, x + 3.0, y + 7.0, x, y + 5.0 }) + " c f ";
            }
            const QByteArray pattern = page.addTilingPattern(content, QRectF(0, 0, 200, 280), 200, 280);
            page.add("/Pattern cs " + pattern + " scn " + RasterTestPage::rect(QRectF(0, 0, WIDTH, HEIGHT)) + "f");
        });
        add("scan", 0, [](RasterTestPage& page)
        {
            // 150 DPI in gray and 300 DPI in black and white
            const auto createScan = [](int width, int height, int bits)
            {
                RasterTestImageData image;
                image.width = width;
                image.height = height;
                image.bitsPerComponent = bits;
                image.colorSpace = "/DeviceGray";
                image.samples.reserve(size_t(width) * size_t(height));
                for (int y = 0; y < height; ++y)
                {
                    for (int x = 0; x < width; ++x)
                    {
                        const bool isInk = y / 12 % 3 == 0 && (x * 7 + y / 36 * 13) / 23 % 3 != 0;
                        image.samples.push_back(bits == 1 ? (isInk ? 0u : 1u) : (isInk ? 40u + static_cast<unsigned int>(x % 30) : 220u + static_cast<unsigned int>((x + y) % 30)));
                    }
                }
                return image;
            };
            page.add("q 595 0 0 421 0 421 cm " + page.addImage(createScan(1240, 877, 8)) + " Do Q q 595 0 0 421 0 0 cm " + page.addImage(createScan(2480, 1754, 1)) + " Do Q");
        });
        // Images as a camera or a scanner makes them. The data are written directly, as numbers of a test page they would need gigabytes.
        const auto addImage = [](RasterTestPage& page, int width, int height, const QByteArray& entries, const QByteArray& data)
        {
            return page.addResource("XObject", page.addStream("/Subtype /Image /Width " + QByteArray::number(width) + " /Height " + QByteArray::number(height) + " " + entries, data));
        };
        const auto createPhotograph = [](int width, int height, int componentCount)
        {
            // Large smooth areas, edges and noise
            QByteArray data(qsizetype(width) * height * componentCount, Qt::Uninitialized);
            char* sample = data.data();
            unsigned int noise = 1;
            for (int y = 0; y < height; ++y)
            {
                for (int x = 0; x < width; ++x)
                {
                    noise = noise * 1664525u + 1013904223u;
                    const int base = ((x / 300 + y / 400) % 2 == 0 ? x * 120 / width : 100 + y * 120 / height) + int(noise >> 29);
                    for (int i = 0; i < componentCount; ++i)
                    {
                        *sample++ = char(base + 9 * i);
                    }
                }
            }
            return data;
        };
        add("photograph RGB 24 MP", 0, [addImage, createPhotograph, imageDivisor](RasterTestPage& page)
        {
            page.setGroup("/CS /DeviceRGB");
            const int width = 4000 / imageDivisor;
            const int height = 6000 / imageDivisor;
            page.add("q 595 0 0 842 0 0 cm " + addImage(page, width, height, "/ColorSpace /DeviceRGB /BitsPerComponent 8", createPhotograph(width, height, 3)) + " Do Q");
        });
        add("photograph CMYK 24 MP", 0, [addImage, createPhotograph, imageDivisor](RasterTestPage& page)
        {
            const int width = 4000 / imageDivisor;
            const int height = 6000 / imageDivisor;
            page.add("q 595 0 0 842 0 0 cm " + addImage(page, width, height, "/ColorSpace /DeviceCMYK /BitsPerComponent 8", createPhotograph(width, height, 4)) + " Do Q");
        });
        add("black and white A4 600 DPI", 0, [addImage, imageDivisor](RasterTestPage& page)
        {
            page.setGroup("/CS /DeviceRGB");

            // Lines of text of about 10 points
            const int width = 4960 / imageDivisor;
            const int height = 7016 / imageDivisor;
            QByteArray data(qsizetype(width / 8) * height, char(-1));
            for (int y = 0; y < height; ++y)
            {
                char* row = data.data() + qsizetype(y) * (width / 8);
                for (int x = 0; x < width && y % 120 < 70; ++x)
                {
                    const bool isInk = (x * 5 + y / 120 * 31) / 47 % 5 < 2 && (y % 120 < 10 || (x + y) % 40 < 12);
                    row[x / 8] = char(row[x / 8] & ~(isInk ? 0x80 >> (x % 8) : 0));
                }
            }
            page.add("q 595 0 0 842 0 0 cm " + addImage(page, width, height, "/ColorSpace /DeviceGray /BitsPerComponent 1", data) + " Do Q");
        });
        add("rotated photograph 12 MP", 0, [addImage, createPhotograph, imageDivisor](RasterTestPage& page)
        {
            page.setGroup("/CS /DeviceRGB");
            const int width = 2828 / imageDivisor;
            const int height = 4242 / imageDivisor;
            page.add("q " + RasterTestPage::concat(QTransform().translate(297.0, 421.0).rotate(10.0).scale(440.0, 660.0).translate(-0.5, -0.5)) + addImage(page, width, height, "/ColorSpace /DeviceRGB /BitsPerComponent 8", createPhotograph(width, height, 3)) + " Do Q");
        });
        add("photograph 12 MP with a mask 1 MP", 0, [addImage, createPhotograph, imageDivisor](RasterTestPage& page)
        {
            page.setGroup("/CS /DeviceRGB");
            const int width = 2828 / imageDivisor;
            const int height = 4242 / imageDivisor;
            const QByteArray mask = page.addStream("/Subtype /Image /Width 800 /Height 1200 /ColorSpace /DeviceGray /BitsPerComponent 8", createPhotograph(800, 1200, 1));
            page.add("0.2 0.5 0.9 rg 0 0 300 842 re f q 595 0 0 842 0 0 cm " + addImage(page, width, height, "/ColorSpace /DeviceRGB /BitsPerComponent 8 /SMask " + mask, createPhotograph(width, height, 3)) + " Do Q");
        });
        add("2000 small images", 0, [addImage, createPhotograph](RasterTestPage& page)
        {
            page.setGroup("/CS /DeviceRGB");
            for (int i = 0; i < 2000; ++i)
            {
                const int size = 30 + i % 20;
                page.add("q 11 0 0 11 " + RasterTestPage::numbers({ 10.0 + 14.3 * (i % 40), 20.0 + 16.1 * (i / 40) }) + " cm " + addImage(page, size, size, "/ColorSpace /DeviceRGB /BitsPerComponent 8", createPhotograph(size, size, 3)) + " Do Q");
            }
        });
        // An image cannot be painted by a constant color, and its sides are rounded for each place
        const auto addImageCells = [imageDivisor](RasterTestPage& page, const QByteArray& image, const QByteArray& color)
        {
            page.setGroup("/CS /DeviceRGB");
            const double step = std::sqrt(WIDTH * HEIGHT / 100000.0) * imageDivisor;
            const QByteArray pattern = page.addTilingPattern(color + " q " + RasterTestPage::numbers({ 0.8 * step, 0.0, 0.0, 0.8 * step, 0.1 * step, 0.1 * step }) + " cm " + image + " Do Q", QRectF(0, 0, step, step), step, step);
            page.add("/Pattern cs " + pattern + " scn " + RasterTestPage::rect(QRectF(0, 0, WIDTH, HEIGHT)) + "f");
        };
        add("100000 small cells of an image", 1, [addImage, createPhotograph, addImageCells](RasterTestPage& page)
        {
            addImageCells(page, addImage(page, 4, 4, "/ColorSpace /DeviceRGB /BitsPerComponent 8", createPhotograph(4, 4, 3)), QByteArray());
        });
        add("100000 small cells of a photograph", 1, [addImage, createPhotograph, addImageCells, imageDivisor](RasterTestPage& page)
        {
            const int size = 600 / imageDivisor;
            addImageCells(page, addImage(page, size, size, "/ColorSpace /DeviceRGB /BitsPerComponent 8", createPhotograph(size, size, 3)), QByteArray());
        });
        add("100000 small cells of a stencil", 1, [addImage, addImageCells](RasterTestPage& page)
        {
            addImageCells(page, addImage(page, 8, 8, "/ImageMask true /BitsPerComponent 1", QByteArray::fromHex("183c7eff7e3c1800")), "0.8 0.2 0.1 rg");
        });
        add("6 shadings in DeviceN", 1, [](RasterTestPage& page)
        {
            const QByteArray space = page.createDeviceN({ "Cyan", "Black", "Orange", "Violet" }, { { 1, 0, 0, 0 }, { 0, 0, 0, 1 }, { 0, 0.5, 1, 0 }, { 0.5, 1, 0, 0 } });
            for (int i = 0; i < 6; ++i)
            {
                const QRectF rect(30.0 + 270.0 * (i % 2), 30.0 + 260.0 * (i / 2), 250.0, 240.0);
                const QByteArray coordinates = i % 3 == 2 ? RasterTestPage::numbers({ rect.center().x(), rect.center().y(), 10.0, rect.center().x() + 5.0, rect.center().y(), 120.0 })
                                                          : RasterTestPage::numbers({ rect.left(), rect.top(), rect.right(), rect.top() + 80.0 * (i % 2) });
                page.add("q " + RasterTestPage::rect(rect) + "W n " + page.addShading("/ShadingType " + QByteArray(i % 3 == 2 ? "3" : "2") + " /ColorSpace " + space + " /Coords [" + coordinates + "] /Function " +
                         RasterTestPage::createExponentialFunction({ 1.0, 0.0, 0.2, 0.1 * i }, { 0.0, 0.4, 1.0, 0.5 })) + " sh Q");
            }
        });
        // The colors of the next pages are in the space of the page group, so the shading is measured and not the color management
        const QByteArray gradient = RasterTestPage::createExponentialFunction({ 1.0, 0.2, 0.0 }, { 0.0, 0.8, 1.0 });
        add("axial shading over the page", 0, [gradient](RasterTestPage& page)
        {
            page.setGroup("/CS /DeviceRGB");
            page.add(page.addShading("/ShadingType 2 /ColorSpace /DeviceRGB /Coords [20 40 500 800] /Extend [true true] /Function " + gradient) + " sh");
        });
        add("radial shading over the page", 0, [gradient](RasterTestPage& page)
        {
            page.setGroup("/CS /DeviceRGB");
            page.add(page.addShading("/ShadingType 3 /ColorSpace /DeviceRGB /Coords [250 400 10 300 420 500] /Extend [true true] /Function " + gradient) + " sh");
        });
        add("100 patches", 0, [](RasterTestPage& page)
        {
            page.setGroup("/CS /DeviceRGB");
            // Curved edges common to the neighbors, the whole page
            RasterTestMeshData mesh(-64.0, 1.0 / 32.0);
            const auto getCorner = [](int column, int row) { return QPointF(59.5 * column + 12.0 * std::sin(row * 1.3), 84.2 * row + 12.0 * std::sin(column * 1.7)); };
            const auto getColor = [](int column, int row) { return std::vector<double>{ (column % 3) / 2.0, (row % 4) / 3.0, ((column + row) % 5) / 4.0 }; };
            for (int i = 0; i < 100; ++i)
            {
                const std::array<QPoint, 4> corners = { QPoint(i % 10, i / 10), QPoint(i % 10, i / 10 + 1), QPoint(i % 10 + 1, i / 10 + 1), QPoint(i % 10 + 1, i / 10) };
                mesh.addFlag(0);
                for (size_t j = 0; j < corners.size(); ++j)
                {
                    const QPoint first = corners[j];
                    const QPoint last = corners[(j + 1) % corners.size()];
                    const QPointF begin = getCorner(first.x(), first.y());
                    const QPointF end = getCorner(last.x(), last.y());
                    const double bend = (last.x() + last.y() > first.x() + first.y() ? 1.0 : -1.0) * 0.15;
                    const QPointF normal = bend * QPointF(begin.y() - end.y(), end.x() - begin.x());
                    mesh.addPoint(begin).addPoint(begin + (end - begin) / 3.0 + normal).addPoint(begin + (end - begin) * 2.0 / 3.0 - normal);
                }
                for (const QPoint& corner : corners)
                {
                    mesh.addColor(getColor(corner.x(), corner.y()));
                }
            }
            page.add(page.addMeshShading("/ShadingType 6 /ColorSpace /DeviceRGB", mesh, 3) + " sh");
        });
        add("10000 small triangles", 0, [](RasterTestPage& page)
        {
            page.setGroup("/CS /DeviceRGB");
            RasterTestMeshData mesh(0.0, 1.0 / 64.0);
            constexpr int COUNT = 71;
            for (int i = 0; i < (COUNT + 1) * (COUNT + 1); ++i)
            {
                const int column = i % (COUNT + 1);
                const int row = i / (COUNT + 1);
                mesh.addPoint(QPointF(595.0 * column / COUNT, 842.0 * row / COUNT)).addColor({ (column % 7) / 6.0, (row % 5) / 4.0, (i % 11) / 10.0 });
            }
            page.add(page.addMeshShading("/ShadingType 5 /VerticesPerRow 72 /ColorSpace /DeviceRGB", mesh, 3, false) + " sh");
        });
        add("patch larger than the page", 0, [](RasterTestPage& page)
        {
            page.setGroup("/CS /DeviceRGB");
            // 20,000 units with curved edges
            RasterTestMeshData mesh(-16384.0, 0.5);
            mesh.addFlag(0);
            for (const QPointF& point : { QPointF(-10000, -10000), QPointF(-13000, -3000), QPointF(-7000, 3000), QPointF(-10000, 10000), QPointF(-3000, 13000), QPointF(3000, 7000), QPointF(10000, 10000), QPointF(13000, 3000),
                                          QPointF(7000, -3000), QPointF(10000, -10000), QPointF(3000, -13000), QPointF(-3000, -7000) })
            {
                mesh.addPoint(point);
            }
            mesh.addColor({ 1.0, 0.0, 0.0 }).addColor({ 0.0, 1.0, 0.0 }).addColor({ 0.0, 0.0, 1.0 }).addColor({ 1.0, 1.0, 0.0 });
            page.add(page.addMeshShading("/ShadingType 6 /ColorSpace /DeviceRGB", mesh, 3) + " sh");
        });
        add("400 fills by a shading in a spot space", 0, [](RasterTestPage& page)
        {
            const QByteArray space = RasterTestPage::createSeparation("Orange", "/DeviceCMYK", { 0, 0, 0, 0 }, { 0.0, 0.5, 1.0, 0.1 });
            const QByteArray pattern = page.addShadingPattern("/ShadingType 2 /ColorSpace " + space + " /Coords [0 0 595 842] /Function " + RasterTestPage::createExponentialFunction({ 0.1 }, { 1.0 }));
            for (int i = 0; i < 400; ++i)
            {
                page.add("/Pattern cs " + pattern + " scn " + RasterTestPage::rect(QRectF(10.0 + 29.0 * (i % 20), 10.0 + 41.0 * (i / 20), 25.0, 37.0)) + "f");
            }
        });
        add("400 small shadings", 0, [](RasterTestPage& page)
        {
            // Each one is used once, so nothing prepared for one of them is of use for the others
            page.setGroup("/CS /DeviceRGB");
            for (int i = 0; i < 400; ++i)
            {
                const QRectF rect(10.0 + 29.0 * (i % 20), 10.0 + 41.0 * (i / 20), 25.0, 37.0);
                const QByteArray coordinates = i % 2 == 0 ? "/ShadingType 2 /Coords [" + RasterTestPage::numbers({ rect.left(), rect.top(), rect.right(), rect.bottom() })
                                                          : "/ShadingType 3 /Coords [" + RasterTestPage::numbers({ rect.center().x(), rect.center().y(), 0.0, rect.center().x(), rect.center().y(), 23.0 });
                page.add("q " + RasterTestPage::rect(rect) + "W n " + page.addShading(coordinates + "] /ColorSpace /DeviceRGB /Function " + RasterTestPage::createExponentialFunction({ 1.0, 0.0, 0.001 * i }, { 0.0, 1.0, 0.5 }, 2.0)) + " sh Q ");
            }
        });
        add("shadings in a pattern and in a mask", 0, [gradient](RasterTestPage& page)
        {
            page.setGroup("/CS /DeviceRGB");
            const QByteArray cell = page.addShading("/ShadingType 3 /ColorSpace /DeviceRGB /Coords [8 8 0 8 8 7.5] /Function " + gradient) + " sh";
            const QByteArray mask = page.addForm(page.addShading("/ShadingType 2 /ColorSpace /DeviceGray /Coords [0 0 595 842] /Function " + RasterTestPage::createExponentialFunction({ 0.0 }, { 1.0 })) + " sh", "/Group << /S /Transparency /CS /DeviceGray >>");
            page.add("/Pattern cs " + page.addTilingPattern(cell, QRectF(0, 0, 16, 16), 16.3, 16.7) + " scn 0 0 595 421 re f ");
            page.add(page.addMaskState(page.createSoftMask("Luminosity", mask)) + " gs 0.2 0.4 0.8 rg 0 400 595 442 re f");
        });
        add("overprint of 2000 objects", 0, [](RasterTestPage& page)
        {
            // Black, gray, CMYK with zeros and spot colors over a colored background
            const QByteArray orange = page.addColorSpace(RasterTestPage::createSeparation("Orange", "/DeviceCMYK", { 0, 0, 0, 0 }, { 0.0, 0.5, 1.0, 0.0 }));
            page.add("0.3 0.2 0.1 0 k 0 0 595 842 re f " + page.addState("/op true /OP true /OPM 1") + " gs");
            const QByteArrayList colors = { "0 0 0 1 k ", "0.5 g ", "0 0.7 0 0 k ", orange + " cs 0.8 scn " };
            for (int i = 0; i < 2000; ++i)
            {
                page.add(colors[i % 4] + RasterTestPage::rect(QRectF(10.0 + 14.3 * (i % 40), 10.0 + 16.4 * (i / 40), 24.0, 20.0)) + "f");
            }
        });
        add("blend modes in a group with a CMYK profile", 1, [](RasterTestPage& page)
        {
            const QByteArray space = page.createIccBased(RasterTestProfiles::createCmyk(), 4);
            const QByteArray image = page.addImageObject(RasterTestImageData{ 2, 2, 8, "/DeviceRGB", { 255, 0, 0, 0, 255, 0, 0, 0, 255, 200, 180, 20 }, QByteArray() });
            const QByteArray imageName = page.addResource("XObject", image);
            QByteArray content = "0.2 0.5 0.1 0 k 0 0 595 842 re f ";
            int index = 0;
            for (const RasterBlendMode mode : RasterReferenceBlend::getAllModes())
            {
                const QRectF rect(20.0 + 140.0 * (index % 4), 40.0 + 195.0 * (index / 4), 130.0, 180.0);
                content += page.addState("/ca 0.8 /BM /" + RasterReferenceBlend::getName(mode)) + " gs 0.7 0.1 0.4 0.1 k " + RasterTestPage::rect(rect) + "f 0.9 0.3 0.1 rg " + RasterTestPage::rect(rect.adjusted(20, 20, -40, -60)) + "f ";
                content += "q 60 0 0 60 " + RasterTestPage::numbers({ rect.left() + 60.0, rect.top() + 100.0 }) + " cm " + imageName + " Do Q ";
                ++index;
            }
            page.add(page.addGroup(content, true, false, space, QByteArray(), QRectF(0, 0, WIDTH, HEIGHT)) + " Do");
        });
        add("20 spot inks", 0, [](RasterTestPage& page)
        {
            page.add(page.addState("/op true /OP true /OPM 1") + " gs");
            for (int i = 0; i < 20; ++i)
            {
                const QByteArray space = page.addColorSpace(RasterTestPage::createSeparation("Ink" + QByteArray::number(i), "/DeviceCMYK", { 0, 0, 0, 0 }, { 0.05 * i, 1.0 - 0.05 * i, 0.5, 0.0 }));
                page.add(space + " cs 0.8 scn " + RasterTestPage::rect(QRectF(20.0 + 20.0 * i, 20.0 + 30.0 * i, 150.0, 150.0)) + "f");
            }
        });
        return pages;
    }

    /// The first pages of the PDF files of the folder. The files are only read.
    static std::vector<RasterBenchmarkPage> createCorpusPages(const QString& folder)
    {
        constexpr int MAXIMUM_PAGES = 3;
        std::vector<RasterBenchmarkPage> pages;
        const QDir directory(folder);
        for (const QString& fileName : directory.entryList({ "*.pdf" }, QDir::Files, QDir::Name))
        {
            const QString path = directory.absoluteFilePath(fileName);
            const auto readDocument = [path]()
            {
                pdf::PDFDocumentReader reader(nullptr, nullptr, false, false);
                pdf::PDFDocument document = reader.readFromFile(path);
                return reader.getReadingResult() == pdf::PDFDocumentReader::Result::OK ? document : pdf::PDFDocument();
            };
            const pdf::PDFDocument document = readDocument();
            const int pageCount = document.getCatalog() ? int(std::min(document.getCatalog()->getPageCount(), size_t(MAXIMUM_PAGES))) : 0;
            if (pageCount == 0)
            {
                qWarning("The file %s cannot be read.", qPrintable(fileName));
            }
            for (int i = 0; i < pageCount; ++i)
            {
                pages.push_back(RasterBenchmarkPage{ RasterBenchmarkResult::getCsvName(QString("%1 #%2").arg(fileName).arg(i + 1)), readDocument, i, 3 });
            }
        }
        return pages;
    }

    struct Settings
    {
        int repetitions = 5;
        qint64 timeLimit = 2000;                                        ///< Milliseconds for one line
        qint64 memoryLimit = qint64(8) * 1024 * 1024 * 1024;
    };

    static RasterBenchmarkResult measure(const RasterBenchmarkDocument& document, const RasterBenchmarkPage& page, RasterBenchmarkRenderer& renderer, int height, bool isMultithreaded, const Settings& settings)
    {
        RasterBenchmarkResult result;
        result.page = page.name;
        result.height = height;
        result.renderer = renderer.getName();
        result.threads = isMultithreaded ? "all" : "1";

        const QSize size = document.getImageSize(page.pageIndex, height);
        if (renderer.getMemoryEstimate(document, page.groupDepth, size) > settings.memoryLimit)
        {
            result.status = "skipped-memory";
            return result;
        }

        pdf::PDFExecutionPolicy::setStrategy(isMultithreaded ? pdf::PDFExecutionPolicy::Strategy::AlwaysMultithreaded : pdf::PDFExecutionPolicy::Strategy::SingleThreaded);
        const auto toMilliseconds = [](qint64 nanoseconds) { return double(nanoseconds) * 1e-6; };

        const RasterBenchmarkControl control(settings.timeLimit);
        RasterBenchmarkMemory memory;
        QElapsedTimer timer;
        timer.start();
        bool isWithoutError = renderer.prepare(document, page.pageIndex, &control);
        result.prepareTime = toMilliseconds(timer.nsecsElapsed());

        result.status = "ok";
        std::vector<double> times;
        do
        {
            timer.restart();
            const bool isDrawn = renderer.draw(document, page.pageIndex, size, isMultithreaded, &control);
            const double time = toMilliseconds(timer.nsecsElapsed());
            if (control.wasCanceled())
            {
                // The canceled drawing is not complete. Without a complete one the time says "at least".
                if (times.empty())
                {
                    result.status = "canceled";
                    times.push_back(time);
                }
                break;
            }
            isWithoutError = isWithoutError && isDrawn;
            times.push_back(time);
        } while (int(times.size()) < settings.repetitions && !control.isLimitExceeded());

        if (result.status == "ok" && !isWithoutError)
        {
            result.status = "failed";
        }

        result.peakMemory = double(memory.stop()) / (1024.0 * 1024.0);
        if (!times.empty())
        {
            std::sort(times.begin(), times.end());
            result.repetitions = result.status != "canceled" ? int(times.size()) : 0;
            result.minimumTime = times.front();
            result.medianTime = times.size() % 2 == 1 ? times[times.size() / 2] : 0.5 * (times[times.size() / 2 - 1] + times[times.size() / 2]);
        }
        return result;
    }

    /// Draws a small picture that is not measured, so that the first renderer does not pay for the fonts and the profiles,
    /// which stay in the caches of the document
    static void warmUp(const RasterBenchmarkDocument& document, const RasterBenchmarkPage& page, const Settings& settings)
    {
        const RasterBenchmarkControl control(settings.timeLimit);
        RasterBenchmarkNormalRenderer renderer(RasterBenchmarkNormalRenderer::Way::PainterCompiled);
        renderer.prepare(document, page.pageIndex, &control);
        renderer.draw(document, page.pageIndex, document.getImageSize(page.pageIndex, 100), false, &control);
    }

    static constexpr double WIDTH = 595.0;
    static constexpr double HEIGHT = 842.0;

private:
    static QByteArray getWordMatrix(int index) { return "1 0 0 1 " + RasterTestPage::numbers({ 30.0 + 55.0 * (index % 10), 60.0 + 38.0 * (index / 10) }); }

    /// A page of an office document: text, lines and boxes, everything opaque
    static void writeOpaquePage(RasterTestPage& page)
    {
        const QByteArray font = page.addOutlineFont();
        page.add("0.1 0.05 0 0 k 30 40 535 760 re f 0 0 0 1 K 0.5 w");
        for (int i = 0; i < 200; ++i)
        {
            page.add("0 0 0 1 k BT " + font + " 6 Tf " + getWordMatrix(i) + " Tm (AAAAA) Tj ET");
        }
        for (int i = 0; i < 20; ++i)
        {
            page.add("30 " + RasterTestPage::number(50.0 + 38.0 * i) + " m 565 " + RasterTestPage::number(50.0 + 38.0 * i) + " l S");
        }
    }
};

class RasterBenchmarkTest : public QObject
{
    Q_OBJECT

private slots:
    void cleanup();

    // The benchmark itself
    void pages_data();
    void pages();
    void timeLimit();
    void renderingError();
    void memoryLimit();
    void resultFile();

    // The measurement
    void benchmark_data();
    void benchmark();

private:
    static QString getFileName() { return qEnvironmentVariable("PDF4QT_RASTER_BENCHMARK"); }
    static int getValue(const char* name, int defaultValue);
    static QMap<QString, RasterBenchmarkResult> readResults(const QString& fileName);

    std::vector<RasterBenchmarkPage> m_pages;

    /// The measurements that were over the time limit: page, renderer and threads
    QStringList m_canceled;
};

void RasterBenchmarkTest::cleanup()
{
    pdf::PDFExecutionPolicy::setStrategy(pdf::PDFExecutionPolicy::Strategy::PageMultithreaded);
}

int RasterBenchmarkTest::getValue(const char* name, int defaultValue)
{
    bool isValid = false;
    const int value = qEnvironmentVariableIntValue(name, &isValid);
    return isValid && value > 0 ? value : defaultValue;
}

QMap<QString, RasterBenchmarkResult> RasterBenchmarkTest::readResults(const QString& fileName)
{
    QMap<QString, RasterBenchmarkResult> results;
    QFile file(fileName);
    if (file.open(QFile::ReadOnly))
    {
        while (!file.atEnd())
        {
            if (const std::optional<RasterBenchmarkResult> result = RasterBenchmarkResult::fromCsv(file.readLine()))
            {
                results.insert(result->getKey(), *result);
            }
        }
    }
    return results;
}

void RasterBenchmarkTest::pages_data()
{
    QTest::addColumn<int>("index");
    m_pages = RasterBenchmarkHelper::createPages(10);
    for (size_t i = 0; i < m_pages.size(); ++i)
    {
        QTest::newRow(qPrintable(m_pages[i].name)) << int(i);
    }
}

void RasterBenchmarkTest::pages()
{
    // Every page is read without an error and every renderer draws it (a small picture, one thread)
    QFETCH(int, index);
    const RasterBenchmarkPage& page = m_pages[size_t(index)];
    const RasterBenchmarkDocument document(page.createDocument());
    const QStringList errors = RasterTestComparison::getPageErrors(document.document, page.pageIndex);
    QVERIFY2(errors.isEmpty(), qPrintable(errors.join("; ")));
    QCOMPARE(document.getImageSize(0, 842), QSize(595, 842));

    RasterBenchmarkHelper::Settings settings;
    settings.repetitions = 1;
    settings.timeLimit = 600000;
    for (const auto& renderer : RasterBenchmarkHelper::createRenderers())
    {
        const RasterBenchmarkResult result = RasterBenchmarkHelper::measure(document, page, *renderer, 60, false, settings);
        QVERIFY2(result.status == "ok" && result.repetitions == 1 && result.medianTime > 0.0, qPrintable(result.getKey() + ": " + result.status));
    }
}

void RasterBenchmarkTest::timeLimit()
{
    // A drawing over the limit is reported as canceled, not as a time
    RasterBenchmarkHelper::Settings settings;
    settings.timeLimit = 0;
    const std::vector<RasterBenchmarkPage> pages = RasterBenchmarkHelper::createPages(10);
    const auto it = std::find_if(pages.cbegin(), pages.cend(), [](const RasterBenchmarkPage& page) { return page.name == "5000 small rectangles"; });
    QVERIFY(it != pages.cend());
    const RasterBenchmarkDocument document(it->createDocument());
    for (const auto& renderer : RasterBenchmarkHelper::createRenderers())
    {
        const RasterBenchmarkResult result = RasterBenchmarkHelper::measure(document, *it, *renderer, 60, false, settings);
        QCOMPARE(result.status, QString("canceled"));
        QCOMPARE(result.repetitions, 0);
    }
}

/// Needs a given time and asks for the cancellation, or not
class RasterBenchmarkSlowRenderer : public RasterBenchmarkRenderer
{
public:
    explicit RasterBenchmarkSlowRenderer(bool isAsking) : m_isAsking(isAsking) { }

    virtual QString getName() const override { return "Slow"; }
    virtual bool isParallel() const override { return false; }
    virtual bool draw(const RasterBenchmarkDocument& document, int pageIndex, QSize size, bool isMultithreaded, const pdf::PDFOperationControl* control) override
    {
        Q_UNUSED(document);
        Q_UNUSED(pageIndex);
        Q_UNUSED(size);
        Q_UNUSED(isMultithreaded);
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        return !m_isAsking || !control->isOperationCanceled();
    }

private:
    bool m_isAsking;
};

void RasterBenchmarkTest::renderingError()
{
    // A page with an error is not a success, though there is a picture and a time: the unknown form can be a half of the page
    RasterTestPage testPage;
    testPage.add("0 g 0 0 100 100 re f /Unknown Do");
    const pdf::PDFDocument pdfDocument = testPage.build();
    const RasterBenchmarkPage page{ "page with an error", [&pdfDocument]() { return pdfDocument; }, 0, 1 };
    const RasterBenchmarkDocument document(page.createDocument());
    RasterBenchmarkHelper::Settings settings;
    settings.repetitions = 1;
    settings.timeLimit = 600000;
    for (const auto& renderer : RasterBenchmarkHelper::createRenderers())
    {
        const RasterBenchmarkResult result = RasterBenchmarkHelper::measure(document, page, *renderer, 60, false, settings);
        QVERIFY2(result.status == "failed" && result.repetitions == 1 && result.medianTime > 0.0, qPrintable(result.getKey() + ": " + result.status));
    }

    // A drawing over the limit that did not ask is complete: it is measured once. One that asked after the limit is canceled.
    settings.repetitions = 5;
    settings.timeLimit = 10;
    RasterBenchmarkSlowRenderer complete(false);
    const RasterBenchmarkResult slow = RasterBenchmarkHelper::measure(document, page, complete, 60, false, settings);
    QCOMPARE(slow.status, QString("ok"));
    QCOMPARE(slow.repetitions, 1);
    QVERIFY(slow.medianTime >= 40.0);
    RasterBenchmarkSlowRenderer canceled(true);
    QCOMPARE(RasterBenchmarkHelper::measure(document, page, canceled, 60, false, settings).status, QString("canceled"));
}

void RasterBenchmarkTest::memoryLimit()
{
    // 8 nested groups in CMYK with the size 2898 x 4096: 2898 x 4096 x 6 channels x 4 bytes x 3 bitmaps x 9 levels = 7.2 GiB
    RasterBenchmarkHelper::Settings settings;
    settings.memoryLimit = qint64(7) * 1024 * 1024 * 1024;
    const std::vector<RasterBenchmarkPage> pages = RasterBenchmarkHelper::createPages(10);
    const auto it = std::find_if(pages.cbegin(), pages.cend(), [](const RasterBenchmarkPage& page) { return page.name == "8 nested groups"; });
    QVERIFY(it != pages.cend());
    const RasterBenchmarkDocument document(it->createDocument());
    RasterBenchmarkTransparencyRenderer renderer;
    QCOMPARE(RasterBenchmarkHelper::measure(document, *it, renderer, 4096, false, settings).status, QString("skipped-memory"));

    // The peak of the memory sees a block of 64 MiB that is written and released again
    RasterBenchmarkMemory memory;
    if (RasterBenchmarkMemory::getUsedMemory() > 0)
    {
        std::vector<char> block(size_t(64) * 1024 * 1024, char(1));
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
        QVERIFY(block[block.size() / 2] == char(1));
        block = std::vector<char>();
        const qint64 peak = memory.stop();
        QVERIFY2(peak >= qint64(60) * 1024 * 1024, QByteArray::number(peak).constData());
    }
}

void RasterBenchmarkTest::resultFile()
{
    const RasterBenchmarkResult result{ RasterBenchmarkResult::getCsvName("a, b\".pdf #1"), 4096, "Blend2D compiled", "all", "ok", 5, 1.25, 10.5, 9.75, 128.5 };
    QCOMPARE(result.page, QString("a_ b_.pdf #1"));
    const std::optional<RasterBenchmarkResult> read = RasterBenchmarkResult::fromCsv(result.toCsv());
    QVERIFY(read.has_value());
    QCOMPARE(read->toCsv(), result.toCsv());
    QCOMPARE(result.toCsv(), QByteArray("a_ b_.pdf #1,4096,Blend2D compiled,all,ok,5,1.250,10.500,9.750,128.5\n"));
    QCOMPARE(read->getKey(), QString("a_ b_.pdf #1/4096/Blend2D compiled/all"));
    QVERIFY(!RasterBenchmarkResult::fromCsv(RasterBenchmarkResult::getCsvHeader()).has_value());
    QCOMPARE(RasterBenchmarkResult::getCsvHeader().count(','), result.toCsv().count(','));
}

void RasterBenchmarkTest::benchmark_data()
{
    QTest::addColumn<int>("index");
    QTest::addColumn<int>("height");
    if (getFileName().isEmpty())
    {
        QTest::newRow("not measured") << -1 << 0;
        return;
    }

    m_pages = RasterBenchmarkHelper::createPages();
    const QString corpus = qEnvironmentVariable("PDF4QT_RENDERING_CORPUS");
    if (!corpus.isEmpty())
    {
        const std::vector<RasterBenchmarkPage> corpusPages = RasterBenchmarkHelper::createCorpusPages(corpus);
        m_pages.insert(m_pages.end(), corpusPages.cbegin(), corpusPages.cend());
    }
    for (size_t i = 0; i < m_pages.size(); ++i)
    {
        for (int height : { 84, 1000, 4096 })
        {
            QTest::newRow(qPrintable(QString("%1, %2 px").arg(m_pages[i].name).arg(height))) << int(i) << height;
        }
    }

    QFile file(getFileName());
    QVERIFY2(file.open(QFile::WriteOnly | QFile::Truncate), qPrintable(file.errorString()));
    file.write(RasterBenchmarkResult::getCsvHeader());
}

void RasterBenchmarkTest::benchmark()
{
    QFETCH(int, index);
    QFETCH(int, height);
    if (index < 0)
    {
        QSKIP("Set PDF4QT_RASTER_BENCHMARK to the name of the CSV file to run the benchmark.");
    }

    RasterBenchmarkHelper::Settings settings;
    settings.repetitions = getValue("PDF4QT_RASTER_BENCHMARK_REPETITIONS", settings.repetitions);
    settings.timeLimit = 1000 * qint64(getValue("PDF4QT_RASTER_BENCHMARK_LIMIT", 2));
    settings.memoryLimit = qint64(getValue("PDF4QT_RASTER_BENCHMARK_MEMORY", 8)) * 1024 * 1024 * 1024;
    const QRegularExpression filter(qEnvironmentVariable("PDF4QT_RASTER_BENCHMARK_FILTER"));
    const QMap<QString, RasterBenchmarkResult> olderResults = readResults(qEnvironmentVariable("PDF4QT_RASTER_BENCHMARK_COMPARE"));

    const RasterBenchmarkPage& page = m_pages[size_t(index)];
    const auto renderers = RasterBenchmarkHelper::createRenderers();
    if (std::none_of(renderers.cbegin(), renderers.cend(), [&](const auto& renderer) { return filter.match(page.name + "/" + renderer->getName()).hasMatch(); }))
    {
        return;
    }

    const RasterBenchmarkDocument document(page.createDocument());
    RasterBenchmarkHelper::warmUp(document, page, settings);
    QFile file(getFileName());
    QVERIFY2(file.open(QFile::WriteOnly | QFile::Append), qPrintable(file.errorString()));
    for (const auto& renderer : renderers)
    {
        if (!filter.match(page.name + "/" + renderer->getName()).hasMatch())
        {
            continue;
        }
        for (bool isMultithreaded : { false, true })
        {
            if (isMultithreaded && !renderer->isParallel())
            {
                continue;
            }

            // Not every part of a drawing can be canceled, so what was too slow for the smaller picture is not tried again
            const QString measurement = QString("%1/%2/%3").arg(page.name, renderer->getName()).arg(int(isMultithreaded));
            RasterBenchmarkResult result;
            if (m_canceled.contains(measurement))
            {
                result.page = page.name;
                result.height = height;
                result.renderer = renderer->getName();
                result.threads = isMultithreaded ? "all" : "1";
                result.status = "skipped-time";
            }
            else
            {
                result = RasterBenchmarkHelper::measure(document, page, *renderer, height, isMultithreaded, settings);
            }
            if (result.status == "canceled")
            {
                m_canceled << measurement;
            }
            file.write(result.toCsv());
            file.flush();

            QString text = QString("%1, threads: %2: %3, prepare %4 ms, draw %5 ms, memory %6 MiB").arg(result.renderer, result.threads, result.status).arg(result.prepareTime, 0, 'f', 1).arg(result.medianTime, 0, 'f', 1).arg(result.peakMemory, 0, 'f', 0);
            const auto it = olderResults.constFind(result.getKey());
            if (it != olderResults.cend() && it->status == "ok" && result.status == "ok" && it->medianTime > 0.0)
            {
                text += QString(", %1 of the older time").arg(result.medianTime / it->medianTime, 0, 'f', 2);
            }
            qInfo("%s", qPrintable(text));
        }
    }
}

QTEST_MAIN(RasterBenchmarkTest)

#include "tst_rasterbenchmarktest.moc"
