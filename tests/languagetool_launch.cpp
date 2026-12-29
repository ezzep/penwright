// SPDX-License-Identifier: GPL-3.0-or-later
// Starting the locally installed LanguageTool server, as Penwright does for grammar checking.
#include "languagetoolserver.h"
#include "lokengine.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QSignalSpy>
#include <QTcpServer>
#include <QTemporaryDir>
#include <QTest>
#include <QUrlQuery>
#include <cstdio>
#include <cstdlib>

class LanguageToolLaunch : public QObject
{
    Q_OBJECT
private Q_SLOTS:
    void classPathHasSplitInstall()
    {
        // Arch's layout: jars side by side, rules and word lists in a separate folder.
        QTemporaryDir root;
        QVERIFY(root.isValid());
        const QString jars = root.filePath(QStringLiteral("java/languagetool"));
        const QString resources = root.filePath(QStringLiteral("languagetool"));
        QVERIFY(QDir().mkpath(jars + QStringLiteral("/libs")));
        QVERIFY(QDir().mkpath(resources + QStringLiteral("/org/languagetool")));
        for (const char *name : {"languagetool-server.jar", "languagetool-core.jar", "language-en.jar"}) {
            QFile f(jars + QLatin1Char('/') + QLatin1String(name));
            QVERIFY(f.open(QIODevice::WriteOnly));
        }
        const QString server = jars + QStringLiteral("/languagetool-server.jar");
        const QStringList cp = LanguageToolServer::classPath(server, resources).split(QLatin1Char(':'));
        QCOMPARE(cp.value(0), resources);
        QCOMPARE(cp.value(1), server);
        QVERIFY(cp.contains(jars + QStringLiteral("/languagetool-core.jar")));
        QVERIFY(cp.contains(jars + QStringLiteral("/language-en.jar")));
        QVERIFY(cp.contains(jars + QStringLiteral("/libs/*")));
        QCOMPARE(cp.count(server), 1);

        // A plain unpacked download: just the jar folder, no separate rules folder.
        const QStringList plain = LanguageToolServer::classPath(server, root.filePath(QStringLiteral("missing"))).split(QLatin1Char(':'));
        QCOMPARE(plain.value(0), server);
    }

    void installedServerStartsAndChecks()
    {
        if (LanguageToolServer::launchCommand(8081).isEmpty())
            QSKIP("LanguageTool is not installed here");
        // A free port, so a server someone already runs doesn't answer for us.
        QTcpServer probe;
        QVERIFY(probe.listen(QHostAddress::LocalHost));
        const int port = probe.serverPort();
        probe.close();
        const QUrl url(QStringLiteral("http://127.0.0.1:%1").arg(port));

        LanguageToolServer &server = LanguageToolServer::instance();
        server.ensureRunning(true, url);
        QVERIFY(QTest::qWaitFor([&] { return server.status() != LanguageToolServer::Status::Starting; }, 90000));
        QVERIFY2(server.status() == LanguageToolServer::Status::Running,
                 qPrintable(server.statusText() + QStringLiteral(" Command: ") + LanguageToolServer::launchCommand(port).join(QLatin1Char(' '))));

        // It must really check English, not just listen.
        QNetworkAccessManager net;
        QUrlQuery form;
        form.addQueryItem(QStringLiteral("language"), QStringLiteral("en-US"));
        form.addQueryItem(QStringLiteral("text"), QStringLiteral("He go to the store."));
        QNetworkRequest request(QUrl(url.toString() + QStringLiteral("/v2/check")));
        request.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/x-www-form-urlencoded"));
        QNetworkReply *reply = net.post(request, form.toString(QUrl::FullyEncoded).toUtf8());
        QVERIFY(QTest::qWaitFor([&] { return reply->isFinished(); }, 60000));
        const QByteArray body = reply->readAll();
        QVERIFY2(reply->error() == QNetworkReply::NoError, qPrintable(reply->errorString()));
        const QJsonArray matches = QJsonDocument::fromJson(body).object().value(QStringLiteral("matches")).toArray();
        QVERIFY2(!matches.isEmpty(), body.constData());
        server.stop();
    }
};

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    LanguageToolLaunch test;
    const int rc = QTest::qExec(&test, argc, argv);
    LanguageToolServer::instance().stop();
    fflush(nullptr);
    LokEngine::exitNow(rc);
}
#include "languagetool_launch.moc"
