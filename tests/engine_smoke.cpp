// SPDX-License-Identifier: GPL-3.0-or-later
// End-to-end check of the LibreOffice engine layer: new document, typing,
// rendering, and saving to .odt, .docx and .txt, then reopening.
#include "lokcommands.h"
#include "lokdocument.h"
#include "lokengine.h"

#include <LibreOfficeKit/LibreOfficeKitEnums.h>

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QFile>
#include <QRegularExpression>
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

    /// Typing is queued in the engine, so "modified" can arrive before the last key does.
    /// Waits until the whole document reads @p text. It reads an export and leaves the selection
    /// alone: a Select All that lands between two queued keys makes the next key replace
    /// everything typed so far, and the text never comes right.
    static bool waitForText(LokDocument &doc, const QString &text)
    {
        QString actual;
        const bool ok = QTest::qWaitFor([&] {
            if (qEnvironmentVariableIsSet("OLD_POLL")) {
                doc.uno(".uno:SelectAll");
                QTest::qWait(30);
                actual = QString::fromUtf8(doc.selection("text/plain;charset=utf-8")).trimmed();
                return actual == text;
            }
            actual = LokCommands::plainText(&doc).trimmed();
            return actual == text;
        }, 6000);
        if (!ok)
            qWarning() << "The document reads" << actual << "instead of" << text;
        return ok;
    }

    static bool waitForModified(LokDocument &doc)
    {
        return QTest::qWaitFor([&] { return doc.state(QStringLiteral(".uno:ModifiedStatus")) == QLatin1String("true"); },
                               20000);
    }

private Q_SLOTS:
    void raceLongText()
    {
        QString error;
        auto doc = LokDocument::open(QString(), &error);
        QVERIFY2(doc, qPrintable(error));
        QString text;
        for (int i = 0; i < qMax(1, qEnvironmentVariableIntValue("RACE_WORDS")); ++i)
            text += QStringLiteral("Word%1 ").arg(i);
        text = text.trimmed();
        type(*doc, text);
        QVERIFY(waitForModified(*doc));
        QVERIFY(waitForText(*doc, text));
    }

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
        QVERIFY(waitForText(*doc, text));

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
        // Every ModifiedStatus report, with its time, for the failure message.
        QStringList history;
        QElapsedTimer clock;
        clock.start();
        connect(doc.get(), &LokDocument::stateChanged, this, [&](const QString &command, const QString &value) {
            if (command == QLatin1String(".uno:ModifiedStatus"))
                history << QStringLiteral("%1@%2ms").arg(value).arg(clock.elapsed());
        });
        type(*doc, QStringLiteral("Word users"));
        QVERIFY(waitForModified(*doc));
        QVERIFY(waitForText(*doc, QStringLiteral("Word users")));
        const QString docx = m_dir.filePath(QStringLiteral("inplace.docx"));
        history << QStringLiteral("save@%1ms").arg(clock.elapsed());
        QVERIFY2(doc->saveAs(docx, QStringLiteral("docx"), true, &error), qPrintable(error));
        const auto clean = [&] { return doc->state(QStringLiteral(".uno:ModifiedStatus")) == QLatin1String("false"); };
        QVERIFY2(QTest::qWaitFor(clean, 10000), qPrintable(history.join(QLatin1Char(' '))));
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
        QVERIFY(waitForText(*doc, QStringLiteral("Delete me")));
        doc->uno(".uno:SelectAll");
        QVERIFY(QTest::qWaitFor([&] { return !doc->selection("text/plain;charset=utf-8").isEmpty(); }, 5000));
        doc->uno(".uno:Delete"); // what the Cut action sends after copying to the clipboard
        doc->uno(".uno:SelectAll");
        QVERIFY(QTest::qWaitFor([&] { return doc->selection("text/plain;charset=utf-8").trimmed().isEmpty(); }, 5000));
    }

    void formattingCommands()
    {
        QString error;
        auto doc = LokDocument::open(QString(), &error);
        QVERIFY2(doc, qPrintable(error));
        const auto stateIs = [&](const char *cmd, const QString &value) {
            return QTest::qWaitFor([&] { return doc->state(QString::fromLatin1(cmd)) == value; }, 10000);
        };

        type(*doc, QStringLiteral("Styled text"));
        QVERIFY(waitForModified(*doc));
        QVERIFY(waitForText(*doc, QStringLiteral("Styled text")));
        const QStringList fonts = LokCommands::fontNames(doc.get());
        QVERIFY2(fonts.size() > 3, qPrintable(QStringLiteral("only %1 fonts: %2").arg(fonts.size()).arg(fonts.join(QStringLiteral(", ")))));
        QVERIFY(LokCommands::paragraphStyles(doc.get()).contains(QStringLiteral("Heading 1")));

        LokCommands::setParagraphStyle(doc.get(), QStringLiteral("Heading 2"));
        QVERIFY(stateIs(".uno:StyleApply", QStringLiteral("Heading 2")));

        doc->uno(".uno:SelectAll");
        LokCommands::setFont(doc.get(), QStringLiteral("DejaVu Sans"));
        QVERIFY(stateIs(".uno:CharFontName", QStringLiteral("DejaVu Sans")));
        LokCommands::setFontSize(doc.get(), 19);
        QVERIFY(stateIs(".uno:FontHeight", QStringLiteral("19")));
        LokCommands::setTextColor(doc.get(), QColor(0x12, 0x34, 0x56));
        QVERIFY(stateIs(".uno:Color", QString::number(0x123456)));
        QCOMPARE(LokCommands::colorFromState(QString::number(0x123456)), QColor(0x12, 0x34, 0x56));
        QVERIFY(!LokCommands::colorFromState(QStringLiteral("-1")).isValid());

        // Letter paper: 8.5 x 11 in is 12240 x 15840 twips.
        LokCommands::setPageSize(doc.get(), QSize(21590, 27940));
        QVERIFY(QTest::qWaitFor([&] {
            const auto pages = doc->pageRects();
            return !pages.isEmpty() && pages.first().size() == QSize(12240, 15840);
        }, 10000));

        // Margins: check what lands in the saved file.
        LokCommands::setMargins(doc.get(), 1270); // half an inch
        const QString fodt = m_dir.filePath(QStringLiteral("margins.fodt"));
        QString xml;
        const bool saved = QTest::qWaitFor([&] {
            if (!doc->saveAs(fodt, QStringLiteral("fodt"), false, &error))
                return false;
            xml = readText(fodt);
            return xml.contains(QStringLiteral("fo:margin-left=\"1.27cm\"")) || xml.contains(QStringLiteral("fo:margin-left=\"0.5in\""));
        }, 10000);
        QVERIFY2(saved,
                 qPrintable(QStringLiteral("page margin not saved as half an inch: ")
                            + QRegularExpression(QStringLiteral("<style:page-layout-properties[^>]*>")).match(xml).captured(0)));
    }

    void headingsAndJump()
    {
        QString error;
        auto doc = LokDocument::open(QString(), &error);
        QVERIFY2(doc, qPrintable(error));
        const QStringList titles = {QStringLiteral("Introduction"), QStringLiteral("Salt (and) Light?"), QStringLiteral("Closing")};
        const auto styleIs = [&](const QString &style) {
            return QTest::qWaitFor([&] { return doc->state(QStringLiteral(".uno:StyleApply")) == style; }, 10000);
        };
        const auto pressReturn = [&] {
            doc->postKey(LOK_KEYEVENT_KEYINPUT, 0, 1280);
            doc->postKey(LOK_KEYEVENT_KEYUP, 0, 1280);
        };
        // Key events and UNO commands travel separately, so wait for each step to land.
        for (const QString &t : titles) {
            LokCommands::setParagraphStyle(doc.get(), QStringLiteral("Heading 1"));
            QVERIFY(styleIs(QStringLiteral("Heading 1")));
            type(*doc, t);
            pressReturn(); // the paragraph after a heading is body text
            QVERIFY(QTest::qWaitFor([&] { return doc->state(QStringLiteral(".uno:StyleApply")) != QLatin1String("Heading 1"); }, 10000));
            type(*doc, QStringLiteral("Body text about ") + t);
            pressReturn();
            QTest::qWait(200);
        }
        QVERIFY(waitForModified(*doc));
        QTest::qWait(500);
        const auto heads = LokCommands::headings(doc.get());
        QCOMPARE(heads.size(), 3);
        for (int i = 0; i < 3; ++i) {
            QCOMPARE(heads[i].text, titles[i]);
            QCOMPARE(heads[i].level, 1);
        }
        // Exporting the outline must not count as an edit.
        doc->saveAs(m_dir.filePath(QStringLiteral("h.odt")), QStringLiteral("odt"), true);
        QVERIFY(QTest::qWaitFor([&] { return doc->state(QStringLiteral(".uno:ModifiedStatus")) == QLatin1String("false"); }, 10000));
        LokCommands::headings(doc.get());
        QTest::qWait(300);
        QCOMPARE(doc->state(QStringLiteral(".uno:ModifiedStatus")), QStringLiteral("false"));

        LokCommands::jumpToParagraph(doc.get(), titles[1]);
        doc->uno(".uno:EndOfParaSel");
        QVERIFY(QTest::qWaitFor([&] { return QString::fromUtf8(doc->selection("text/plain;charset=utf-8")).trimmed() == titles[1]; }, 10000));
    }

    void commandsGoToTheRightDocument()
    {
        // Two windows open: a command sent to one must not land in the other.
        QString error;
        auto first = LokDocument::open(QString(), &error);
        QVERIFY2(first, qPrintable(error));
        type(*first, QStringLiteral("First"));
        QVERIFY(waitForModified(*first));
        QVERIFY(waitForText(*first, QStringLiteral("First")));
        auto second = LokDocument::open(QString(), &error);
        QVERIFY2(second, qPrintable(error));
        type(*second, QStringLiteral("Second"));
        QVERIFY(waitForModified(*second));
        QVERIFY(waitForText(*second, QStringLiteral("Second")));

        first->uno(".uno:SelectAll");
        first->uno(".uno:Bold");
        const bool bold = QTest::qWaitFor([&] { return first->state(QStringLiteral(".uno:Bold")) == QLatin1String("true"); }, 10000);
        QVERIFY2(bold, qPrintable(QStringLiteral("Bold never reached the first document: first Bold=%1 selection='%2', second Bold=%3 selection='%4'; first %5; second %6")
                                      .arg(first->state(QStringLiteral(".uno:Bold")),
                                           QString::fromUtf8(first->selection("text/plain;charset=utf-8")),
                                           second->state(QStringLiteral(".uno:Bold")),
                                           QString::fromUtf8(second->selection("text/plain;charset=utf-8")),
                                           first->viewDebug(), second->viewDebug())));
        QTest::qWait(300);
        QVERIFY(second->state(QStringLiteral(".uno:Bold")) != QLatin1String("true"));
    }

    void lockFiles()
    {
        const QString doc = m_dir.filePath(QStringLiteral("locked.odt"));
        QVERIFY(!documentLock(doc));
        QFile lock(lockFilePath(doc));
        QVERIFY(lock.open(QIODevice::WriteOnly));
        lock.write(",ezra,thinkpad,11.12.2026 21:40,file:///home/ezra/.config/libreoffice/4;");
        lock.close();
        const auto info = documentLock(doc);
        QVERIFY(info);
        QCOMPARE(info->user, QStringLiteral("ezra"));
        QCOMPARE(info->host, QStringLiteral("thinkpad"));
        QCOMPARE(info->since, QStringLiteral("11.12.2026 21:40"));
        QVERIFY(removeDocumentLock(doc));
        QVERIFY(!documentLock(doc));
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
    LokEngine::exitNow(rc);
}
#include "engine_smoke.moc"
