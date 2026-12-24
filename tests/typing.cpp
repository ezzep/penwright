// SPDX-License-Identifier: GPL-3.0-or-later
// Keys typed into the window must reach the document, as a person types them.
#include "documentview.h"
#include "lokcommands.h"
#include "lokdocument.h"
#include "lokengine.h"
#include "mainwindow.h"
#include "ribbonbar.h"

#include <QAction>
#include <QApplication>
#include <QTest>
#include <QSet>
#include <QSettings>
#include <QTabWidget>
#include <QToolBar>
#include <QTimer>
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
        // Smooth typing is on by default: it must settle with the cursor at its real place.
        QVERIFY(view->smoothTyping());
        QVERIFY(QTest::qWaitFor([&] { return !view->isGliding(); }, 2000));

        // Typing glides the cursor, and the glide ends where the engine put the cursor.
        QRectF start = view->shownCursor();
        bool glided = false;
        QRectF midway;
        QTimer probe;
        probe.setInterval(5);
        QImage duringGlide;
        QObject::connect(&probe, &QTimer::timeout, [&] {
            if (view->isGliding() && !glided) {
                glided = true;
                midway = view->shownCursor();
                duringGlide = view->viewport()->grab().toImage();
            }
        });
        probe.start();
        QTest::keyClicks(view, QStringLiteral("W"));
        QVERIFY2(QTest::qWaitFor([&] { return glided; }, 10000), "the cursor never glided");
        QVERIFY(QTest::qWaitFor([&] { return !view->isGliding(); }, 2000));
        probe.stop();
        const QRectF end = view->shownCursor();
        qInfo() << "glide" << start << midway << end;
        QVERIFY(end.x() > start.x());
        QVERIFY(midway.x() >= start.x() - 1 && midway.x() < end.x());

        // While the cursor glides, the new letter right of it is still covered by plain page;
        // once the glide ends, the letter shows.
        const QRect target = static_cast<QWidget *>(view)->inputMethodQuery(Qt::ImCursorRectangle).toRect();
        const double scale = target.height() / end.height();
        const int left = int(target.x() - (end.x() - midway.x()) * scale) + 3;
        const QRect letter(left, target.y() + 2, target.x() - 1 - left, target.height() - 4);
        const QImage after = view->viewport()->grab().toImage();
        const auto distinctColors = [&](const QImage &img) {
            QSet<QRgb> colors;
            const qreal dpr = img.devicePixelRatio();
            for (int y = letter.top(); y <= letter.bottom(); ++y)
                for (int x = letter.left(); x <= letter.right(); ++x)
                    colors.insert(img.pixel(int(x * dpr), int(y * dpr)));
            return colors.size();
        };
        qInfo() << "letter area" << letter << "colors during glide" << distinctColors(duringGlide) << "after" << distinctColors(after);
        QVERIFY(letter.width() > 3);
        QCOMPARE(distinctColors(duringGlide), 1);
        QVERIFY(distinctColors(after) > 1);

        // Switched off, the cursor jumps.
        view->setSmoothTyping(false);
        bool glidedOff = false;
        QObject::connect(&probe, &QTimer::timeout, [&] { glidedOff |= view->isGliding(); });
        probe.start();
        QTest::keyClicks(view, QStringLiteral("?"));
        QVERIFY(QTest::qWaitFor([&] { return LokCommands::plainText(doc).contains(QLatin1String("worldW?")); }, 10000));
        QTest::qWait(300);
        probe.stop();
        QVERIFY(!glidedOff);
        QVERIFY(view->shownCursor().x() > end.x());
    }

    // View > Toolbar Style: the compact SmartIcon row or the ribbon, switched live and remembered.
    void toolbarStyleSwitches()
    {
        QSettings().remove(QStringLiteral("Appearance/toolbarStyle"));
        MainWindow window;
        QVERIFY(window.load(QString()));
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        auto *smartIcons = window.findChild<QToolBar *>(QStringLiteral("mainToolBar"));
        auto *ribbonBar = window.findChild<QToolBar *>(QStringLiteral("ribbonToolBar"));
        auto *ribbon = window.findChild<RibbonBar *>();
        QVERIFY(smartIcons && ribbonBar && ribbon);
        QVERIFY(smartIcons->isVisible()); // classic is the default
        QVERIFY(!ribbonBar->isVisible());
        QCOMPARE(smartIcons->toolButtonStyle(), Qt::ToolButtonIconOnly);
#ifndef Q_OS_WIN
        QCOMPARE(smartIcons->iconSize(), QSize(16, 16));
#endif
        auto *toRibbon = window.findChild<QAction *>(QStringLiteral("view_toolbar_ribbon"));
        auto *toClassic = window.findChild<QAction *>(QStringLiteral("view_toolbar_classic"));
        QVERIFY(toRibbon && toClassic);
        QVERIFY(toClassic->isChecked());

        toRibbon->trigger();
        QVERIFY(ribbonBar->isVisible());
        QVERIFY(!smartIcons->isVisible());
        QCOMPARE(QSettings().value(QStringLiteral("Appearance/toolbarStyle")).toString(), QStringLiteral("ribbon"));
        // Home, Insert, Page, Review, View; Table only while the cursor is in a table.
        QCOMPARE(ribbon->tabs()->count(), 6);
        QVERIFY(!ribbon->tabs()->isTabVisible(5));
        // Every everyday command has a ribbon button, footnotes included.
        for (const char *name : {"file_save", "format_bold", "insert_table", "insert_footnote", "insert_endnote",
                                 "page_numbers", "view_show_logos", "review_comment",
                                 "review_track", "review_accept", "review_reject_all"}) {
            bool found = false;
            for (QToolBar *row : ribbon->findChildren<QToolBar *>())
                found |= row->actions().contains(window.findChild<QAction *>(QString::fromLatin1(name)));
            QVERIFY2(found, name);
        }

        {
            MainWindow second; // a new window opens in the remembered style
            QVERIFY(second.load(QString()));
            second.show();
            QVERIFY(QTest::qWaitForWindowExposed(&second));
            QVERIFY(second.findChild<QToolBar *>(QStringLiteral("ribbonToolBar"))->isVisible());
            QVERIFY(!second.findChild<QToolBar *>(QStringLiteral("mainToolBar"))->isVisible());
        }

        toClassic->trigger();
        QVERIFY(smartIcons->isVisible());
        QVERIFY(!ribbonBar->isVisible());
        QCOMPARE(QSettings().value(QStringLiteral("Appearance/toolbarStyle")).toString(), QStringLiteral("classic"));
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
