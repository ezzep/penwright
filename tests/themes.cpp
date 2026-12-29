// SPDX-License-Identifier: GPL-3.0-or-later
// Themes: profile settings, the app themes and dark pages from the engine.
#include "lokdocument.h"
#include "lokengine.h"
#include "profileconfig.h"
#include "theme.h"

#include <LibreOfficeKit/LibreOfficeKitEnums.h>

#include <QApplication>
#include <QMenuBar>
#include <QPalette>
#include <QSettings>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>
#include <cstdio>
#include <cstdlib>

namespace
{
/// Average lightness of an image, 0 (black) to 255 (white).
int lightness(const QImage &image)
{
    qint64 sum = 0;
    for (int y = 0; y < image.height(); y += 4)
        for (int x = 0; x < image.width(); x += 4)
            sum += QColor(image.pixel(x, y)).lightness();
    return int(sum / ((image.height() + 3) / 4) / ((image.width() + 3) / 4));
}
}

class Themes : public QObject
{
    Q_OBJECT
private Q_SLOTS:
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true); // keep the user's settings out of it
        QSettings().clear();
    }

    void profileMergeKeepsAndReplaces()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        QVERIFY(ProfileConfig::merge(dir.path(), {ProfileConfig::propItem(QStringLiteral("/a/b"), QStringLiteral("X"), QStringLiteral("1")),
                                                  ProfileConfig::propItem(QStringLiteral("/a/b"), QStringLiteral("Y"), QStringLiteral("2"))}));
        QVERIFY(ProfileConfig::merge(dir.path(), {ProfileConfig::propItem(QStringLiteral("/a/b"), QStringLiteral("X"), QStringLiteral("3 & 4"))}));
        const QString xml = ProfileConfig::read(dir.path());
        QVERIFY(xml.startsWith(QStringLiteral("<?xml")));
        QCOMPARE(xml.count(QStringLiteral("oor:name=\"X\"")), 1);
        QVERIFY(xml.contains(QStringLiteral("<value>3 &amp; 4</value>")));
        QVERIFY(xml.contains(QStringLiteral("oor:name=\"Y\" oor:op=\"fuse\"><value>2</value>")));
        QCOMPARE(xml.count(QStringLiteral("</oor:items>")), 1);
    }

    void themesApplyAndPersist()
    {
        QCOMPARE(Theme::saved(), Theme::Classic); // the default
        Theme &theme = Theme::instance();
        QSignalSpy changed(&theme, &Theme::changed);

        theme.apply(Theme::Classic);
        QCOMPARE(changed.count(), 1);
        QVERIFY(!theme.darkPage());
        const QBrush dots = theme.workspace(1.0);
        QCOMPARE(dots.style(), Qt::TexturePattern);
        const QImage tile = dots.texture().toImage();
        QCOMPARE(tile.size(), QSize(2, 2));
        QCOMPARE(QColor(tile.pixel(0, 0)), QColor(0x80, 0x80, 0x00));
        QCOMPARE(QColor(tile.pixel(1, 0)), QColor(0xC0, 0xC0, 0xC0));
        QVERIFY(QApplication::palette().color(QPalette::Window).red() > QApplication::palette().color(QPalette::Window).blue());

        theme.apply(Theme::Blue);
        QCOMPARE(theme.workspace(1.0).color(), QColor(0x73, 0x8A, 0xAF));
        QVERIFY(QApplication::palette().color(QPalette::Window).blue() > QApplication::palette().color(QPalette::Window).red());
        QVERIFY(!theme.darkPage());

        theme.apply(Theme::Dark);
        QVERIFY(theme.darkPage());
        QVERIFY(QApplication::palette().color(QPalette::Window).lightness() < 80);
        QVERIFY(QApplication::palette().color(QPalette::WindowText).lightness() > 180);
        QCOMPARE(Theme::saved(), Theme::Dark);

        theme.apply(Theme::System);
        QVERIFY(qApp->styleSheet().isEmpty());
        QVERIFY2(QApplication::palette().color(QPalette::Window).lightness() > 150, "System colors kept the dark palette");
        QCOMPARE(Theme::saved(), Theme::System);
        QCOMPARE(changed.count(), 4);

        theme.apply(Theme::Classic);
    }

    // A dark KDE desktop gives menu bars light text of its own; ours sit on the theme's colors.
    void menuNamesReadableOnADarkDesktop()
    {
        const QPalette before = QApplication::palette("QMenuBar");
        QPalette desktop = before;
        for (auto role : {QPalette::WindowText, QPalette::Text, QPalette::ButtonText})
            desktop.setColor(role, Qt::white);
        for (Theme::Id id : {Theme::Classic, Theme::Blue, Theme::Dark}) {
            Theme::instance().apply(id);
            QApplication::setPalette(desktop, "QMenuBar");
            QMenuBar bar;
            bar.setNativeMenuBar(false);
            bar.addMenu(QStringLiteral("File"));
            bar.addMenu(QStringLiteral("Insert"));
            bar.resize(200, bar.sizeHint().height());
            bar.show();
            const QImage image = bar.grab().toImage();
            const int background = QColor(image.pixel(image.width() - 2, 2)).lightness();
            int contrast = 0;
            for (int y = 0; y < image.height(); ++y)
                for (int x = 0; x < image.width(); ++x)
                    contrast = qMax(contrast, qAbs(QColor(image.pixel(x, y)).lightness() - background));
            QVERIFY2(contrast > 110, qPrintable(QStringLiteral("%1: contrast %2").arg(Theme::key(id)).arg(contrast)));
        }
        QApplication::setPalette(before, "QMenuBar");
        Theme::instance().apply(Theme::Classic);
    }

    void darkPageSwitchesBothWays()
    {
        QString error;
        QVERIFY2(LokEngine::instance().start(&error), qPrintable(error));
        // start() writes the dark scheme into the profile.
        const QString xml = ProfileConfig::read(LokEngine::profileDir());
        // LibreOffice may rewrite the file when it starts (and escape the quotes), so look for the scheme by name.
        QStringList schemeLines;
        for (const QString &line : xml.split(QLatin1Char('\n')))
            if (line.contains(QStringLiteral("ColorScheme")))
                schemeLines << line.left(300);
        QVERIFY2(xml.contains(QStringLiteral("PENWRIGHT_DARK")) && xml.contains(QStringLiteral("DocColor")),
                 qPrintable(QStringLiteral("dark scheme missing from the profile; ColorScheme lines:\n") + schemeLines.join(QLatin1Char('\n'))));

        auto doc = LokDocument::open(QString(), &error);
        QVERIFY2(doc, qPrintable(error));
        for (const QChar ch : QStringLiteral("Dark page"))
            doc->postKey(LOK_KEYEVENT_KEYINPUT, ch.unicode(), 0);
        QVERIFY(QTest::qWaitFor([&] { return doc->state(QStringLiteral(".uno:ModifiedStatus")) == QLatin1String("true"); }, 15000));
        const auto render = [&] { return doc->render(QSize(256, 256), QRect(1500, 1500, 3000, 3000)); };
        QVERIFY2(lightness(render()) > 200, "a new page should start white");

        doc->setDarkPage(true);
        QVERIFY(LokEngine::instance().darkPages());
        QVERIFY2(QTest::qWaitFor([&] { return lightness(render()) < 60; }, 10000), "the page did not turn dark");

        doc->setDarkPage(false);
        QVERIFY2(QTest::qWaitFor([&] { return lightness(render()) > 200; }, 10000), "the page did not turn white again");
    }

    void cleanupTestCase() { LokEngine::instance().shutdown(); }
};

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    Themes test;
    const int rc = QTest::qExec(&test, argc, argv);
    fflush(nullptr);
    LokEngine::exitNow(rc);
}
#include "themes.moc"
