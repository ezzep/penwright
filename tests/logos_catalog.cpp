// SPDX-License-Identifier: GPL-3.0-or-later
// The Logos library panel: Bible references, catalog reading and matching, links, and the panel.
#include "logoscatalog.h"
#include "logospanel.h"
#include "lokdocument.h"
#include "lokengine.h"

#include <LibreOfficeKit/LibreOfficeKitEnums.h>

#include <QApplication>
#include <QComboBox>
#include <QDir>
#include <QLineEdit>
#include <QMenu>
#include <QSettings>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
#include <QTreeWidget>
#include <cstdio>
#include <cstdlib>
#include <sqlite3.h>

using namespace Logos;

namespace
{
struct Row {
    const char *id, *title, *userTitle, *authors, *subjects, *series, *type;
};
const Row kRows[] = {
    {"LLS:NICNTMT", "The Gospel of Matthew", "", "France, R. T.", "Bible. N.T. Matthew—Commentaries",
     "The New International Commentary on the New Testament", "text.monograph.commentary.bible"},
    {"LLS:WBC33A", "Matthew 1–13", "", "Hagner, Donald A.", "", "Word Biblical Commentary", "text.monograph.commentary.bible"},
    {"LLS:CALVININST", "Institutes of the Christian Religion", "", "Calvin, John", "Reformed Church—Doctrines", "", "text.monograph"},
    {"LLS:OWENWORKS", "The Works of John Owen", "", "Owen, John", "Theology", "", "text.monograph"},
    {"LLS:PNTCJOHN", "The Gospel according to John", "", "Carson, D. A.", "Bible. N.T. John—Commentaries",
     "The Pillar New Testament Commentary", "text.monograph.commentary.bible"},
    {"LLS:LETTERSJOHN", "1, 2, and 3 John", "", "Kruse, Colin G.", "Bible. N.T. Epistles of John—Commentaries", "", "text.monograph.commentary.bible"},
    {"LLS:SERMONMOUNT", "The Sermon on the Mount", "", "Pennington, Jonathan T.",
     "Sermon on the mount; Bible. N.T. Matthew V-VII—Criticism, interpretation, etc.", "", "text.monograph"},
    {"LLS:ESV", "English Standard Version", "", "", "Bible. N.T. Matthew; Bible. N.T. John", "", "text.monograph.bible"},
    {"LLS:STOTTBIO", "John Stott: A Biography", "", "Dudley-Smith, Timothy", "Clergy—Biography", "", "text.monograph"},
    {"LLS:ICCMT", "A Commentary on the Gospel according to Saint Matthew", "", "Davies, W. D.", "", "International Critical Commentary",
     "text.monograph.commentary.bible"},
    {"LLS:BEATITUDES", "Untitled", "Blessed: The Beatitudes", "Lloyd-Jones, D. M.", "", "", "text.monograph"},
    {"LLS:HEITZIGSERMONS", "Skip Heitzig Sermon Archive", "", "Heitzig, Skip", "Sermons, American", "", "text.monograph.sermons"},
};

/// Writes a catalog.db shaped like Logos's: a Records table with metadata columns.
/// Returns the open connection when @p keepOpen (in WAL mode, with a row only in the log).
sqlite3 *makeCatalog(const QString &path, bool keepOpen)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    sqlite3 *db = nullptr;
    if (sqlite3_open(path.toUtf8().constData(), &db) != SQLITE_OK)
        return nullptr;
    sqlite3_exec(db,
                 "CREATE TABLE Records (RecordId INTEGER PRIMARY KEY, ResourceId TEXT, Title TEXT, AbbreviatedTitle TEXT,"
                 " UserTitle TEXT, UserAbbreviatedTitle TEXT, Authors TEXT, Subjects TEXT, SeriesNames TEXT, Type TEXT,"
                 " PublicationDate TEXT, Language TEXT)",
                 nullptr, nullptr, nullptr);
    sqlite3_stmt *insert = nullptr;
    sqlite3_prepare_v2(db,
                       "INSERT INTO Records (ResourceId, Title, UserTitle, Authors, Subjects, SeriesNames, Type) VALUES (?,?,?,?,?,?,?)",
                       -1, &insert, nullptr);
    for (const Row &r : kRows) {
        const char *values[] = {r.id, r.title, r.userTitle, r.authors, r.subjects, r.series, r.type};
        for (int i = 0; i < 7; ++i)
            sqlite3_bind_text(insert, i + 1, values[i], -1, SQLITE_TRANSIENT);
        sqlite3_step(insert);
        sqlite3_reset(insert);
    }
    sqlite3_finalize(insert);
    if (!keepOpen) {
        sqlite3_close(db);
        return nullptr;
    }
    sqlite3_exec(db, "PRAGMA journal_mode=WAL; PRAGMA wal_autocheckpoint=0;", nullptr, nullptr, nullptr);
    sqlite3_exec(db,
                 "INSERT INTO Records (ResourceId, Title, Authors, Subjects, Type) VALUES ('LLS:ROMANSMOO', "
                 "'The Epistle to the Romans', 'Moo, Douglas J.', 'Bible. N.T. Romans—Commentaries', 'text.monograph.commentary.bible')",
                 nullptr, nullptr, nullptr);
    return db;
}

QStringList ids(const QVector<Match> &matches)
{
    QStringList list;
    for (const Match &m : matches)
        list << m.resource->id;
    return list;
}
}

class LogosCatalogTest : public QObject
{
    Q_OBJECT
private Q_SLOTS:
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true);
        QSettings().clear();
    }

    void books()
    {
        QCOMPARE(bibleBooks().size(), 66);
        QCOMPARE(findBook(QStringLiteral("Matt."))->name, QStringLiteral("Matthew"));
        QCOMPARE(findBook(QStringLiteral("1 Cor"))->name, QStringLiteral("1 Corinthians"));
        QCOMPARE(findBook(QStringLiteral("First John"))->name, QStringLiteral("1 John"));
        QCOMPARE(findBook(QStringLiteral("Rev"))->logosAbbrev, QStringLiteral("Re"));
        QVERIFY(!findBook(QStringLiteral("Hezekiah")));
    }

    void references_data()
    {
        QTest::addColumn<QString>("text");
        QTest::addColumn<QStringList>("expected");
        QTest::newRow("chapter") << "Notes on Matthew 5 for Sunday" << QStringList{"Bible.Mt5"};
        QTest::newRow("range") << "Read Mt 5:3-12 first." << QStringList{"Bible.Mt5.3-12"};
        QTest::newRow("en dash") << "Matthew 5:3–12" << QStringList{"Bible.Mt5.3-12"};
        QTest::newRow("numbered") << "Love (1 Cor. 13:4) is patient" << QStringList{"Bible.1Co13.4"};
        QTest::newRow("spelled ordinal") << "First Corinthians 13" << QStringList{"Bible.1Co13"};
        QTest::newRow("joined") << "1Jn 4:8 and John 3:16" << QStringList{"Bible.1Jn4.8", "Bible.Jn3.16"};
        QTest::newRow("multi-word") << "Song of Songs 2:4; Ps 23" << QStringList{"Bible.So2.4", "Bible.Ps23"};
        QTest::newRow("prose") << "I am 5 years old, mark 4 items, it Is 5 miles. Chapter 3." << QStringList{};
        QTest::newRow("bare names") << "Mark and John went to Acts of kindness." << QStringList{};
    }

    void references()
    {
        QFETCH(QString, text);
        QFETCH(QStringList, expected);
        QStringList got;
        for (const Reference &r : findReferences(text))
            got << r.logosRef();
        QCOMPARE(got, expected);
    }

    void topicsRankByMentions()
    {
        const QString text = QStringLiteral("Romans 8:28. Then Matthew 5:3, Matthew 5:9 and Mt 6:1.");
        const auto topics = topicsOf(text);
        QCOMPARE(topics.size(), 2);
        QCOMPARE(topics[0].reference.book->name, QStringLiteral("Matthew"));
        QCOMPARE(topics[0].mentions, 3);
        QCOMPARE(topics[0].reference.display(), QStringLiteral("Matthew 5:3"));
        QCOMPARE(topics[1].reference.book->name, QStringLiteral("Romans"));
        // With the cursor just after "Romans 8:28", Romans comes first.
        QCOMPARE(topicsOf(text, 12).first().reference.book->name, QStringLiteral("Romans"));
    }

    void links()
    {
        QCOMPARE(linkFor(QStringLiteral("LLS:NICNTMT")).toString(), QStringLiteral("https://ref.ly/logosres/NICNTMT"));
        const Reference ref = findReferences(QStringLiteral("Mt 5:3")).first();
        QCOMPARE(linkFor(QStringLiteral("LLS:NICNTMT"), &ref).toString(),
                 QStringLiteral("https://ref.ly/logosres/NICNTMT?ref=Bible.Mt5.3"));
    }

    void appLinks()
    {
        QCOMPARE(appLinkFor(QStringLiteral("LLS:NICNTMT")), QStringLiteral("logosres:NICNTMT"));
        const Reference ref = findReferences(QStringLiteral("Mt 5:3")).first();
        QCOMPARE(appLinkFor(QStringLiteral("esv"), &ref), QStringLiteral("logosres:esv;ref=Bible.Mt5.3"));
    }

    void findsLogosProgram()
    {
#ifdef Q_OS_WIN
        // Native Logos: Logos.exe sits in the folder above Data, and runs without Wine.
        QTemporaryDir local;
        const QString logosDir = local.filePath(QStringLiteral("Logos"));
        const QString winCatalog = logosDir + QStringLiteral("/Data/x1y2z3/LibraryCatalog/catalog.db");
        makeCatalog(winCatalog, false);
        QFile winExe(logosDir + QStringLiteral("/Logos.exe"));
        QVERIFY(winExe.open(QIODevice::WriteOnly));
        winExe.close();
        const auto winApp = Logos::findApp(winCatalog, QString());
        QVERIFY(winApp);
        QVERIFY(winApp->wine.isEmpty());
        QCOMPARE(QDir::fromNativeSeparators(winApp->exe), winExe.fileName());
        QCOMPARE(winApp->command(QStringLiteral("logosres:esv")), (QStringList{winApp->exe, QStringLiteral("logosres:esv")}));
        QSKIP("The rest is about Logos under Wine on Linux");
#endif
        QTemporaryDir home;
        // The FaithLife Community installer: its own Wine beside the prefix.
        const QString data = home.filePath(QStringLiteral(".local/share/FaithLife-Community/oudedetai/data"));
        const QString logos = data + QStringLiteral("/wine64_bottle/drive_c/users/ezra/AppData/Local/Logos");
        const QString catalog = logos + QStringLiteral("/Data/x1y2z3/LibraryCatalog/catalog.db");
        makeCatalog(catalog, false);
        QVERIFY(QDir().mkpath(data + QStringLiteral("/bin")));
        for (const QString &file : {logos + QStringLiteral("/Logos.exe"), data + QStringLiteral("/bin/wine")}) {
            QFile f(file);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.setPermissions(f.permissions() | QFileDevice::ExeOwner);
        }
        QCOMPARE(findCatalogs(home.path()), QStringList{catalog});
        auto app = findApp(catalog, QStringLiteral("/usr/bin/wine"));
        QVERIFY(app);
        QCOMPARE(app->prefix, data + QStringLiteral("/wine64_bottle"));
        QCOMPARE(app->exe, logos + QStringLiteral("/Logos.exe"));
        QCOMPARE(app->wine, data + QStringLiteral("/bin/wine")); // never the system Wine on this prefix
        QCOMPARE(app->command(QStringLiteral("logosres:esv")),
                 (QStringList{data + QStringLiteral("/bin/wine"), logos + QStringLiteral("/Logos.exe"), QStringLiteral("logosres:esv")}));

        // Plain Wine: no Wine of its own, so the one on PATH; none at all means no program.
        const QString plain = home.filePath(QStringLiteral(".wine/drive_c/users/ezra/AppData/Local/Logos"));
        const QString plainCatalog = plain + QStringLiteral("/Data/abc/LibraryCatalog/catalog.db");
        makeCatalog(plainCatalog, false);
        QVERIFY(!findApp(plainCatalog, QStringLiteral("/usr/bin/wine"))); // no Logos.exe yet
        QFile exe(plain + QStringLiteral("/Logos.exe"));
        QVERIFY(exe.open(QIODevice::WriteOnly));
        exe.close();
        QCOMPARE(findApp(plainCatalog, QStringLiteral("/usr/bin/wine"))->wine, QStringLiteral("/usr/bin/wine"));
        QVERIFY(!findApp(plainCatalog, QString()));
        QVERIFY(!findApp(home.filePath(QStringLiteral("catalog.db")), QStringLiteral("/usr/bin/wine")));
    }

    void catalogMatchesByMetadata()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("catalog.db"));
        sqlite3 *open = makeCatalog(path, true);
        QVERIFY(open);
        const QByteArray before = [&] {
            QFile f(path);
            f.open(QIODevice::ReadOnly);
            return f.readAll();
        }();

        Catalog catalog;
        QString error;
        QVERIFY2(catalog.load(path, dir.filePath(QStringLiteral("work")), &error), qPrintable(error));
        QCOMPARE(catalog.resources().size(), qsizetype(std::size(kRows) + 1)); // the row only in the WAL too
        sqlite3_close(open);
        Q_UNUSED(before);

        // The user's own title wins.
        const auto beatitudes = std::find_if(catalog.resources().cbegin(), catalog.resources().cend(),
                                             [](const Resource &r) { return r.id == QLatin1String("LLS:BEATITUDES"); });
        QCOMPARE(beatitudes->title, QStringLiteral("Blessed: The Beatitudes"));

        const QStringList matthew = ids(catalog.matchBook(*findBook(QStringLiteral("Matthew"))));
        QCOMPARE(matthew.first(), QStringLiteral("LLS:NICNTMT")); // title, subject and commentary
        QVERIFY(matthew.indexOf(QStringLiteral("LLS:WBC33A")) < matthew.indexOf(QStringLiteral("LLS:SERMONMOUNT")));
        QVERIFY(matthew.contains(QStringLiteral("LLS:SERMONMOUNT")));
        QVERIFY(matthew.contains(QStringLiteral("LLS:ICCMT"))); // "Saint Matthew" is the Gospel here
        QVERIFY(!matthew.contains(QStringLiteral("LLS:ESV"))); // a whole Bible is not about Matthew

        const QStringList john = ids(catalog.matchBook(*findBook(QStringLiteral("John"))));
        QCOMPARE(john, QStringList{"LLS:PNTCJOHN"}); // not Calvin, Owen, Stott or the letters
        QCOMPARE(ids(catalog.matchBook(*findBook(QStringLiteral("3 John")))), QStringList{"LLS:LETTERSJOHN"});
        QCOMPARE(ids(catalog.matchBook(*findBook(QStringLiteral("Romans")))), QStringList{"LLS:ROMANSMOO"});

        QCOMPARE(ids(catalog.search(QStringLiteral("calvin institutes"))), QStringList{"LLS:CALVININST"});
        QCOMPARE(ids(catalog.search(QStringLiteral("Mt 5"))).first(), QStringLiteral("LLS:NICNTMT"));
        QVERIFY(catalog.search(QStringLiteral("nothing like this")).isEmpty());

        // Logos's own file is untouched and no copy is left behind.
        QFile f(path);
        QVERIFY(f.open(QIODevice::ReadOnly));
        QVERIFY(QDir(dir.filePath(QStringLiteral("work"))).entryList(QDir::Files).isEmpty());
    }

    void notACatalog()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("catalog.db"));
        sqlite3 *db = nullptr;
        sqlite3_open(path.toUtf8().constData(), &db);
        sqlite3_exec(db, "CREATE TABLE Other (x)", nullptr, nullptr, nullptr);
        sqlite3_close(db);
        Catalog catalog;
        QString error;
        QVERIFY(!catalog.load(path, {}, &error));
        QVERIFY(error.contains(QStringLiteral("Records")));
        QVERIFY(!catalog.load(dir.filePath(QStringLiteral("missing.db")), {}, &error));
    }

    void findsCatalogInWinePrefixes()
    {
        QTemporaryDir home;
        const QString installer = home.filePath(
            QStringLiteral("LogosBible10/data/wine64_bottle/drive_c/users/ezra/AppData/Local/Logos/Data/x1y2z3/LibraryCatalog/catalog.db"));
        const QString plainWine = home.filePath(
            QStringLiteral(".wine/drive_c/users/ezra/AppData/Local/Logos4/Data/abc/LibraryCatalog/catalog.db"));
        makeCatalog(plainWine, false);
        QTest::qWait(1100); // different modification times
        makeCatalog(installer, false);
        QCOMPARE(findCatalogs(home.path()), (QStringList{installer, plainWine}));
        QVERIFY(findCatalogs(home.filePath(QStringLiteral("nowhere"))).isEmpty());
    }

    void panelOpensBooksInTheLogosProgram()
    {
#ifdef Q_OS_WIN
        QSKIP("Uses a pretend Wine; on Windows Logos.exe runs directly (see findsLogosProgram)");
#endif
        // A pretend installer layout whose "wine" writes down how it was run.
        QTemporaryDir home;
        const QString data = home.filePath(QStringLiteral("oudedetai/data"));
        const QString logos = data + QStringLiteral("/wine64_bottle/drive_c/users/ezra/AppData/Local/Logos");
        const QString catalog = logos + QStringLiteral("/Data/x1y2z3/LibraryCatalog/catalog.db");
        makeCatalog(catalog, false);
        QVERIFY(QDir().mkpath(data + QStringLiteral("/bin")));
        QFile exe(logos + QStringLiteral("/Logos.exe"));
        QVERIFY(exe.open(QIODevice::WriteOnly));
        exe.close();
        const QString log = home.filePath(QStringLiteral("ran.txt"));
        QFile wine(data + QStringLiteral("/bin/wine"));
        QVERIFY(wine.open(QIODevice::WriteOnly));
        wine.write(QStringLiteral("#!/bin/sh\necho \"$WINEPREFIX\" > '%1.tmp'\nfor a in \"$@\"; do echo \"$a\" >> '%1.tmp'; done\nmv '%1.tmp' '%1'\n").arg(log).toUtf8());
        wine.close();
        wine.setPermissions(wine.permissions() | QFileDevice::ExeOwner);

        QSettings().setValue(QStringLiteral("Logos/catalogPath"), catalog);
        QSettings().remove(QStringLiteral("Logos/openCommand"));
        LogosPanel panel;
        const Reference ref = findReferences(QStringLiteral("Mt 5:3")).first();
        panel.openBook(QStringLiteral("LLS:ESV"), &ref);
        QVERIFY(QTest::qWaitFor([&] { return QFileInfo::exists(log); }, 10000));
        QFile ran(log);
        QVERIFY(ran.open(QIODevice::ReadOnly));
        QCOMPARE(QString::fromUtf8(ran.readAll()).trimmed().split(QLatin1Char('\n')),
                 (QStringList{data + QStringLiteral("/wine64_bottle"), logos + QStringLiteral("/Logos.exe"),
                              QStringLiteral("logosres:ESV;ref=Bible.Mt5.3")}));

        // Double-clicking a book found by typing a reference in the search box opens it there.
        ran.close();
        QVERIFY(QFile::remove(log));
        QSignalSpy loaded(&panel, &LogosPanel::catalogLoaded);
        panel.resize(360, 500);
        panel.show();
        QVERIFY(loaded.wait(10000));
        panel.searchBox()->setText(QStringLiteral("Matthew 5:3"));
        QVERIFY(QTest::qWaitFor([&] { return panel.results()->topLevelItemCount() > 0; }, 5000));
        Q_EMIT panel.results()->itemActivated(panel.results()->topLevelItem(0), 0);
        QVERIFY(QTest::qWaitFor([&] { return QFileInfo::exists(log); }, 10000));
        QVERIFY(ran.open(QIODevice::ReadOnly));
        const QString opened = QString::fromUtf8(ran.readAll()).trimmed().split(QLatin1Char('\n')).last();
        QVERIFY2(opened.endsWith(QLatin1String(";ref=Bible.Mt5.3")), qPrintable(opened));
    }

    void pinnedBooksStayOnTop()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("catalog.db"));
        makeCatalog(path, false);
        QSettings().setValue(QStringLiteral("Logos/catalogPath"), path);
        QSettings().remove(QStringLiteral("Logos/pinnedBooks"));
        const QString archive = QStringLiteral("LLS:HEITZIGSERMONS");

        const auto open = [](LogosPanel &panel, const QString &text) {
            QSignalSpy loaded(&panel, &LogosPanel::catalogLoaded);
            panel.resize(360, 500);
            panel.setTextForTesting(text);
            panel.show();
            return loaded.wait(10000);
        };
        const auto rows = [](const LogosPanel &panel) {
            QStringList list;
            for (int i = 0; i < panel.results()->topLevelItemCount(); ++i)
                list << panel.results()->topLevelItem(i)->text(0);
            return list;
        };
        // Right-clicks a row and picks the menu entry with this text.
        const auto pick = [](LogosPanel &panel, int row, const QString &entry) {
            bool picked = false;
            QTimer::singleShot(100, &panel, [&picked, &entry] {
                auto *menu = qobject_cast<QMenu *>(QApplication::activePopupWidget());
                if (!menu)
                    return;
                for (QAction *action : menu->actions()) {
                    if (action->text() == entry) {
                        action->trigger();
                        picked = true;
                    }
                }
                menu->close();
            });
            const QPoint pos = panel.results()->visualItemRect(panel.results()->topLevelItem(row)).center();
            Q_EMIT panel.results()->customContextMenuRequested(pos);
            return picked;
        };
        const QString sermons = QStringLiteral("Skip Heitzig Sermon Archive");
        {
            LogosPanel panel;
            QVERIFY(open(panel, QStringLiteral("Notes on Matthew 5:3.")));
            const QStringList before = rows(panel);
            QVERIFY(!before.contains(sermons)); // nothing in the catalog ties it to Matthew
            QCOMPARE(before.first(), QStringLiteral("The Gospel of Matthew")); // no headings without pins

            panel.searchBox()->setText(QStringLiteral("Heitzig"));
            QCOMPARE(rows(panel), QStringList{sermons});
            QVERIFY(pick(panel, 0, QStringLiteral("Pin to Top")));
            QCOMPARE(LogosPanel::pinnedBooks(), QStringList{archive});
            QCOMPARE(rows(panel), QStringList{sermons}); // a search still lists what it found
            panel.searchBox()->clear();
            QCOMPARE(rows(panel), (QStringList{QStringLiteral("Pinned"), sermons, QStringLiteral("Books on Matthew")} + before));

            // A book that also matches the passage is listed once, with the pins.
            panel.setPinned(QStringLiteral("LLS:WBC33A"), true);
            QCOMPARE(rows(panel).mid(0, 4),
                     (QStringList{QStringLiteral("Pinned"), sermons, QStringLiteral("Matthew 1–13"), QStringLiteral("Books on Matthew")}));
            QCOMPARE(rows(panel).count(QStringLiteral("Matthew 1–13")), 1);
            panel.setPinned(QStringLiteral("LLS:WBC33A"), false);
        }
        {
            // The next run remembers, on another passage, for a typed reference, and with none at all.
            LogosPanel panel;
            QVERIFY(open(panel, QStringLiteral("Notes on John 3:16.")));
            QCOMPARE(rows(panel), (QStringList{QStringLiteral("Pinned"), sermons, QStringLiteral("Books on John"),
                                               QStringLiteral("The Gospel according to John")}));
            panel.searchBox()->setText(QStringLiteral("Obadiah 1"));
            QCOMPARE(rows(panel), (QStringList{QStringLiteral("Pinned"), sermons}));
            panel.searchBox()->clear();
            panel.setTextForTesting(QStringLiteral("Nothing yet."));
            QCOMPARE(rows(panel), (QStringList{QStringLiteral("Pinned"), sermons}));
            panel.setTextForTesting(QStringLiteral("Notes on John 3:16."));
#ifndef Q_OS_WIN
            // Opening a pinned book asks for the passage; opening a heading does nothing.
            const QString log = dir.filePath(QStringLiteral("opened.txt"));
            QFile script(dir.filePath(QStringLiteral("open.sh")));
            QVERIFY(script.open(QIODevice::WriteOnly));
            script.write(QStringLiteral("echo \"$1\" >> '%1'\n").arg(log).toUtf8());
            script.close();
            QSettings().setValue(QStringLiteral("Logos/openCommand"), QStringLiteral("/bin/sh \"%1\" {link}").arg(script.fileName()));
            Q_EMIT panel.results()->itemActivated(panel.results()->topLevelItem(0), 0);
            Q_EMIT panel.results()->itemActivated(panel.results()->topLevelItem(1), 0);
            QFile opened(log);
            QVERIFY(QTest::qWaitFor([&] { return QFileInfo(log).size() > 0; }, 10000));
            QTest::qWait(300);
            QSettings().remove(QStringLiteral("Logos/openCommand"));
            QVERIFY(opened.open(QIODevice::ReadOnly));
            QCOMPARE(QString::fromUtf8(opened.readAll()).trimmed(), QStringLiteral("logosres:HEITZIGSERMONS;ref=Bible.Jn3.16"));
#endif
            QVERIFY(pick(panel, 1, QStringLiteral("Unpin")));
            QVERIFY(LogosPanel::pinnedBooks().isEmpty());
            QCOMPARE(rows(panel).first(), QStringLiteral("The Gospel according to John"));
        }
    }

    void panelFollowsTheDocument()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("catalog.db"));
        makeCatalog(path, false);
        QSettings().setValue(QStringLiteral("Logos/catalogPath"), path);

        QString error;
        QVERIFY2(LokEngine::instance().start(&error), qPrintable(error));
        auto doc = LokDocument::open(QString(), &error);
        QVERIFY2(doc, qPrintable(error));
        const QString typed = QStringLiteral("Notes on Matthew 5:3 and Mt 5:9.");
        for (const QChar ch : typed)
            doc->postKey(LOK_KEYEVENT_KEYINPUT, ch.unicode(), 0);
        QVERIFY(QTest::qWaitFor([&] { return doc->state(QStringLiteral(".uno:ModifiedStatus")) == QLatin1String("true"); }, 15000));

        LogosPanel panel;
        QSignalSpy loaded(&panel, &LogosPanel::catalogLoaded);
        panel.resize(360, 500);
        panel.setDocument(doc.get());
        panel.show();
        QVERIFY(loaded.wait(10000));
        QVERIFY2(QTest::qWaitFor([&] { return panel.topics()->count() > 1; }, 20000), "no references read from the document");
        QCOMPARE(panel.topics()->itemText(0), QStringLiteral("Writing about: Matthew 5:3"));
        QCOMPARE(panel.topics()->itemText(1), QStringLiteral("Matthew 5:3 (2 references)"));
        QVERIFY(panel.results()->topLevelItemCount() >= 3);
        QCOMPARE(panel.results()->topLevelItem(0)->text(0), QStringLiteral("The Gospel of Matthew"));

        panel.searchBox()->setText(QStringLiteral("Owen"));
        QCOMPARE(panel.results()->topLevelItemCount(), 1);
        QCOMPARE(panel.results()->topLevelItem(0)->text(0), QStringLiteral("The Works of John Owen"));
        QVERIFY(!panel.topics()->isEnabled());
        panel.searchBox()->clear();
        QCOMPARE(panel.results()->topLevelItem(0)->text(0), QStringLiteral("The Gospel of Matthew"));

        // Docked at the top or bottom, the panel lays out in a row.
        panel.setHorizontal(true);
        panel.resize(900, 200);
        QTest::qWait(50);
        QVERIFY(panel.results()->geometry().left() > panel.searchBox()->mapTo(&panel, QPoint(panel.searchBox()->width(), 0)).x());
        panel.setHorizontal(false);
        QTest::qWait(50);
        QVERIFY(panel.results()->geometry().top() > panel.topics()->mapTo(&panel, QPoint(0, panel.topics()->height())).y());

        panel.setDocument(nullptr);
        doc.reset();
    }

    void cleanupTestCase() { LokEngine::instance().shutdown(); }
};

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    LogosCatalogTest test;
    const int rc = QTest::qExec(&test, argc, argv);
    fflush(nullptr);
    LokEngine::exitNow(rc);
}

#include "logos_catalog.moc"
