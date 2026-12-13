// SPDX-License-Identifier: GPL-3.0-or-later
#include "convertcli.h"
#include "lokengine.h"

#include <QCommandLineParser>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QTextStream>
#include <QThread>

#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace ConvertCli
{
bool wanted(int argc, char **argv)
{
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--convert") == 0)
            return true;
    }
    return false;
}

QByteArray writeJobFile(const QVector<BatchConvert::Job> &jobs, const BatchConvert::Options &options)
{
    QJsonArray list;
    for (const BatchConvert::Job &job : jobs)
        list.append(QJsonObject{{QStringLiteral("source"), job.source}, {QStringLiteral("target"), job.target}});
    const QJsonObject opts{{QStringLiteral("format"), options.format},
                           {QStringLiteral("overwrite"), options.overwrite},
                           {QStringLiteral("keepDates"), options.keepDates}};
    return QJsonDocument(QJsonObject{{QStringLiteral("options"), opts}, {QStringLiteral("jobs"), list}}).toJson(QJsonDocument::Compact);
}

bool readJobFile(const QByteArray &data, QVector<BatchConvert::Job> *jobs, BatchConvert::Options *options)
{
    const QJsonDocument doc = QJsonDocument::fromJson(data);
    if (!doc.isObject())
        return false;
    const QJsonObject opts = doc.object().value(QStringLiteral("options")).toObject();
    options->format = opts.value(QStringLiteral("format")).toString(options->format);
    options->overwrite = opts.value(QStringLiteral("overwrite")).toBool(options->overwrite);
    options->keepDates = opts.value(QStringLiteral("keepDates")).toBool(options->keepDates);
    jobs->clear();
    for (const QJsonValue &v : doc.object().value(QStringLiteral("jobs")).toArray()) {
        const QJsonObject o = v.toObject();
        jobs->append({o.value(QStringLiteral("source")).toString(), o.value(QStringLiteral("target")).toString()});
    }
    return true;
}

namespace
{
void emitJson(const QJsonObject &obj)
{
    const QByteArray line = QJsonDocument(obj).toJson(QJsonDocument::Compact) + '\n';
    fwrite(line.constData(), 1, line.size(), stdout);
    fflush(stdout);
}

QString shown(const QString &path)
{
    return QDir::toNativeSeparators(QDir::current().relativeFilePath(path).startsWith(QLatin1String("../"))
                                        ? path
                                        : QDir::current().relativeFilePath(path));
}
}

int run(const QStringList &arguments)
{
    QTextStream out(stdout);
    QTextStream err(stderr);

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral(
        "Convert old documents (Lotus Word Pro .lwp and anything else LibreOffice reads) to a modern format.\n"
        "Folders are searched for .lwp files. Originals are never changed."));
    parser.addHelpOption();
    parser.addOption({QStringLiteral("convert"), QStringLiteral("Convert files instead of opening a window.")});
    parser.addOption({QStringLiteral("to"), QStringLiteral("Output format: odt (default), docx, pdf or rtf."),
                      QStringLiteral("format"), QStringLiteral("odt")});
    parser.addOption({{QStringLiteral("o"), QStringLiteral("output")},
                      QStringLiteral("Put the results in this folder, keeping the subfolder layout. Default: next to each original."),
                      QStringLiteral("folder")});
    parser.addOption({QStringLiteral("no-subfolders"), QStringLiteral("Don't look inside subfolders of the folders given.")});
    parser.addOption({QStringLiteral("overwrite"), QStringLiteral("Replace results that already exist (default: skip them).")});
    parser.addOption({QStringLiteral("new-dates"), QStringLiteral("Date results today instead of keeping each original's date.")});
    parser.addOption({QStringLiteral("report"), QStringLiteral("Write a CSV report of every file to this path."), QStringLiteral("file")});
    parser.addOption({QStringLiteral("dry-run"), QStringLiteral("List what would be converted, without converting.")});
    QCommandLineOption jobsOption(QStringLiteral("jobs"), QStringLiteral("Read the files and options from a job file."), QStringLiteral("file"));
    jobsOption.setFlags(QCommandLineOption::HiddenFromHelp);
    parser.addOption(jobsOption);
    QCommandLineOption jsonOption(QStringLiteral("json"), QStringLiteral("Report progress as JSON lines."));
    jsonOption.setFlags(QCommandLineOption::HiddenFromHelp);
    parser.addOption(jsonOption);
    parser.addPositionalArgument(QStringLiteral("paths"), QStringLiteral("Files and folders to convert."), QStringLiteral("paths..."));
    parser.process(arguments);

    const bool json = parser.isSet(jsonOption);
    BatchConvert::Options options;
    QVector<BatchConvert::Job> jobs;
    QStringList missing;

    if (parser.isSet(jobsOption)) {
        QFile f(parser.value(jobsOption));
        if (!f.open(QIODevice::ReadOnly) || !readJobFile(f.readAll(), &jobs, &options)) {
            err << "Could not read the job file " << parser.value(jobsOption) << Qt::endl;
            return 2;
        }
    } else {
        options.format = parser.value(QStringLiteral("to")).toLower();
        if (options.format.startsWith(QLatin1Char('.')))
            options.format.remove(0, 1);
        if (!BatchConvert::formats().contains(options.format)) {
            err << "Unknown format \"" << options.format << "\". Use one of: " << BatchConvert::formats().join(QStringLiteral(", ")) << Qt::endl;
            return 2;
        }
        options.outputDir = parser.value(QStringLiteral("output"));
        options.recursive = !parser.isSet(QStringLiteral("no-subfolders"));
        options.overwrite = parser.isSet(QStringLiteral("overwrite"));
        options.keepDates = !parser.isSet(QStringLiteral("new-dates"));
        if (parser.positionalArguments().isEmpty()) {
            err << "Name the files or folders to convert, e.g.: penwright --convert ~/Documents/WordPro" << Qt::endl;
            return 2;
        }
        const BatchConvert::Plan plan = BatchConvert::plan(parser.positionalArguments(), options);
        jobs = plan.jobs;
        missing = plan.missing;
        for (const QString &m : std::as_const(missing))
            err << "Not found: " << m << Qt::endl;
    }

    if (json)
        emitJson({{QStringLiteral("event"), QStringLiteral("plan")}, {QStringLiteral("total"), int(jobs.size())}});
    else if (jobs.isEmpty())
        out << "No Word Pro files found." << Qt::endl;
    else
        out << "Found " << jobs.size() << (jobs.size() == 1 ? " file" : " files") << " to convert to ." << options.format << Qt::endl;

    if (parser.isSet(QStringLiteral("dry-run"))) {
        for (const BatchConvert::Job &job : std::as_const(jobs))
            out << shown(job.source) << " -> " << shown(job.target) << Qt::endl;
        return missing.isEmpty() ? 0 : 1;
    }

    // A throwaway engine profile: the app may be running with the normal one.
    QTemporaryDir profile(QDir::tempPath() + QStringLiteral("/penwright-convert-XXXXXX"));
    if (!jobs.isEmpty()) {
        LokEngine::setProfileDir(profile.path());
        WritingTools::Settings writing;
        writing.grammar = false; // nobody reads these documents, so don't ask LanguageTool about them
        LokEngine::instance().setWritingSettings(writing);
        QString error;
        if (!LokEngine::instance().start(&error)) {
            err << error << Qt::endl;
            return 2;
        }
    }

    // Test hooks: make the engine "crash" or "hang" on a file, to test the dialog's recovery.
    const QByteArray crashOn = qgetenv("PENWRIGHT_TEST_CRASH_ON");
    const QByteArray hangOn = qgetenv("PENWRIGHT_TEST_HANG_ON");
    int counts[3] = {0, 0, 0};
    QStringList report;
    report << BatchConvert::csvLine({QStringLiteral("result"), QStringLiteral("original"), QStringLiteral("converted"), QStringLiteral("note")});
    for (const QString &m : std::as_const(missing))
        report << BatchConvert::csvLine({QStringLiteral("failed"), m, QString(), QStringLiteral("Not found.")});

    for (int i = 0; i < jobs.size(); ++i) {
        const BatchConvert::Job &job = jobs.at(i);
        if (json)
            emitJson({{QStringLiteral("event"), QStringLiteral("start")}, {QStringLiteral("index"), i}});
        if (!crashOn.isEmpty() && job.source.endsWith(QString::fromLocal8Bit(crashOn)))
            std::abort();
        if (!hangOn.isEmpty() && job.source.endsWith(QString::fromLocal8Bit(hangOn)))
            QThread::sleep(3600);
        QString message;
        const BatchConvert::Result result = BatchConvert::convert(job, options, &message);
        ++counts[int(result)];
        report << BatchConvert::csvLine({BatchConvert::resultName(result), job.source,
                                         result == BatchConvert::Result::Failed ? QString() : job.target, message});
        if (json) {
            emitJson({{QStringLiteral("event"), QStringLiteral("done")}, {QStringLiteral("index"), i},
                      {QStringLiteral("result"), BatchConvert::resultName(result)}, {QStringLiteral("message"), message}});
        } else {
            static const char *labels[] = {"Converted", "Skipped  ", "FAILED   "};
            out << QStringLiteral("[%1/%2] ").arg(i + 1).arg(jobs.size()) << labels[int(result)] << ' ' << shown(job.source);
            if (result == BatchConvert::Result::Converted)
                out << " -> " << shown(job.target);
            if (!message.isEmpty())
                out << "  (" << message << ')';
            out << Qt::endl;
        }
    }

    if (json) {
        emitJson({{QStringLiteral("event"), QStringLiteral("finished")}});
    } else if (!jobs.isEmpty()) {
        out << "Done: " << counts[0] << " converted, " << counts[1] << " skipped, " << counts[2] + missing.size() << " failed." << Qt::endl;
    }

    if (parser.isSet(QStringLiteral("report"))) {
        QFile f(parser.value(QStringLiteral("report")));
        if (f.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text))
            f.write((report.join(QLatin1Char('\n')) + QLatin1Char('\n')).toUtf8());
        else
            err << "Could not write the report to " << f.fileName() << Qt::endl;
    }
    // The caller leaves with std::_Exit (LibreOffice's static destructors crash), so stop the
    // engine and remove its throwaway profile here.
    LokEngine::instance().shutdown();
    profile.remove();
    return counts[2] + missing.size() ? 1 : 0;
}
}
