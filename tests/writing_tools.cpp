// SPDX-License-Identifier: GPL-3.0-or-later
// Spelling, grammar and thesaurus through the engine, with a stand-in LanguageTool server.
#include "lokcommands.h"
#include "lokdocument.h"
#include "lokengine.h"
#include "thesaurus.h"
#include "unoargs.h"
#include "writingtools.h"

#include <LibreOfficeKit/LibreOfficeKitEnums.h>

#include <QCoreApplication>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalSpy>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTest>
#include <QUrlQuery>
#include <cstdio>
#include <cstdlib>

/// Answers LanguageTool's /v2/check like the real server would for one rule:
/// "He go" is flagged with the suggestion "goes".
class FakeLanguageTool : public QTcpServer
{
public:
    int checks = 0;
    QStringList texts; // what LibreOffice sent to be checked, for failure messages

    FakeLanguageTool()
    {
        connect(this, &QTcpServer::newConnection, this, [this] {
            while (QTcpSocket *socket = nextPendingConnection()) {
                auto buffer = std::make_shared<QByteArray>();
                connect(socket, &QTcpSocket::readyRead, socket, [this, socket, buffer] {
                    buffer->append(socket->readAll());
                    const int headerEnd = buffer->indexOf("\r\n\r\n");
                    if (headerEnd < 0)
                        return;
                    int length = 0;
                    for (const QByteArray &line : buffer->left(headerEnd).split('\n')) {
                        if (line.toLower().startsWith("content-length:"))
                            length = line.mid(15).trimmed().toInt();
                    }
                    if (buffer->size() < headerEnd + 4 + length)
                        return;
                    respond(socket, buffer->left(headerEnd), buffer->mid(headerEnd + 4, length));
                    buffer->clear();
                });
                connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
            }
        });
    }

private:
    void respond(QTcpSocket *socket, const QByteArray &head, const QByteArray &body)
    {
        QJsonObject reply;
        if (head.startsWith("POST") && head.contains("/check")) {
            ++checks;
            const QString text = QUrlQuery(QString::fromUtf8(body).replace(QLatin1Char('+'), QLatin1Char(' ')))
                                     .queryItemValue(QStringLiteral("text"), QUrl::FullyDecoded);
            texts.append(text);
            QJsonArray matches;
            const int at = text.indexOf(QStringLiteral("He go "));
            if (at >= 0) {
                matches.append(QJsonObject{
                    {QStringLiteral("message"), QStringLiteral("The verb does not agree with the subject.")},
                    {QStringLiteral("shortMessage"), QStringLiteral("Agreement")},
                    {QStringLiteral("offset"), at + 3},
                    {QStringLiteral("length"), 2},
                    {QStringLiteral("replacements"), QJsonArray{QJsonObject{{QStringLiteral("value"), QStringLiteral("goes")}}}},
                    {QStringLiteral("rule"), QJsonObject{{QStringLiteral("id"), QStringLiteral("HE_VERB_AGR")},
                                                         {QStringLiteral("description"), QStringLiteral("Agreement")},
                                                         {QStringLiteral("issueType"), QStringLiteral("grammar")}}},
                });
            }
            reply.insert(QStringLiteral("matches"), matches);
        }
        const QByteArray json = QJsonDocument(reply).toJson(QJsonDocument::Compact);
        socket->write("HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nContent-Length: " + QByteArray::number(json.size())
                      + "\r\nConnection: keep-alive\r\n\r\n" + json);
    }
};

class WritingToolsTest : public QObject
{
    Q_OBJECT

private:
    FakeLanguageTool m_languageTool;

    static void type(LokDocument &doc, const QString &text)
    {
        for (const QChar ch : text) {
            doc.postKey(LOK_KEYEVENT_KEYINPUT, ch.unicode(), 0);
            doc.postKey(LOK_KEYEVENT_KEYUP, ch.unicode(), 0);
        }
    }

    static std::unique_ptr<LokDocument> newDocument(const QString &text)
    {
        QString error;
        auto doc = LokDocument::open(QString(), &error);
        if (!doc)
            return doc;
        doc->setVisibleArea(QRect(0, 0, 12240, 15840));
        type(*doc, text);
        // Keys are queued: wait until all of them have landed before moving the cursor around.
        // Read an export: polling with commands can lose a queued key (see engine_smoke).
        if (!QTest::qWaitFor([&] { return LokCommands::plainText(doc.get()).trimmed() == text.trimmed(); }, 20000))
            return nullptr;
        doc->uno(".uno:GoToStartOfDoc");
        return doc;
    }

    static QString documentText(LokDocument &doc)
    {
        doc.uno(".uno:SelectAll");
        QString text;
        (void)QTest::qWaitFor([&] {
            text = QString::fromUtf8(doc.selection("text/plain;charset=utf-8")).trimmed();
            return !text.isEmpty();
        }, 5000);
        doc.uno(".uno:GoToStartOfDoc");
        return text;
    }

    /// Right-clicks word number @p index (0 = first) and returns the context menu the engine sends.
    static QJsonArray menuForWord(LokDocument &doc, int index)
    {
        QRect cursor;
        QObject guard;
        QObject::connect(&doc, &LokDocument::cursorMoved, &guard, [&](const QRect &r) { cursor = r; });
        // LibreOffice merges cursor reports, and says nothing when the cursor ends up where it
        // was. Let the jump to the start be reported by itself, so that a second visit to the
        // same word is reported too.
        doc.uno(".uno:GoToStartOfDoc");
        (void)QTest::qWaitFor([&] { return !cursor.isNull(); }, 300);
        cursor = {};
        for (int i = 0; i < index; ++i)
            doc.uno(".uno:GoToNextWord");
        doc.uno(".uno:GoRight"); // inside the word, so its start is a cursor move away
        QTest::qWait(300);
        if (cursor.isNull())
            return {};
        QSignalSpy menus(&doc, &LokDocument::contextMenuRequested);
        const QPoint at(cursor.x(), cursor.center().y());
        doc.postMouse(LOK_MOUSEEVENT_MOUSEBUTTONDOWN, at, 1, 4 /* right */, 0);
        doc.postMouse(LOK_MOUSEEVENT_MOUSEBUTTONUP, at, 1, 4, 0);
        if (!menus.wait(5000))
            return {};
        return menus.first().first().toJsonArray();
    }

    /// Retries until the background checker has marked the word (or 15 s pass).
    static QJsonArray waitForMenu(LokDocument &doc, int index, const std::function<bool(const QJsonArray &)> &good)
    {
        QJsonArray menu;
        int tries = 0;
        int menus = 0;
        const bool ok = QTest::qWaitFor([&] {
            menu = menuForWord(doc, index);
            ++tries;
            menus += menu.isEmpty() ? 0 : 1;
            return good(menu);
        }, 15000);
        if (!ok)
            qWarning() << "right-clicked word" << index << tries << "times and got" << menus << "menus, none of them the right one";
        return menu;
    }

    static bool hasCommand(const QJsonArray &menu, const QString &command)
    {
        for (const QJsonValue &v : menu) {
            const QJsonObject o = v.toObject();
            if (o.value(QStringLiteral("command")).toString() == command
                || hasCommand(o.value(QStringLiteral("menu")).toArray(), command))
                return true;
        }
        return false;
    }

private Q_SLOTS:
    void initTestCase()
    {
        QVERIFY(m_languageTool.listen(QHostAddress::LocalHost));
        WritingTools::Settings settings;
        settings.grammar = true;
        settings.languageToolUrl = QStringLiteral("http://127.0.0.1:%1").arg(m_languageTool.serverPort());
        LokEngine::instance().setWritingSettings(settings);
        QString error;
        QVERIFY2(LokEngine::instance().start(&error), qPrintable(error));
        QVERIFY2(!WritingTools::bundledDictionary().isEmpty(), "the bundled dictionary was not found");
        QVERIFY2(!WritingTools::biblicalWordList().isEmpty(), "the biblical word list was not found");
    }

    void profileSetupMergesAndRepeats()
    {
        QTemporaryDir dir;
        QDir().mkpath(dir.filePath(QStringLiteral("user")));
        QFile reg(dir.filePath(QStringLiteral("user/registrymodifications.xcu")));
        QVERIFY(reg.open(QIODevice::WriteOnly));
        reg.write("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<oor:items xmlns:oor=\"http://openoffice.org/2001/registry\">\n"
                  "<item oor:path=\"/org.openoffice.Office.Common/Misc\"><prop oor:name=\"FirstRun\" oor:op=\"fuse\"><value>false</value></prop></item>\n"
                  "<item oor:path=\"/org.openoffice.Office.Linguistic/General/DictionaryList\"><prop oor:name=\"ActiveDictionaries\" oor:op=\"fuse\">"
                  "<value><it>standard.dic</it><it>mine.dic</it></value></prop></item>\n</oor:items>\n");
        reg.close();

        WritingTools::Settings settings;
        settings.languageToolUrl = QStringLiteral("http://example.org:9000/");
        QVERIFY(WritingTools::prepareProfile(dir.path(), settings));
        QVERIFY(WritingTools::prepareProfile(dir.path(), settings));
        QVERIFY(reg.open(QIODevice::ReadOnly));
        const QString xml = QString::fromUtf8(reg.readAll());
        QCOMPARE(xml.count(QStringLiteral("oor:name=\"BaseURL\"")), 1);
        QCOMPARE(xml.count(QStringLiteral("Penwright_en_US_large")), 1);
        QCOMPARE(xml.count(QStringLiteral("ActiveDictionaries")), 1);
        QVERIFY(xml.contains(QStringLiteral("<value>http://example.org:9000/v2</value>")));
        QVERIFY(xml.contains(QStringLiteral("FirstRun"))); // LibreOffice's own settings survive
        QVERIFY(xml.contains(QStringLiteral("<it>mine.dic</it>")));
        QVERIFY(xml.contains(QStringLiteral("<it>penwright-biblical.dic</it>")));
        QVERIFY(xml.contains(QStringLiteral("LanguageToolGrammarChecker")));

        QFile biblical(dir.filePath(QStringLiteral("user/wordbook/penwright-biblical.dic")));
        QVERIFY(biblical.open(QIODevice::ReadOnly));
        const QString words = QString::fromUtf8(biblical.readAll());
        QVERIFY(words.startsWith(QStringLiteral("OOoUserDict1\n")));
        QVERIFY(words.contains(QStringLiteral("\nNebuchadrezzar\n")) || words.contains(QStringLiteral("\nZaphnathpaaneah\n")));
    }

    void personalDictionary()
    {
        QTemporaryDir dir;
        QVERIFY(WritingTools::addToPersonalDictionary(dir.path(), QStringLiteral("Zwingli")));
        QVERIFY(WritingTools::addToPersonalDictionary(dir.path(), QStringLiteral("apologetics")));
        QVERIFY(WritingTools::addToPersonalDictionary(dir.path(), QStringLiteral("Zwingli")));
        QVERIFY(!WritingTools::addToPersonalDictionary(dir.path(), QStringLiteral("  ")));
        QFile f(WritingTools::personalDictionaryPath(dir.path()));
        QVERIFY(f.open(QIODevice::ReadOnly));
        QCOMPARE(QString::fromUtf8(f.readAll()),
                 QStringLiteral("OOoUserDict1\nlang: <none>\ntype: positive\n---\napologetics\nZwingli\n"));
    }

    void contextMenuCleanup()
    {
        const QJsonArray raw = QJsonDocument::fromJson(R"([
            {"text": "The verb is wrong.", "type": "command", "command": ".uno:None", "enabled": "true"},
            {"type": "separator"},
            {"text": "~Cut", "type": "command", "command": ".uno:Cut", "enabled": "false"},
            {"text": "~Paste", "type": "command", "command": ".uno:Paste", "enabled": "true"},
            {"type": "separator"},
            {"type": "separator"},
            {"text": "~Spelling...", "type": "command", "command": ".uno:SpellingAndGrammarDialog", "enabled": "true"},
            {"text": "Paste ~Special", "type": "menu", "command": ".uno:PasteSpecialMenu", "menu": [
                {"text": "~More Options...", "type": "command", "command": ".uno:PasteSpecial", "enabled": "true"}]},
            {"text": "Synony~ms", "type": "menu", "command": ".uno:ThesaurusFromContext", "menu": [
                {"text": "speedy", "type": "command", "command": ".uno:ThesaurusFromContext?WordReplace:string=speedy", "enabled": "true"},
                {"text": "~Thesaurus...", "type": "command", "command": ".uno:ThesaurusDialog", "enabled": "true"}]},
            {"type": "separator"}
        ])").array();
        const QJsonArray menu = LokCommands::cleanContextMenu(raw);
        QStringList shape;
        for (const QJsonValue &v : menu) {
            const QJsonObject o = v.toObject();
            shape << o.value(QStringLiteral("type")).toString() + QLatin1Char(':') + o.value(QStringLiteral("text")).toString();
        }
        QCOMPARE(shape, (QStringList{QStringLiteral("info:The verb is wrong."), QStringLiteral("separator:"),
                                     QStringLiteral("command:Paste"), QStringLiteral("separator:"), QStringLiteral("menu:Synonyms")}));
        QCOMPARE(menu.last().toObject().value(QStringLiteral("menu")).toArray().size(), 1);
        QVERIFY(!LokCommands::isSpellingMenu(raw));
    }

    void thesaurusLookup()
    {
        Thesaurus thesaurus;
        if (!thesaurus.open())
            QSKIP("No MyThes thesaurus installed (Arch: mythes-en, Debian/Ubuntu: mythes-en-us)");
        const auto meanings = thesaurus.lookup(QStringLiteral("Quick"));
        QVERIFY(!meanings.isEmpty());
        QStringList all;
        for (const auto &m : meanings)
            all += m.synonyms;
        QVERIFY(all.contains(QStringLiteral("speedy")));
        QVERIFY(!all.join(QLatin1Char(' ')).contains(QStringLiteral("(similar term)")));
        QVERIFY(thesaurus.lookup(QStringLiteral("qwzxv")).isEmpty());
    }

    void spellingUsesBundledAndBiblicalWords()
    {
        // "doomscrolling" is only in the 2026 large dictionary; "Zaphnathpaaneah" only in the biblical list.
        auto doc = newDocument(QStringLiteral("Zaphnathpaaneah doomscrolling wrold here."));
        QVERIFY(doc);
        const QJsonArray wrong = waitForMenu(*doc, 2, [](const QJsonArray &m) { return LokCommands::isSpellingMenu(m); });
        QVERIFY2(LokCommands::isSpellingMenu(wrong), "a misspelled word got no spelling suggestions");
        QVERIFY(hasCommand(wrong, QStringLiteral(".uno:SpellCheckApplySuggestion?ApplyRule:string=Spelling_world")));
        const QJsonArray biblical = menuForWord(*doc, 0);
        QVERIFY2(!biblical.isEmpty(), "no context menu for the first word");
        QVERIFY2(!LokCommands::isSpellingMenu(biblical), "a biblical name was marked as misspelled");
        const QJsonArray modern = menuForWord(*doc, 1);
        QVERIFY2(!modern.isEmpty(), "no context menu for the second word");
        QVERIFY2(!LokCommands::isSpellingMenu(modern), "a word from the 2026 dictionary was marked as misspelled");

        // Picking a suggestion from the menu fixes the word.
        menuForWord(*doc, 2);
        doc->uno(".uno:SpellCheckApplySuggestion?ApplyRule:string=Spelling_world");
        QVERIFY(QTest::qWaitFor([&] { return documentText(*doc) == QLatin1String("Zaphnathpaaneah doomscrolling world here."); }, 5000));
    }

    void ignoreAllAndWordAtCursor()
    {
        auto doc = newDocument(QStringLiteral("Penwrightish words."));
        QVERIFY(doc);
        QVERIFY(LokCommands::isSpellingMenu(waitForMenu(*doc, 0, [](const QJsonArray &m) { return LokCommands::isSpellingMenu(m); })));

        // What "Add to Dictionary" does with the running engine.
        doc->uno(".uno:SpellCheckIgnoreAll", UnoArgs::build({UnoArgs::string(QStringLiteral("Type"), QStringLiteral("Spelling"))}));
        QString word;
        bool done = false;
        LokCommands::wordAtCursor(doc.get(), [&](const QString &w) { word = w; done = true; });
        QVERIFY(QTest::qWaitFor([&] { return done; }, 5000));
        QCOMPARE(word, QStringLiteral("Penwrightish"));
        QVERIFY(QTest::qWaitFor([&] {
            const QJsonArray menu = menuForWord(*doc, 0);
            return !menu.isEmpty() && !LokCommands::isSpellingMenu(menu);
        }, 10000));
    }

    void grammarComesFromLanguageTool()
    {
#ifdef Q_OS_WIN
        QSKIP("The Windows build doesn't ship LanguageTool");
#endif
        auto doc = newDocument(QStringLiteral("Yesterday he walked. He go to the store."));
        QVERIFY(doc);
        const auto grammar = [](const QJsonArray &m) {
            return hasCommand(m, QStringLiteral(".uno:SpellCheckApplySuggestion?ApplyRule:string=Grammar_goes"));
        };
        const QJsonArray menu = waitForMenu(*doc, 5, grammar);
        QVERIFY2(m_languageTool.checks > 0, "LibreOffice never asked the LanguageTool server");
        QVERIFY2(grammar(menu), qPrintable(QStringLiteral("the grammar suggestion did not reach the context menu; LibreOffice sent: [%1]")
                                               .arg(m_languageTool.texts.join(QStringLiteral("] [")))));
        const QJsonArray clean = LokCommands::cleanContextMenu(menu);
        QCOMPARE(clean.first().toObject().value(QStringLiteral("type")).toString(), QStringLiteral("info"));
        QCOMPARE(clean.first().toObject().value(QStringLiteral("text")).toString(),
                 QStringLiteral("The verb does not agree with the subject."));
    }

    void thesaurusReplacesWordAtCursor()
    {
        if (Thesaurus::findDefault().isEmpty())
            QSKIP("No MyThes thesaurus installed (Arch: mythes-en, Debian/Ubuntu: mythes-en-us)");
        auto doc = newDocument(QStringLiteral("A quick reply."));
        QVERIFY(doc);
        doc->uno(".uno:GoToStartOfDoc");
        doc->uno(".uno:GoToNextWord");
        doc->uno(".uno:GoRight");
        LokCommands::replaceWordAtCursor(doc.get(), QStringLiteral("speedy"));
        QVERIFY(QTest::qWaitFor([&] { return documentText(*doc) == QLatin1String("A speedy reply."); }, 5000));
    }

    void cleanupTestCase() { LokEngine::instance().shutdown(); }
};

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    WritingToolsTest test;
    const int rc = QTest::qExec(&test, argc, argv);
    fflush(nullptr);
    LokEngine::exitNow(rc);
}

#include "writing_tools.moc"
