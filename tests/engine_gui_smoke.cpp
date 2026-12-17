// SPDX-License-Identifier: GPL-3.0-or-later
// The engine inside a Qt GUI application, as the real app runs it: UNO commands
// must apply and their state must come back.
#include "lokcommands.h"
#include "lokdocument.h"
#include "lokengine.h"

#include <LibreOfficeKit/LibreOfficeKitEnums.h>

#include <QApplication>
#include <QDir>
#include <QTemporaryDir>
#include <QTest>
#include <cstdio>
#include <cstdlib>

class EngineGuiSmoke : public QObject
{
    Q_OBJECT
private Q_SLOTS:
    void initTestCase()
    {
        QString error;
        QVERIFY2(LokEngine::instance().start(&error), qPrintable(error));
        qInfo() << "LibreOffice" << LokEngine::instance().version();
    }

    void commandsApplyInGuiApp()
    {
        QString error;
        auto doc = LokDocument::open(QString(), &error);
        QVERIFY2(doc, qPrintable(error));
        for (const QChar ch : QStringLiteral("Hello")) {
            doc->postKey(LOK_KEYEVENT_KEYINPUT, ch.unicode(), 0);
            doc->postKey(LOK_KEYEVENT_KEYUP, ch.unicode(), 0);
        }
        QVERIFY(QTest::qWaitFor([&] { return doc->state(QStringLiteral(".uno:ModifiedStatus")) == QLatin1String("true"); }, 15000));
        doc->uno(".uno:SelectAll");
        doc->uno(".uno:Bold");
        QVERIFY2(QTest::qWaitFor([&] { return doc->state(QStringLiteral(".uno:Bold")) == QLatin1String("true"); }, 10000),
                 "Bold did not apply in a GUI application");
        LokCommands::setParagraphStyle(doc.get(), QStringLiteral("Heading 1"));
        QVERIFY(QTest::qWaitFor([&] { return doc->state(QStringLiteral(".uno:StyleApply")) == QLatin1String("Heading 1"); }, 10000));
    }

    void commandsApplyToOpenedFile()
    {
        QString error;
        // A private folder: a fixed name in /tmp clashes when another user ran the tests first.
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.filePath(QStringLiteral("penwright-gui-smoke.odt"));
        {
            auto doc = LokDocument::open(QString(), &error);
            QVERIFY2(doc, qPrintable(error));
            for (const QChar ch : QStringLiteral("Saved"))
                doc->postKey(LOK_KEYEVENT_KEYINPUT, ch.unicode(), 0);
            QVERIFY(QTest::qWaitFor([&] { return doc->state(QStringLiteral(".uno:ModifiedStatus")) == QLatin1String("true"); }, 15000));
            QVERIFY2(doc->saveAs(path, QStringLiteral("odt"), true, &error), qPrintable(error + QStringLiteral("; ") + doc->viewDebug()));
        }
        auto doc = LokDocument::open(path, &error);
        QVERIFY2(doc, qPrintable(error));
        doc->uno(".uno:SelectAll");
        doc->uno(".uno:Bold");
        QVERIFY2(QTest::qWaitFor([&] { return doc->state(QStringLiteral(".uno:Bold")) == QLatin1String("true"); }, 10000),
                 "Bold did not apply to an opened file");
    }

    void cleanupTestCase() { LokEngine::instance().shutdown(); }
};

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    EngineGuiSmoke test;
    const int rc = QTest::qExec(&test, argc, argv);
    fflush(nullptr);
    LokEngine::exitNow(rc);
}
#include "engine_gui_smoke.moc"
