// SPDX-License-Identifier: GPL-3.0-or-later
// Batch conversion of Word Pro files: planning, converting with the engine, the command
// line, the crash- and hang-safe runner, and the Convert dialog.
#include "batchconvert.h"
#include "convertcli.h"
#include "convertdialog.h"
#include "convertrunner.h"
#include "lokengine.h"

#include <QApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QProcess>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>
#include <QTreeWidget>

#include <cstdio>
#include <cstdlib>

using BatchConvert::Result;

class BatchConvertTest : public QObject
{
    Q_OBJECT

private:
    QTemporaryDir m_dir;
    QTemporaryDir m_profile;

    QString path(const QString &relative) const { return m_dir.filePath(relative); }

    static QString sample(const QString &name) { return QStringLiteral(PENWRIGHT_TEST_DATA "/lwp/") + name; }

    static bool copy(const QString &from, const QString &to)
    {
        QDir().mkpath(QFileInfo(to).absolutePath());
        QFile::remove(to);
        return QFile::copy(from, to);
    }

    static QByteArray head(const QString &file, int n)
    {
        QFile f(file);
        return f.open(QIODevice::ReadOnly) ? f.read(n) : QByteArray();
    }

    static QString readAll(const QString &file)
    {
        QFile f(file);
        return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()) : QString();
    }

    /// A folder of old documents like a real archive: subfolders, upper-case names, a damaged
    /// file, a file that only pretends to be Word Pro, and files that must be left alone.
    void makeArchive(const QString &root)
    {
        QDir(root).removeRecursively();
        QVERIFY(copy(sample(QStringLiteral("formatting.lwp")), root + QStringLiteral("/Letter to Mom.lwp")));
        QVERIFY(copy(sample(QStringLiteral("bullets.lwp")), root + QStringLiteral("/Sermons/1998/LIST.LWP")));
        QVERIFY(copy(sample(QStringLiteral("formatting.lwp")), root + QStringLiteral("/Sermons/Matthew 5.lwp")));
        QFile notes(root + QStringLiteral("/notes.txt"));
        QVERIFY(notes.open(QIODevice::WriteOnly));
        notes.write("not a Word Pro file\n");
        notes.close();
        // Damaged: the first 3000 bytes of a real file.
        QFile damaged(root + QStringLiteral("/Sermons/damaged.lwp"));
        QVERIFY(damaged.open(QIODevice::WriteOnly));
        damaged.write(head(sample(QStringLiteral("formatting.lwp")), 3000));
        damaged.close();
        // Not Word Pro at all, just named .lwp.
        QFile fake(root + QStringLiteral("/fake.lwp"));
        QVERIFY(fake.open(QIODevice::WriteOnly));
        fake.write("Just some text with the wrong name.\n");
        fake.close();
        // Old dates, to check they carry over.
        const QDateTime old(QDate(1999, 3, 14), QTime(10, 30));
        for (const QString &f : {QStringLiteral("/Letter to Mom.lwp"), QStringLiteral("/Sermons/Matthew 5.lwp")}) {
            QFile file(root + f);
            QVERIFY(file.open(QIODevice::ReadWrite));
            QVERIFY(file.setFileTime(old, QFileDevice::FileModificationTime));
        }
    }

    /// Plain text of a document, via the converter itself.
    QString textOf(const QString &document)
    {
        BatchConvert::Options o;
        o.format = QStringLiteral("txt"); // not offered to users, but LibreOffice writes it
        o.overwrite = true;
        const QString txt = path(QStringLiteral("text-check/") + QFileInfo(document).completeBaseName() + QStringLiteral(".txt"));
        QString message;
        if (BatchConvert::convert({document, txt}, o, &message) != Result::Converted) {
            qWarning() << "could not read back" << document << message;
            return {};
        }
        return readAll(txt);
    }

private Q_SLOTS:
    void initTestCase()
    {
        QVERIFY(m_dir.isValid());
        QStandardPaths::setTestModeEnabled(true); // keep the user's settings out of it
        LokEngine::setProfileDir(m_profile.path());
        WritingTools::Settings writing;
        writing.grammar = false;
        LokEngine::instance().setWritingSettings(writing);
        QString error;
        QVERIFY2(LokEngine::instance().start(&error), qPrintable(error));
    }

    void detectsWordPro()
    {
        QVERIFY(BatchConvert::looksLikeWordPro(sample(QStringLiteral("formatting.lwp"))));
        QVERIFY(BatchConvert::looksLikeWordPro(sample(QStringLiteral("bullets.lwp"))));
        makeArchive(path(QStringLiteral("detect")));
        QVERIFY(!BatchConvert::looksLikeWordPro(path(QStringLiteral("detect/fake.lwp"))));
        QVERIFY(!BatchConvert::looksLikeWordPro(path(QStringLiteral("detect/notes.txt"))));
        QVERIFY(!BatchConvert::looksLikeWordPro(path(QStringLiteral("detect/missing.lwp"))));
    }

    void plansJobs()
    {
        const QString root = path(QStringLiteral("plan"));
        makeArchive(root);
        BatchConvert::Options o;

        BatchConvert::Plan plan = BatchConvert::plan({root}, o);
        QStringList sources;
        for (const auto &job : plan.jobs)
            sources << QDir(root).relativeFilePath(job.source);
        // .txt left alone; upper-case .LWP found; folders before their subfolders' files sorted.
        QCOMPARE(sources, QStringList({QStringLiteral("fake.lwp"), QStringLiteral("Letter to Mom.lwp"), QStringLiteral("Sermons/damaged.lwp"),
                                       QStringLiteral("Sermons/Matthew 5.lwp"), QStringLiteral("Sermons/1998/LIST.LWP")}));
        QCOMPARE(plan.jobs.at(1).target, root + QStringLiteral("/Letter to Mom.odt"));
        QCOMPARE(plan.jobs.at(4).target, root + QStringLiteral("/Sermons/1998/LIST.odt"));

        o.recursive = false;
        QCOMPARE(BatchConvert::plan({root}, o).jobs.size(), 2);

        // One output folder keeps the layout; the same file named twice counts once.
        o.recursive = true;
        o.format = QStringLiteral("docx");
        o.outputDir = path(QStringLiteral("plan-out"));
        plan = BatchConvert::plan({root, root + QStringLiteral("/Sermons/Matthew 5.lwp"), path(QStringLiteral("nope"))}, o);
        QCOMPARE(plan.jobs.size(), 5);
        QCOMPARE(plan.jobs.at(4).target, o.outputDir + QStringLiteral("/Sermons/1998/LIST.docx"));
        QCOMPARE(plan.missing, QStringList(path(QStringLiteral("nope"))));

        // Two originals that would land on the same name get "(2)".
        QVERIFY(copy(sample(QStringLiteral("bullets.lwp")), root + QStringLiteral("/Letter to Mom.mwp")));
        o.outputDir.clear();
        plan = BatchConvert::plan({root}, o);
        QStringList targets;
        for (const auto &job : plan.jobs)
            targets << QFileInfo(job.target).fileName();
        QVERIFY2(targets.contains(QStringLiteral("Letter to Mom.docx")) && targets.contains(QStringLiteral("Letter to Mom (2).docx")),
                 qPrintable(targets.join(QStringLiteral(", "))));
    }

    void convertsWithEngine()
    {
        const QString root = path(QStringLiteral("engine"));
        makeArchive(root);
        BatchConvert::Options o;
        const BatchConvert::Plan plan = BatchConvert::plan({root}, o);
        QHash<QString, Result> results;
        QHash<QString, QString> messages;
        for (const auto &job : plan.jobs) {
            QString message;
            results[QFileInfo(job.source).fileName()] = BatchConvert::convert(job, o, &message);
            messages[QFileInfo(job.source).fileName()] = message;
        }
        QCOMPARE(results.value(QStringLiteral("Letter to Mom.lwp")), Result::Converted);
        QCOMPARE(results.value(QStringLiteral("Matthew 5.lwp")), Result::Converted);
        QCOMPARE(results.value(QStringLiteral("LIST.LWP")), Result::Converted);
        QCOMPARE(results.value(QStringLiteral("damaged.lwp")), Result::Failed);
        QCOMPARE(results.value(QStringLiteral("fake.lwp")), Result::Failed);
        QVERIFY(messages.value(QStringLiteral("fake.lwp")).contains(QLatin1String("isn't a Word Pro document")));
        qInfo() << "damaged file:" << messages.value(QStringLiteral("damaged.lwp"));

        // Results are real documents with the original text; failures leave nothing behind.
        const QString letter = root + QStringLiteral("/Letter to Mom.odt");
        QCOMPARE(head(letter, 2), QByteArray("PK"));
        const QString text = textOf(letter);
        QVERIFY2(text.contains(QLatin1String("This line is bold")) && text.contains(QLatin1String("Lotus Wordpro release 9.6")), qPrintable(text));
        QVERIFY(textOf(root + QStringLiteral("/Sermons/1998/LIST.odt")).contains(QLatin1String("Roman numeral lowercase bullet 2")));
        QVERIFY(!QFileInfo::exists(root + QStringLiteral("/Sermons/damaged.odt")));
        QVERIFY(!QFileInfo::exists(root + QStringLiteral("/fake.odt")));
        const QStringList leftovers = QDir(root).entryList({QStringLiteral("*.penwright-partial")}, QDir::Files | QDir::Hidden);
        QVERIFY2(leftovers.isEmpty(), qPrintable(leftovers.join(QLatin1Char(' '))));
        QVERIFY(!QFileInfo::exists(root + QStringLiteral("/.~lock.Letter to Mom.lwp#")));

        // The original's date carries over; originals are untouched.
        QCOMPARE(QFileInfo(letter).lastModified().date(), QDate(1999, 3, 14));
        QCOMPARE(head(root + QStringLiteral("/Letter to Mom.lwp"), 7), QByteArray("WordPro"));

        // A second run skips what's done; overwrite redoes it.
        const auto letterJob = plan.jobs.at(1);
        QCOMPARE(BatchConvert::convert(letterJob, o), Result::Skipped);
        o.overwrite = true;
        o.keepDates = false;
        QCOMPARE(BatchConvert::convert(letterJob, o), Result::Converted);
        QVERIFY(QFileInfo(letter).lastModified().date() > QDate(2020, 1, 1));
    }

    void convertsToOtherFormats()
    {
        BatchConvert::Options o;
        const QString src = sample(QStringLiteral("formatting.lwp"));
        o.format = QStringLiteral("docx");
        QCOMPARE(BatchConvert::convert({src, path(QStringLiteral("formats/a.docx"))}, o), Result::Converted);
        QCOMPARE(head(path(QStringLiteral("formats/a.docx")), 2), QByteArray("PK"));
        QVERIFY(textOf(path(QStringLiteral("formats/a.docx"))).contains(QLatin1String("This line is italicized")));
        o.format = QStringLiteral("pdf");
        QCOMPARE(BatchConvert::convert({src, path(QStringLiteral("formats/a.pdf"))}, o), Result::Converted);
        QCOMPARE(head(path(QStringLiteral("formats/a.pdf")), 5), QByteArray("%PDF-"));
        o.format = QStringLiteral("rtf");
        QCOMPARE(BatchConvert::convert({src, path(QStringLiteral("formats/a.rtf"))}, o), Result::Converted);
        QCOMPARE(head(path(QStringLiteral("formats/a.rtf")), 5), QByteArray("{\\rtf"));
    }

    void jobFileRoundTrip()
    {
        BatchConvert::Options o;
        o.format = QStringLiteral("pdf");
        o.overwrite = true;
        o.keepDates = false;
        QVector<BatchConvert::Job> jobs{{QStringLiteral("/a/b, \"c\".lwp"), QStringLiteral("/x/y.pdf")}};
        QVector<BatchConvert::Job> back;
        BatchConvert::Options o2;
        QVERIFY(ConvertCli::readJobFile(ConvertCli::writeJobFile(jobs, o), &back, &o2));
        QCOMPARE(back.size(), 1);
        QCOMPARE(back.first().source, jobs.first().source);
        QCOMPARE(o2.format, QStringLiteral("pdf"));
        QVERIFY(o2.overwrite && !o2.keepDates);
        QCOMPARE(BatchConvert::csvLine({QStringLiteral("a"), QStringLiteral("b, \"c\"")}), QStringLiteral("a,\"b, \"\"c\"\"\""));
    }

    void commandLine()
    {
        const QString root = path(QStringLiteral("cli"));
        makeArchive(root);
        const QString out = path(QStringLiteral("cli-out"));
        const QString report = path(QStringLiteral("cli-report.csv"));
        QProcess p;
        p.setProcessChannelMode(QProcess::MergedChannels);
        p.start(QStringLiteral(PENWRIGHT_BINARY),
                {QStringLiteral("--convert"), QStringLiteral("--to"), QStringLiteral("docx"), QStringLiteral("-o"), out,
                 QStringLiteral("--report"), report, root});
        QVERIFY(p.waitForFinished(240000));
        const QString log = QString::fromUtf8(p.readAll());
        qInfo().noquote() << log;
        QCOMPARE(p.exitStatus(), QProcess::NormalExit);
        QCOMPARE(p.exitCode(), 1); // two files can't be converted
        QVERIFY(log.contains(QLatin1String("Done: 3 converted, 0 skipped, 2 failed.")));
        QVERIFY(QFileInfo::exists(out + QStringLiteral("/Sermons/1998/LIST.docx")));
        QVERIFY(QFileInfo::exists(out + QStringLiteral("/Letter to Mom.docx")));
        // The report uses the platform's line endings (CRLF on Windows).
        const QString csv = readAll(report).replace(QLatin1String("\r\n"), QLatin1String("\n"));
        QVERIFY2(csv.startsWith(QLatin1String("result,original,converted,note\n")), qPrintable(csv));
        QCOMPARE(csv.count(QLatin1String("\nconverted,")), 3);
        QCOMPARE(csv.count(QLatin1String("\nfailed,")), 2);

        // Running again skips what's done.
        p.start(QStringLiteral(PENWRIGHT_BINARY), {QStringLiteral("--convert"), QStringLiteral("--to"), QStringLiteral("docx"),
                                                    QStringLiteral("-o"), out, root});
        QVERIFY(p.waitForFinished(240000));
        QVERIFY(QString::fromUtf8(p.readAll()).contains(QLatin1String("Done: 0 converted, 3 skipped, 2 failed.")));
        // Skipping only is success.
        p.start(QStringLiteral(PENWRIGHT_BINARY), {QStringLiteral("--convert"), QStringLiteral("--to"), QStringLiteral("docx"),
                                                    QStringLiteral("-o"), out, root + QStringLiteral("/Letter to Mom.lwp")});
        QVERIFY(p.waitForFinished(240000));
        QVERIFY(QString::fromUtf8(p.readAll()).contains(QLatin1String("Done: 0 converted, 1 skipped, 0 failed.")));
        QCOMPARE(p.exitCode(), 0);

        // Bad arguments.
        p.start(QStringLiteral(PENWRIGHT_BINARY), {QStringLiteral("--convert"), QStringLiteral("--to"), QStringLiteral("wpd"), root});
        QVERIFY(p.waitForFinished(30000));
        QCOMPARE(p.exitCode(), 2);
    }

    void runnerSurvivesCrashAndHang()
    {
        const QString root = path(QStringLiteral("runner"));
        makeArchive(root);
        BatchConvert::Options o;
        const BatchConvert::Plan plan = BatchConvert::plan({root}, o);

        ConvertRunner runner;
        runner.setProgram(QStringLiteral(PENWRIGHT_BINARY));
        runner.setFileTimeout(20000);
        QHash<QString, QPair<Result, QString>> results;
        connect(&runner, &ConvertRunner::fileFinished, this, [&](int index, Result result, const QString &message) {
            results[QFileInfo(plan.jobs.at(index).source).fileName()] = {result, message};
        });
        QSignalSpy finished(&runner, &ConvertRunner::finished);

        qputenv("PENWRIGHT_TEST_CRASH_ON", "Letter to Mom.lwp");
        qputenv("PENWRIGHT_TEST_HANG_ON", "Matthew 5.lwp");
        runner.start(plan.jobs, o);
        QVERIFY(finished.wait(300000));
        qunsetenv("PENWRIGHT_TEST_CRASH_ON");
        qunsetenv("PENWRIGHT_TEST_HANG_ON");

        QCOMPARE(finished.first().first().toBool(), false);
        QCOMPARE(results.size(), plan.jobs.size());
        QCOMPARE(results.value(QStringLiteral("Letter to Mom.lwp")).first, Result::Failed);
        QVERIFY(results.value(QStringLiteral("Letter to Mom.lwp")).second.contains(QLatin1String("stopped")));
        QCOMPARE(results.value(QStringLiteral("Matthew 5.lwp")).first, Result::Failed);
        QVERIFY(results.value(QStringLiteral("Matthew 5.lwp")).second.contains(QLatin1String("Took too long")));
        // The files after the crash and the hang were still converted.
        QCOMPARE(results.value(QStringLiteral("LIST.LWP")).first, Result::Converted);
        QVERIFY(QFileInfo::exists(root + QStringLiteral("/Sermons/1998/LIST.odt")));
        QCOMPARE(results.value(QStringLiteral("fake.lwp")).first, Result::Failed);
    }

    void dialogConverts()
    {
        const QString root = path(QStringLiteral("dialog"));
        makeArchive(root);
        ConvertDialog dialog;
        dialog.runner()->setProgram(QStringLiteral(PENWRIGHT_BINARY));
        dialog.addPaths({root, root}); // the same folder twice is listed once
        dialog.show();
        QSignalSpy done(&dialog, &ConvertDialog::conversionFinished);
        if (qEnvironmentVariableIsSet("PENWRIGHT_SCREENSHOT_DIR")) {
            QTest::qWait(200);
            dialog.grab().save(qEnvironmentVariable("PENWRIGHT_SCREENSHOT_DIR") + QStringLiteral("/convert-setup.png"));
        }
        QVERIFY(dialog.startConversion());
        QVERIFY(done.wait(300000));

        auto *tree = dialog.findChild<QTreeWidget *>();
        QVERIFY(tree);
        QCOMPARE(tree->topLevelItemCount(), 5);
        int converted = 0, failed = 0;
        for (int i = 0; i < tree->topLevelItemCount(); ++i) {
            const QString status = tree->topLevelItem(i)->text(0);
            converted += status == QLatin1String("Converted");
            failed += status == QLatin1String("Failed");
        }
        QCOMPARE(converted, 3);
        QCOMPARE(failed, 2);
        QVERIFY(QFileInfo::exists(root + QStringLiteral("/Sermons/Matthew 5.odt")));
        QCOMPARE(tree->topLevelItem(4)->text(1), QStringLiteral("Sermons/1998/LIST.LWP"));

        if (qEnvironmentVariableIsSet("PENWRIGHT_SCREENSHOT_DIR")) {
            dialog.resize(760, 460);
            QTest::qWait(200);
            dialog.grab().save(qEnvironmentVariable("PENWRIGHT_SCREENSHOT_DIR") + QStringLiteral("/convert-results.png"));
        }
    }

    void cleanupTestCase() { LokEngine::instance().shutdown(); }
};

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    BatchConvertTest test;
    const int rc = QTest::qExec(&test, argc, argv);
    fflush(nullptr);
    LokEngine::exitNow(rc);
}
#include "batch_convert.moc"
