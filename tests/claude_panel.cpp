// SPDX-License-Identifier: GPL-3.0-or-later
// The Claude panel in the real window, against a stand-in chat page served from this
// computer: it signs in with a click, and only then has a chat box.
#include "claudepanel.h"
#include "documentview.h"
#include "lokcommands.h"
#include "lokdocument.h"
#include "lokengine.h"
#include "mainwindow.h"

#include <QAction>
#include <QApplication>
#include <QDir>
#include <QDockWidget>
#include <QFileInfo>
#include <QLabel>
#include <QSettings>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTest>
#include <QWebEnginePage>
#include <QWebEngineView>

namespace
{
const char kPage[] = R"HTML(<!DOCTYPE html><html><head><title>Chat</title></head><body>
<textarea id="other"></textarea>
<button id="signin" onclick="signIn()">Sign in</button>
<script>
function signIn() {
    document.cookie = 'session=ezra; max-age=86400; path=/';
    const box = document.createElement('div');
    box.contentEditable = 'true';
    box.dataset.testid = 'chat-input';
    box.style.whiteSpace = 'pre-wrap';
    box.style.minHeight = '40px';
    document.body.append(box);
}
window.enters = 0;
document.addEventListener('keydown', e => { if (e.key === 'Enter') window.enters++; });
</script></body></html>)HTML";
}

class ClaudePanelTest : public QObject
{
    Q_OBJECT

    QTcpServer m_server;
    MainWindow *m_window = nullptr;
    ClaudePanel *m_panel = nullptr;
    LokDocument *m_doc = nullptr;

    QAction *action(const char *name) const
    {
        for (QAction *a : m_window->findChildren<QAction *>())
            if (a->objectName() == QLatin1String(name))
                return a;
        return nullptr;
    }

    QVariant js(const QString &script)
    {
        QVariant result;
        bool done = false;
        m_panel->view()->page()->runJavaScript(script, [&](const QVariant &value) {
            result = value;
            done = true;
        });
        if (!QTest::qWaitFor([&] { return done; }, 15000))
            qWarning("no answer from the page");
        return result;
    }

    QString chatBox() { return js(QStringLiteral("document.querySelector('[data-testid=chat-input]')?.innerText ?? '(none)'")).toString(); }

private Q_SLOTS:
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true);
        QCoreApplication::setOrganizationName(QStringLiteral("PenwrightTest"));
        QCoreApplication::setApplicationName(QStringLiteral("penwright-claude-test"));
        QSettings().clear();
        for (auto place : {QStandardPaths::AppLocalDataLocation, QStandardPaths::CacheLocation})
            QDir(QStandardPaths::writableLocation(place) + QStringLiteral("/claude")).removeRecursively();

        QVERIFY(m_server.listen(QHostAddress::LocalHost));
        connect(&m_server, &QTcpServer::newConnection, this, [this] {
            while (QTcpSocket *socket = m_server.nextPendingConnection()) {
                connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
                connect(socket, &QTcpSocket::readyRead, socket, [socket] {
                    if (!socket->peek(65536).contains("\r\n\r\n"))
                        return;
                    socket->readAll();
                    const QByteArray body(kPage);
                    socket->write("HTTP/1.1 200 OK\r\nContent-Type: text/html\r\nConnection: close\r\nContent-Length: "
                                  + QByteArray::number(body.size()) + "\r\n\r\n" + body);
                    socket->disconnectFromHost();
                });
            }
        });
        ClaudePanel::setHomeForTesting(QUrl(QStringLiteral("http://127.0.0.1:%1/new").arg(m_server.serverPort())));

        QString error;
        QVERIFY2(LokEngine::instance().start(&error), qPrintable(error));
        m_window = new MainWindow;
        QVERIFY(m_window->load(QString()));
        m_window->show();
        m_window->activateWindow();
        m_panel = m_window->findChild<ClaudePanel *>();
        QVERIFY(m_panel);
        auto *view = m_window->findChild<DocumentView *>();
        m_doc = view->document();
        QVERIFY(m_doc);
    }

    void startsOnlyWhenShown()
    {
        QVERIFY(!m_panel->view());
        QVERIFY(action("view_show_claude"));
        // Nothing selected: nothing opens.
        action("tools_send_to_claude")->trigger();
        QVERIFY(!m_panel->isVisible());
        QVERIFY(!m_panel->hasPendingText());
    }

    void selectionWaitsForSignInThenLandsInTheChatBox()
    {
        const QString typed = QStringLiteral("Is \"meek\" in Mt 5:5 \\ the same as Ps 37?");
        for (const QChar ch : typed)
            m_doc->postKey(LOK_KEYEVENT_KEYINPUT, ch.unicode(), 0);
        // Select only once every key has landed: commands sent in between can disturb typing.
        QVERIFY(QTest::qWaitFor([&] { return LokCommands::plainText(m_doc).contains(QLatin1String("Ps 37?")); }, 20000));
        m_doc->uno(".uno:SelectAll");
        QVERIFY(QTest::qWaitFor([&] {
            return QString::fromUtf8(m_doc->selection("text/plain;charset=utf-8")).contains(QLatin1String("Ps 37?"));
        }, 10000));
        const QString selected = QString::fromUtf8(m_doc->selection("text/plain;charset=utf-8")).trimmed();

        QSignalSpy added(m_panel, &ClaudePanel::textAdded);
        action("tools_send_to_claude")->trigger();
        QVERIFY(m_panel->isVisible());
        QVERIFY(m_panel->view());
        QVERIFY(QTest::qWaitFor([&] { return m_panel->view()->title() == QLatin1String("Chat"); }, 30000));
        QTest::qWait(1200); // a few tries go by
        QVERIFY(m_panel->hasPendingText());
        QVERIFY(m_panel->findChild<QLabel *>(QStringLiteral("claudeNote"))->isVisible());
        QCOMPARE(js(QStringLiteral("document.getElementById('other').value")).toString(), QString());

        js(QStringLiteral("signIn()"));
        QVERIFY(added.count() || added.wait(10000));
        QCOMPARE(chatBox().trimmed(), selected);
        QVERIFY(!m_panel->hasPendingText());
        QVERIFY(!m_panel->findChild<QLabel *>(QStringLiteral("claudeNote"))->isVisible());

        // After something typed there, it starts on a line of its own.
        js(QStringLiteral("document.querySelector('[data-testid=chat-input]').innerText = 'My question:'"));
        m_panel->addToChat(selected);
        QVERIFY(added.wait(10000));
        QVERIFY2(chatBox().startsWith(QLatin1String("My question:\n")), qPrintable(chatBox()));
        js(QStringLiteral("document.querySelector('[data-testid=chat-input]').innerText = ''"));
        m_panel->addToChat(selected);
        QVERIFY(added.wait(10000));

        // A second one goes after the first, once each, and nothing presses Enter.
        m_panel->addToChat(QStringLiteral("Line one\nLine two"));
        QVERIFY(added.wait(10000));
        QTest::qWait(1200);
        const QString box = chatBox();
        QVERIFY2(box.startsWith(selected), qPrintable(box));
        QCOMPARE(box.count(QLatin1String("Line one\nLine two")), 1);
        QCOMPARE(js(QStringLiteral("window.enters")).toInt(), 0);
    }

    void chatKeysLeaveTheDocumentAlone()
    {
        QWidget *input = m_panel->view()->focusProxy();
        QVERIFY(input);
        int bold = 0, find = 0;
        connect(action("format_bold"), &QAction::triggered, this, [&] { ++bold; });
        connect(action("edit_find"), &QAction::triggered, this, [&] { ++find; });
        const auto claims = [&](int key, Qt::KeyboardModifiers mods) {
            QKeyEvent event(QEvent::ShortcutOverride, key, mods);
            event.ignore();
            QApplication::sendEvent(input, &event);
            return event.isAccepted();
        };
        QVERIFY(claims(Qt::Key_B, Qt::ControlModifier));
        QVERIFY(claims(Qt::Key_Z, Qt::ControlModifier));
        QVERIFY(claims(Qt::Key_Return, Qt::ControlModifier));
        QVERIFY(!claims(Qt::Key_S, Qt::ControlModifier));
        QVERIFY(!claims(Qt::Key_K, Qt::ControlModifier | Qt::ShiftModifier));
        QTest::keyClick(input, Qt::Key_B, Qt::ControlModifier);
        QTest::keyClick(input, Qt::Key_F, Qt::ControlModifier);
        QTest::qWait(1500); // keys the page ignores come back to the panel a moment later
        QCOMPARE(bold, 0);
        QCOMPARE(find, 0);
    }

    void docksOnEverySide()
    {
        auto *dock = m_window->findChild<QDockWidget *>(QStringLiteral("claudeDock"));
        QVERIFY(dock);
        for (auto area : {Qt::RightDockWidgetArea, Qt::BottomDockWidgetArea, Qt::TopDockWidgetArea, Qt::LeftDockWidgetArea}) {
            m_window->addDockWidget(area, dock);
            QTest::qWait(100);
            QCOMPARE(m_window->dockWidgetArea(dock), area);
        }
        dock->setFloating(true);
        QTest::qWait(200);
        dock->setFloating(false);
        QTest::qWait(200);
        QVERIFY(chatBox().contains(QLatin1String("Line two"))); // still the same chat
    }

    void signInIsRemembered()
    {
        m_window->setAttribute(Qt::WA_DeleteOnClose, false);
        delete m_window;
        m_window = nullptr;
        ClaudePanel::shutdown();
        // The app ends right after this, so the sign-in must be on disk already.
        const QString storage = QFileInfo(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) + QStringLiteral("/claude")).canonicalFilePath()
                                + QLatin1Char('/');
        QStringList open;
        for (const QFileInfo &fd : QDir(QStringLiteral("/proc/self/fd")).entryInfoList(QDir::Files | QDir::System)) {
            if (fd.symLinkTarget().startsWith(storage))
                open << fd.symLinkTarget();
        }
        QVERIFY2(open.isEmpty(), qPrintable(QStringLiteral("still being written: ") + open.join(QLatin1Char(' '))));
        QVERIFY(QFileInfo::exists(storage + QStringLiteral("Cookies")));

        ClaudePanel panel;
        panel.show();
        m_panel = &panel;
        QVERIFY(QTest::qWaitFor([&] { return panel.view()->title() == QLatin1String("Chat"); }, 30000));
        QCOMPARE(js(QStringLiteral("document.cookie")).toString(), QStringLiteral("session=ezra"));
        m_panel = nullptr;
    }

    void cleanupTestCase()
    {
        delete m_window;
        ClaudePanel::shutdown();
        LokEngine::instance().shutdown();
    }
};

int main(int argc, char **argv)
{
    QCoreApplication::setAttribute(Qt::AA_ShareOpenGLContexts);
    QApplication app(argc, argv);
    ClaudePanelTest test;
    const int rc = QTest::qExec(&test, argc, argv);
    fflush(nullptr);
    LokEngine::exitNow(rc);
}

#include "claude_panel.moc"
