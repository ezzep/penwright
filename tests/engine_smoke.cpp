// SPDX-License-Identifier: GPL-3.0-or-later
// End-to-end check of the LibreOffice engine layer: new document, typing,
// rendering, and saving to .odt, .docx and .txt, then reopening.
#include "lokdocument.h"
#include "lokengine.h"

#include <LibreOfficeKit/LibreOfficeKitEnums.h>

#include <QCoreApplication>
#include <QFile>
#include <cstdio>
#include <cstdlib>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

class EngineSmoke : public QObject
{
    Q_OBJECT

private:
    QTemporaryDir m_dir;

    static QString readText(const QString &path)
    {
        QFile f(path);
        if (!f.open(QIODevice::ReadOnly))
            return {};
        return QString::fromUtf8(f.readAll());
    }

    static void type(LokDocument &doc, const QString &text)
    {
        for (const QChar ch : text) {
            doc.postKey(LOK_KEYEVENT_KEYINPUT, ch.unicode(), 0);
            doc.postKey(LOK_KEYEVENT_KEYUP, ch.unicode(), 0);
        }
    }

    static bool waitForModified(LokDocument &doc)
    {
        return QTest::qWaitFor([&] { return doc.state(QStringLiteral(".uno:ModifiedStatus")) == QLatin1String("true"); },
                               20000);
    }

private Q_SLOTS:
    void initTestCase()
    {
        QVERIFY(m_dir.isValid());
        QString error;
        QVERIFY2(LokEngine::instance().start(&error), qPrintable(error));
        qInfo() << "LibreOffice" << LokEngine::instance().version() << "from" << LokEngine::programDir();
    }

    void rectParsing()
    {
        QCOMPARE(parseLokRect("10, 20, 30, 40"), QRect(10, 20, 30, 40));
        QVERIFY(parseLokRect("EMPTY").isNull());
        QCOMPARE(parseLokRect(R"({"viewId":0,"rectangle":"1, 2, 3, 4"})"), QRect(1, 2, 3, 4));
        QCOMPARE(parseLokRects("1, 2, 3, 4; 5, 6, 7, 8").size(), 2);
        QVERIFY(parseLokRects("").isEmpty());
    }

    void typeRenderSaveReopen()
    {
        QString error;
        auto doc = LokDocument::open(QString(), &error);
        QVERIFY2(doc, qPrintable(error));
        QVERIFY(doc->documentSize().width() > 0);
        QVERIFY(doc->pageCount() >= 1);

        const QString text = QStringLiteral("Blessed are the meek");
        type(*doc, text);
        QVERIFY2(waitForModified(*doc), "typing never marked the document modified");

        // Bold the line through a UNO command, as the toolbar does.
        doc->uno(".uno:SelectAll");
        doc->uno(".uno:Bold");
        QVERIFY(QTest::qWaitFor([&] { return doc->state(QStringLiteral(".uno:Bold")) == QLatin1String("true"); }, 10000));

        // Copy as plain text, the same path the Copy action uses.
        QCOMPARE(QString::fromUtf8(doc->selection("text/plain;charset=utf-8")).trimmed(), text);

        // The first page should render with real ink on it, not a blank tile.
        const QImage tile = doc->render(QSize(512, 512), QRect(0, 0, 7680, 7680));
        QVERIFY(!tile.isNull());
        QSet<QRgb> colors;
        for (int y = 0; y < tile.height(); y += 4)
            for (int x = 0; x < tile.width(); x += 4)
                colors.insert(tile.pixel(x, y));
        QVERIFY2(colors.size() > 2, "rendered tile is blank");
        tile.save(m_dir.filePath(QStringLiteral("tile.png")));

        const QString odt = m_dir.filePath(QStringLiteral("smoke.odt"));
        const QString docx = m_dir.filePath(QStringLiteral("smoke.docx"));
        const QString pdf = m_dir.filePath(QStringLiteral("smoke.pdf"));
        QVERIFY2(doc->saveAs(odt, QStringLiteral("odt"), true, &error), qPrintable(error));
        QVERIFY(QTest::qWaitFor([&] { return doc->state(QStringLiteral(".uno:ModifiedStatus")) == QLatin1String("false"); }, 10000));
        QVERIFY2(doc->saveAs(docx, QStringLiteral("docx"), false, &error), qPrintable(error));
        QVERIFY2(doc->saveAs(pdf, QStringLiteral("pdf"), false, &error), qPrintable(error));
        QVERIFY(QFileInfo(odt).size() > 0);
        QVERIFY(QFileInfo(docx).size() > 0);
        QVERIFY(readText(pdf).startsWith(QStringLiteral("%PDF")));
        doc.reset();

        for (const QString &path : {odt, docx}) {
            auto reopened = LokDocument::open(path, &error);
            QVERIFY2(reopened, qPrintable(error));
            const QString txt = path + QStringLiteral(".txt");
            QVERIFY2(reopened->saveAs(txt, QStringLiteral("txt"), false, &error), qPrintable(error));
            QVERIFY2(readText(txt).contains(text), qPrintable(path));
        }
    }

    void saveDocxInPlaceClearsModified()
    {
        QString error;
        auto doc = LokDocument::open(QString(), &error);
        QVERIFY2(doc, qPrintable(error));
        type(*doc, QStringLiteral("Word users"));
        QVERIFY(waitForModified(*doc));
        const QString docx = m_dir.filePath(QStringLiteral("inplace.docx"));
        QVERIFY2(doc->saveAs(docx, QStringLiteral("docx"), true, &error), qPrintable(error));
        const auto clean = [&] { return doc->state(QStringLiteral(".uno:ModifiedStatus")) == QLatin1String("false"); };
        QVERIFY(QTest::qWaitFor(clean, 10000));
        // Edit again with formatting, as a user would, then save in place once more.
        doc->uno(".uno:SelectAll");
        doc->uno(".uno:Bold");
        QVERIFY(waitForModified(*doc));
        QVERIFY2(doc->saveAs(docx, QStringLiteral("docx"), true, &error), qPrintable(error));
        QVERIFY(QTest::qWaitFor(clean, 10000));
        QTest::qWait(1000);
        QVERIFY2(clean(), "document turned modified again after saving");
    }

    void cutDeletesSelection()
    {
        QString error;
        auto doc = LokDocument::open(QString(), &error);
        QVERIFY2(doc, qPrintable(error));
        type(*doc, QStringLiteral("Delete me"));
        QVERIFY(waitForModified(*doc));
        doc->uno(".uno:SelectAll");
        QVERIFY(QTest::qWaitFor([&] { return !doc->selection("text/plain;charset=utf-8").isEmpty(); }, 5000));
        doc->uno(".uno:Delete"); // what the Cut action sends after copying to the clipboard
        doc->uno(".uno:SelectAll");
        QVERIFY(QTest::qWaitFor([&] { return doc->selection("text/plain;charset=utf-8").trimmed().isEmpty(); }, 5000));
    }

    void missingFileFails()
    {
        QString error;
        QVERIFY(!LokDocument::open(m_dir.filePath(QStringLiteral("nope.odt")), &error));
        QVERIFY(!error.isEmpty());
    }

    void cleanupTestCase()
    {
        LokEngine::instance().shutdown();
    }
};

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    EngineSmoke test;
    const int rc = QTest::qExec(&test, argc, argv);
    // LibreOffice's static destructors crash if they run after the engine is shut down,
    // so leave without running them (the same as the app does).
    fflush(nullptr);
    std::_Exit(rc);
}
#include "engine_smoke.moc"
