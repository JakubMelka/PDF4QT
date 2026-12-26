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

// No test asks a real server (the page What's New looks for updates, the manager of the OCR languages, a time stamp
// authority): every connection out of this computer goes to a proxy, which refuses it at once, without a query of the
// DNS. The servers of the tests on the loopback work as usual. The end of UnitTests/CMakeLists.txt adds this source to
// every test with Qt Network, so a new test cannot forget it.

#include <QCoreApplication>
#include <QHostAddress>
#include <QNetworkProxy>
#include <QNetworkProxyFactory>
#include <QNetworkProxyQuery>

/// The proxy of the tests: none on the loopback, elsewhere a port, where nobody listens
class TestNetworkGuard : public QNetworkProxyFactory
{
public:
    virtual QList<QNetworkProxy> queryProxy(const QNetworkProxyQuery& query) override
    {
        const QString host = query.peerHostName();
        const bool isServer = query.queryType() == QNetworkProxyQuery::TcpServer;
        if (isServer || host.isEmpty() || host.compare(QLatin1String("localhost"), Qt::CaseInsensitive) == 0 || QHostAddress(host).isLoopback())
        {
            return { QNetworkProxy(QNetworkProxy::NoProxy) };
        }
        return { QNetworkProxy(QNetworkProxy::HttpProxy, QStringLiteral("127.0.0.1"), 1) };
    }

    static void install()
    {
        // The factory is owned by Qt
        QNetworkProxyFactory::setApplicationProxyFactory(new TestNetworkGuard());
    }
};

static void installTestNetworkGuard()
{
    TestNetworkGuard::install();
}

Q_COREAPP_STARTUP_FUNCTION(installTestNetworkGuard)
