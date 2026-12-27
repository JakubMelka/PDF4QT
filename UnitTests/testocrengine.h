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

#ifndef TESTOCRENGINE_H
#define TESTOCRENGINE_H

#include "pdfocrengine.h"
#include "pdfoperationcontrol.h"

#include <QElapsedTimer>
#include <QImage>
#include <QMutex>
#include <QMutexLocker>
#include <QThread>

#include <functional>
#include <memory>

namespace pdftest
{

/// Deterministic test engine (ARCH-05, AT-21, AT-24). It returns results
/// provided by a handler function. It provides only line text, polygons
/// and unknown (or weak) confidence.
class TestOcrEngineFactory : public pdf::PDFOCREngineFactory
{
public:
    using Handler = std::function<pdf::PDFOCRRecognitionOutput(const pdf::PDFOCRRecognitionInput&, const pdf::PDFOperationControl*)>;

    static constexpr const char* IDENTIFIER = "test";

    virtual QString getIdentifier() const override { return QLatin1String(IDENTIFIER); }
    virtual QString getName() const override { return QStringLiteral("Test engine"); }
    virtual QString getVersion() const override { return QStringLiteral("1.0"); }
    virtual bool isAvailable(QString* reason) const override;
    virtual pdf::PDFOCREngineCapabilities getCapabilities() const override;
    virtual std::unique_ptr<pdf::PDFOCREngine> createEngine() const override;
    virtual pdf::PDFOCRError validateModel(const QString& dataPath, const QString& language) const override;
    virtual bool usesManagedModels() const override { return false; }

    /// Sets the handler (thread safe)
    void setHandler(Handler handler);
    Handler getHandler() const;

    /// Sets the delay of the recognition in milliseconds (for cancellation tests)
    void setRecognitionDelay(int milliseconds);
    int getRecognitionDelay() const;

    /// Sets the maximal image size declared in the capabilities (empty = unlimited)
    void setMaximumImageSize(QSize size);

private:
    mutable QMutex m_mutex;
    Handler m_handler;
    int m_recognitionDelay = 0;
    QSize m_maximumImageSize;
};

/// The engine of TestOcrEngineFactory
class TestOcrEngine : public pdf::PDFOCREngine
{
public:
    explicit TestOcrEngine(std::shared_ptr<const TestOcrEngineFactory> factory) :
        m_factory(std::move(factory))
    {

    }

    virtual QString getIdentifier() const override { return m_factory->getIdentifier(); }
    virtual QString getName() const override { return m_factory->getName(); }
    virtual QString getVersion() const override { return m_factory->getVersion(); }
    virtual pdf::PDFOCREngineCapabilities getCapabilities() const override { return m_factory->getCapabilities(); }

    virtual pdf::PDFOCRError validateConfiguration(const pdf::PDFOCRConfiguration& configuration, const pdf::PDFOCRResolvedModelSet& models) const override
    {
        Q_UNUSED(models);

        if (configuration.engineId != getIdentifier())
        {
            return pdf::PDFOCRError::create(pdf::PDFOCRErrorCode::InvalidConfiguration, QStringLiteral("Configuration belongs to a different engine."));
        }

        return pdf::PDFOCRError::none();
    }

    virtual pdf::PDFOCRError prepare(const pdf::PDFOCRConfiguration& configuration, const pdf::PDFOCRResolvedModelSet& models) override
    {
        m_prepared = true;
        return validateConfiguration(configuration, models);
    }

    virtual pdf::PDFOCRRecognitionOutput recognize(const pdf::PDFOCRRecognitionInput& input,
                                              const pdf::PDFOperationControl* operationControl,
                                              const pdf::PDFOCRProgressCallback& progressCallback) override
    {
        pdf::PDFOCRRecognitionOutput output;
        output.engineVersion = getVersion();
        output.imageSize = input.image.size();

        if (!m_prepared)
        {
            output.error = pdf::PDFOCRError::create(pdf::PDFOCRErrorCode::InitializationFailed, QStringLiteral("Engine is not prepared."));
            return output;
        }

        if (input.remainingMilliseconds == 0)
        {
            output.error = pdf::PDFOCRError::create(pdf::PDFOCRErrorCode::Timeout, QStringLiteral("Recognition exceeded the time limit of the page."), QStringLiteral("Recognition"));
            return output;
        }

        const int delay = m_factory->getRecognitionDelay();
        if (delay > 0)
        {
            QElapsedTimer timer;
            timer.start();
            while (timer.elapsed() < delay)
            {
                if (pdf::PDFOperationControl::isOperationCanceled(operationControl))
                {
                    output.canceled = true;
                    output.error = pdf::PDFOCRError::create(pdf::PDFOCRErrorCode::Canceled, QStringLiteral("Recognition was canceled."));
                    return output;
                }

                // The deadline of the page is honored by the simulated recognition (JOB-06)
                if (input.remainingMilliseconds > 0 && timer.elapsed() >= input.remainingMilliseconds)
                {
                    output.error = pdf::PDFOCRError::create(pdf::PDFOCRErrorCode::Timeout, QStringLiteral("Recognition exceeded the time limit of the page."), QStringLiteral("Recognition"));
                    return output;
                }

                if (progressCallback)
                {
                    progressCallback(int(100 * timer.elapsed() / delay));
                }

                QThread::msleep(5);
            }
        }

        if (pdf::PDFOperationControl::isOperationCanceled(operationControl))
        {
            output.canceled = true;
            output.error = pdf::PDFOCRError::create(pdf::PDFOCRErrorCode::Canceled, QStringLiteral("Recognition was canceled."));
            return output;
        }

        TestOcrEngineFactory::Handler handler = m_factory->getHandler();
        if (handler)
        {
            output = handler(input, operationControl);
            if (output.engineVersion.isEmpty())
            {
                output.engineVersion = getVersion();
            }
            if (output.imageSize.isEmpty())
            {
                output.imageSize = input.image.size();
            }
        }

        if (progressCallback)
        {
            progressCallback(100);
        }

        return output;
    }

    virtual void release() override
    {
        m_prepared = false;
    }

private:
    std::shared_ptr<const TestOcrEngineFactory> m_factory;
    bool m_prepared = false;
};

inline bool TestOcrEngineFactory::isAvailable(QString* reason) const
{
    Q_UNUSED(reason);
    return true;
}

inline pdf::PDFOCREngineCapabilities TestOcrEngineFactory::getCapabilities() const
{
    pdf::PDFOCREngineCapabilities capabilities;
    capabilities.confidenceLevel = pdf::PDFOCRConfidenceLevel::Line;
    capabilities.providesWordGeometry = false;
    capabilities.providesPolygonGeometry = true;
    capabilities.supportsCancellation = true;
    capabilities.supportsProgress = true;
    capabilities.supportsMultipleLanguages = true;

    // The handler decides the dictionary information of the words (empty = unknown)
    capabilities.providesDictionaryInformation = true;

    // No parameter schema: the test engine accepts any engine parameter, the tests
    // pass their data (page index, flags) through the parameters to the handler.

    QMutexLocker lock(&m_mutex);
    capabilities.maximumImageSize = m_maximumImageSize;
    return capabilities;
}

inline std::unique_ptr<pdf::PDFOCREngine> TestOcrEngineFactory::createEngine() const
{
    std::shared_ptr<const TestOcrEngineFactory> factory = std::static_pointer_cast<const TestOcrEngineFactory>(weak_from_this().lock());
    if (!factory)
    {
        return nullptr;
    }

    return std::make_unique<TestOcrEngine>(std::move(factory));
}

inline pdf::PDFOCRError TestOcrEngineFactory::validateModel(const QString& dataPath, const QString& language) const
{
    Q_UNUSED(dataPath);
    Q_UNUSED(language);
    return pdf::PDFOCRError::none();
}

inline void TestOcrEngineFactory::setHandler(Handler handler)
{
    QMutexLocker lock(&m_mutex);
    m_handler = std::move(handler);
}

inline TestOcrEngineFactory::Handler TestOcrEngineFactory::getHandler() const
{
    QMutexLocker lock(&m_mutex);
    return m_handler;
}

inline void TestOcrEngineFactory::setRecognitionDelay(int milliseconds)
{
    QMutexLocker lock(&m_mutex);
    m_recognitionDelay = milliseconds;
}

inline int TestOcrEngineFactory::getRecognitionDelay() const
{
    QMutexLocker lock(&m_mutex);
    return m_recognitionDelay;
}

inline void TestOcrEngineFactory::setMaximumImageSize(QSize size)
{
    QMutexLocker lock(&m_mutex);
    m_maximumImageSize = size;
}

}   // namespace pdftest

#endif // TESTOCRENGINE_H
