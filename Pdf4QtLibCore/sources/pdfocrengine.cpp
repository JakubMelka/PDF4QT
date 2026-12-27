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

#include "pdfocrengine.h"

namespace pdf
{

// -------------------------------------------------------------------------
// PDFOCREngine
// -------------------------------------------------------------------------

std::optional<PDFOCROrientation> PDFOCREngine::detectOrientation(const QImage& image,
                                                                 double dpi,
                                                                 const PDFOperationControl* operationControl,
                                                                 PDFOCRError* error,
                                                                 qint64 remainingMilliseconds)
{
    Q_UNUSED(image);
    Q_UNUSED(dpi);
    Q_UNUSED(operationControl);
    Q_UNUSED(remainingMilliseconds);

    if (error)
    {
        *error = PDFOCRError::create(PDFOCRErrorCode::InvalidConfiguration,
                                     PDFTranslationContext::tr("Orientation detection is not supported by the engine '%1'.").arg(getName()),
                                     PDFTranslationContext::tr("Orientation detection"));
    }

    return std::nullopt;
}

// -------------------------------------------------------------------------
// PDFOCREngineFactory
// -------------------------------------------------------------------------

PDFOCRError PDFOCREngineFactory::validateModel(const QString& dataPath, const QString& language) const
{
    Q_UNUSED(dataPath);
    Q_UNUSED(language);
    return PDFOCRError::none();
}

// -------------------------------------------------------------------------
// PDFOCREngineRegistry
// -------------------------------------------------------------------------

PDFOCREngineRegistry* PDFOCREngineRegistry::getInstance()
{
    static PDFOCREngineRegistry registry;
    return &registry;
}

void PDFOCREngineRegistry::registerFactory(std::shared_ptr<PDFOCREngineFactory> factory)
{
    if (!factory)
    {
        return;
    }

    QMutexLocker lock(&m_mutex);

    const QString identifier = factory->getIdentifier();
    for (auto& existing : m_factories)
    {
        if (existing->getIdentifier() == identifier)
        {
            existing = std::move(factory);
            return;
        }
    }

    m_factories.push_back(std::move(factory));
}

void PDFOCREngineRegistry::unregisterFactory(const QString& identifier)
{
    QMutexLocker lock(&m_mutex);
    std::erase_if(m_factories, [&identifier](const auto& factory) { return factory->getIdentifier() == identifier; });
}

std::vector<std::shared_ptr<PDFOCREngineFactory>> PDFOCREngineRegistry::getFactories() const
{
    QMutexLocker lock(&m_mutex);
    return m_factories;
}

std::shared_ptr<PDFOCREngineFactory> PDFOCREngineRegistry::getFactory(const QString& identifier) const
{
    QMutexLocker lock(&m_mutex);
    for (const auto& factory : m_factories)
    {
        if (factory->getIdentifier() == identifier)
        {
            return factory;
        }
    }
    return nullptr;
}

std::unique_ptr<PDFOCREngine> PDFOCREngineRegistry::createEngine(const QString& identifier) const
{
    if (std::shared_ptr<PDFOCREngineFactory> factory = getFactory(identifier))
    {
        QString reason;
        if (factory->isAvailable(&reason))
        {
            return factory->createEngine();
        }
    }

    return nullptr;
}

bool PDFOCREngineRegistry::hasAvailableEngine() const
{
    for (const auto& factory : getFactories())
    {
        QString reason;
        if (factory->isAvailable(&reason))
        {
            return true;
        }
    }

    return false;
}

}   // namespace pdf
