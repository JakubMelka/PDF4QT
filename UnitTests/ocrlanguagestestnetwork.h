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

#ifndef OCRLANGUAGESTESTNETWORK_H
#define OCRLANGUAGESTESTNETWORK_H

// THE NETWORK OF THE TESTS OF THE LANGUAGE MANAGER (joint stage O5 + O6 + O8, package LANG): a QNetworkAccessManager
// whose every reply is made in memory - no row ever reaches the network. A test gives it to the runtime by
// PDFOCRRuntime::setNetworkAccessManager and tells it what each address answers: a body (in chunks), an error (the
// network is off), a chain of redirects before the body, or a body that never ends until the download is canceled.
// Header only and without Q_OBJECT (no own signals or slots): UnitTestsOCRLanguages, UnitTestsAppToolOcrLanguages and
// the lifetime scenario ocrlanguages share it. The headers of Qt Network are included by their module path
// (UnitTestsOCRLanguages links Qt6::Network without its usage requirements, so that its precompiled header stays the
// one of UnitTestsPchCore).

#include "pdfocrmodelmanager.h"

#include <QtNetwork/QNetworkAccessManager>
#include <QtNetwork/QNetworkReply>
#include <QtNetwork/QNetworkRequest>

#include <QCryptographicHash>
#include <QMetaObject>
#include <QPointer>
#include <QTimer>
#include <QUrl>

#include <cstring>
#include <map>
#include <vector>

namespace pdftest
{

/// What the test network answers for one address
struct OcrTestResponse
{
    enum class Kind
    {
        Body,       ///< The body in chunks, then the end
        Error,      ///< A network error (the network is off)
        Endless     ///< The first chunks of the body, then nothing until the download is canceled
    };

    Kind kind = Kind::Body;
    QByteArray body;
    int chunks = 1;                 ///< The body comes in this many chunks (one turn of the event loop)
    int redirects = 0;              ///< Redirects before the body, each to https://redirect.test/<n>
    QString redirectScheme = QStringLiteral("https");
    QString contentType = QStringLiteral("application/octet-stream");
};

/// A reply of the test network: a sequential device over a buffer the test fills
class OcrTestReply : public QNetworkReply
{
public:
    explicit OcrTestReply(QNetworkAccessManager::Operation operation, const QNetworkRequest& request, const OcrTestResponse& response, QObject* parent) :
        QNetworkReply(parent),
        m_response(response)
    {
        setRequest(request);
        setUrl(request.url());
        setOperation(operation);
        open(QIODevice::ReadOnly);

        // A redirect is followed after the manager allows it (UserVerifiedRedirectPolicy); the reply goes on from the
        // event loop, as the reply of Qt does
        QObject::connect(this, &QNetworkReply::redirectAllowed, this, &OcrTestReply::onRedirectAllowed);
        QMetaObject::invokeMethod(this, &OcrTestReply::start, Qt::QueuedConnection);
    }

    virtual void abort() override
    {
        if (m_isDone)
        {
            return;
        }
        ++m_aborts;
        finishWithError(QNetworkReply::OperationCanceledError, QStringLiteral("Operation canceled"));
    }

    virtual qint64 bytesAvailable() const override { return m_buffer.size() + QNetworkReply::bytesAvailable(); }
    virtual bool isSequential() const override { return true; }

    /// Appends \p data in \p chunks chunks, each with readyRead and downloadProgress, in this call
    void deliver(const QByteArray& data, int chunks)
    {
        const int count = qMax(1, chunks);
        const qsizetype step = qMax(qsizetype(1), (data.size() + count - 1) / count);
        for (qsizetype offset = 0; offset < data.size() && !m_isDone; offset += step)
        {
            const QByteArray part = data.mid(offset, step);
            m_buffer.append(part);
            m_delivered += part.size();
            Q_EMIT readyRead();
            if (m_isDone)
            {
                break;
            }
            Q_EMIT downloadProgress(m_delivered, m_response.kind == OcrTestResponse::Kind::Endless ? -1 : m_response.body.size());
        }
    }

    bool isDone() const { return m_isDone; }
    int getAborts() const { return m_aborts; }
    int getRedirectsFollowed() const { return m_redirect; }
    qint64 getDelivered() const { return m_delivered; }

protected:
    virtual qint64 readData(char* data, qint64 maxSize) override
    {
        const qint64 size = qMin(maxSize, qint64(m_buffer.size()));
        if (size <= 0)
        {
            return m_isDone ? -1 : 0;
        }
        memcpy(data, m_buffer.constData(), size_t(size));
        m_buffer.remove(0, size);
        return size;
    }

private:
    void start()
    {
        if (m_isDone)
        {
            return;
        }

        if (m_redirect < m_response.redirects)
        {
            // The next hop of the chain: the manager allows it (redirectAllowed) or aborts the reply
            const QUrl target(QStringLiteral("%1://redirect.test/%2").arg(m_response.redirectScheme).arg(m_redirect + 1));
            setAttribute(QNetworkRequest::RedirectionTargetAttribute, target);
            setAttribute(QNetworkRequest::HttpStatusCodeAttribute, 302);
            Q_EMIT redirected(target);
            return;
        }

        switch (m_response.kind)
        {
            case OcrTestResponse::Kind::Error:
                finishWithError(QNetworkReply::HostNotFoundError, QStringLiteral("Host models.test not found"));
                return;

            case OcrTestResponse::Kind::Endless:
                setAttribute(QNetworkRequest::HttpStatusCodeAttribute, 200);
                setHeader(QNetworkRequest::ContentTypeHeader, m_response.contentType);
                deliver(m_response.body, m_response.chunks);
                return;

            case OcrTestResponse::Kind::Body:
                setAttribute(QNetworkRequest::HttpStatusCodeAttribute, 200);
                setHeader(QNetworkRequest::ContentTypeHeader, m_response.contentType);
                deliver(m_response.body, m_response.chunks);
                if (!m_isDone)
                {
                    m_isDone = true;
                    setFinished(true);
                    Q_EMIT finished();
                }
                return;
        }
    }

    void onRedirectAllowed()
    {
        ++m_redirect;
        QMetaObject::invokeMethod(this, &OcrTestReply::start, Qt::QueuedConnection);
    }

    void finishWithError(QNetworkReply::NetworkError error, const QString& text)
    {
        m_isDone = true;
        setError(error, text);
        setFinished(true);
        Q_EMIT errorOccurred(error);
        Q_EMIT finished();
    }

    OcrTestResponse m_response;
    QByteArray m_buffer;
    qint64 m_delivered = 0;
    int m_redirect = 0;
    int m_aborts = 0;
    bool m_isDone = false;
};

/// The network of a test: the responses by address; an address without one answers an error (never the network)
class OcrTestNetwork : public QNetworkAccessManager
{
public:
    explicit OcrTestNetwork(QObject* parent = nullptr) : QNetworkAccessManager(parent) { }

    void setResponse(const QUrl& url, const OcrTestResponse& response) { m_responses[url.toString()] = response; }

    /// Every reply made so far (a reply deleted by the manager is null)
    const std::vector<QPointer<OcrTestReply>>& getReplies() const { return m_replies; }
    OcrTestReply* getLastReply() const { return m_replies.empty() ? nullptr : m_replies.back().data(); }
    QStringList getRequestedUrls() const { return m_urls; }

    /// The requests as the application gave them, in the order of getRequestedUrls: the raw headers of a request are
    /// request.rawHeaderList() / rawHeader(name). A header the application does not set is added by Qt when the request
    /// is sent (Accept-Language: the language of the system), so a missing header is a finding too.
    const std::vector<QNetworkRequest>& getRequests() const { return m_requests; }

    /// An entry of a catalog of a test for a body: its size and SHA-256 (\p size < 0 = the size of the body)
    static pdf::PDFOCRCatalogEntry createEntry(const QString& language, const QString& name, pdf::PDFOCRModelProfile profile, const QByteArray& body, qint64 size = -1)
    {
        const QString profileId = pdf::PDFOCRConfiguration::getProfileIdentifier(profile);
        pdf::PDFOCRCatalogEntry entry;
        entry.id = QStringLiteral("tesseract/%1/%2").arg(profileId, language);
        entry.engineId = QStringLiteral("tesseract");
        entry.language = language;
        entry.name = name;
        entry.profile = profile;
        entry.family = QStringLiteral("language");
        entry.version = QStringLiteral("4.1.0");
        entry.url = getUrl(profileId, language).toString();
        entry.fileName = language + QStringLiteral(".traineddata");
        entry.size = size < 0 ? body.size() : size;
        entry.sha256 = QString::fromLatin1(QCryptographicHash::hash(body, QCryptographicHash::Sha256).toHex());
        entry.license = QStringLiteral("Apache-2.0");
        return entry;
    }

    /// The address of a model of a test catalog
    static QUrl getUrl(const QString& profileId, const QString& language)
    {
        return QUrl(QStringLiteral("https://models.test/%1/%2.traineddata").arg(profileId, language));
    }

protected:
    virtual QNetworkReply* createRequest(Operation operation, const QNetworkRequest& request, QIODevice* outgoingData) override
    {
        Q_UNUSED(outgoingData);

        OcrTestResponse response;
        response.kind = OcrTestResponse::Kind::Error;
        const auto it = m_responses.find(request.url().toString());
        if (it != m_responses.end())
        {
            response = it->second;
        }

        m_urls << request.url().toString();
        m_requests.push_back(request);
        OcrTestReply* reply = new OcrTestReply(operation, request, response, this);
        m_replies.push_back(reply);
        return reply;
    }

private:
    std::map<QString, OcrTestResponse> m_responses;
    std::vector<QPointer<OcrTestReply>> m_replies;
    QStringList m_urls;
    std::vector<QNetworkRequest> m_requests;
};

}   // namespace pdftest

#endif // OCRLANGUAGESTESTNETWORK_H
