// SPDX-License-Identifier: GPL-3.0-or-later
// Keys typed into the window must reach the document, as a person types them.
#include "documentview.h"
#include "lokcommands.h"
#include "lokdocument.h"
#include "lokengine.h"
#include "mainwindow.h"

#include <QApplication>
#include <QTest>
#include <cstdio>
#include <cstdlib>

class Typing : public QObject
{
    Q_OBJECT
private Q_SLOTS:
    void typedTextReachesDocument()
    {
        QString error;
        QVERIFY2(LokEngine::instance().start(&error), qPrintable(error));
        MainWindow window;
        QVERIFY(window.load(QString()));
        window.resize(1000, 800);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        auto *view = window.findChild<DocumentView *>();
        QVERIFY(view);
        QTest::qWait(1500);
        auto *doc = view->document();
        QVERIFY(doc);
        qInfo() << "LibreOffice" << LokEngine::instance().version() << doc->viewDebug();
        QTest::mouseClick(view->viewport(), Qt::LeftButton, {}, view->viewport()->rect().center());
        QTest::qWait(300);
        const QImage before = view->viewport()->grab().toImage();
        qInfo() << "focus after click:" << QApplication::focusWidget();
        QTest::keyClicks(QApplication::focusWidget() ? QApplication::focusWidget() : view, QStringLiteral("Hello world"));
        const bool typed = QTest::qWaitFor([&] { return LokCommands::plainText(doc).contains(QLatin1String("Hello world")); }, 15000);
        QVERIFY2(typed, qPrintable(QStringLiteral("document text: '%1', modified %2, %3")
                                       .arg(LokCommands::plainText(doc), doc->state(QStringLiteral(".uno:ModifiedStatus")), doc->viewDebug())));
        // The words must show on screen too, not only be in the document.
        // (Count changed pixels: the blinking cursor alone changes only a thin line.)
        int changed = 0;
        const bool shown = QTest::qWaitFor([&] {
            const QImage now = view->viewport()->grab().toImage().convertToFormat(before.format());
            changed = 0;
            for (int y = 0; y < qMin(now.height(), before.height()); ++y)
                for (int x = 0; x < qMin(now.width(), before.width()); ++x)
                    changed += now.pixel(x, y) != before.pixel(x, y);
            return changed > 300;
        }, 10000);
        QVERIFY2(shown, qPrintable(QStringLiteral("typed text never showed on the page (%1 pixels changed)").arg(changed)));
        qInfo() << changed << "pixels changed";
    }
};

int main(int argc, char **argv)
{
    // On failure, show what the engine told us (its callbacks, with the repaint requests).
    qputenv("PENWRIGHT_DEBUG_CALLBACKS", "1");
    qputenv("PENWRIGHT_DEBUG_TILES", "1");
    QApplication app(argc, argv);
    Typing test;
    const int rc = QTest::qExec(&test, argc, argv);
    LokEngine::instance().shutdown();
    fflush(nullptr);
    LokEngine::exitNow(rc);
}
#include "typing.moc"
