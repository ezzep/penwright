// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QString>
#include <QStringList>
#include <QVector>

/// Converting many old documents (Lotus Word Pro .lwp above all) to modern formats.
///
/// plan() turns the files and folders the user picked into a list of jobs and needs no engine.
/// convert() does one job with the running LibreOffice engine. Originals are only ever read:
/// each result is written to a hidden partial file first and renamed into place when complete.
namespace BatchConvert
{
struct Options {
    /// Output format, as a file extension: "odt", "docx", "pdf" or "rtf".
    QString format = QStringLiteral("odt");
    /// Where results go. Empty: next to each original. Otherwise the subfolder layout under
    /// each chosen folder is recreated here.
    QString outputDir;
    /// Look inside subfolders of the chosen folders.
    bool recursive = true;
    /// Replace results that already exist. Off: skip them, so an interrupted run can resume.
    bool overwrite = false;
    /// Give each result the original's modification date, so old letters keep their dates.
    bool keepDates = true;
};

struct Job {
    QString source;
    QString target;
};

struct Plan {
    QVector<Job> jobs;
    /// Inputs that don't exist.
    QStringList missing;
};

enum class Result { Converted, Skipped, Failed };

/// Formats convert() can write.
QStringList formats();
/// Extensions picked up when a folder is chosen (Word Pro and its templates).
QStringList folderSuffixes();

/// True if @p path starts like a Lotus Word Pro file.
bool looksLikeWordPro(const QString &path);

/// Expands folders (finding .lwp files, in subfolders too if asked) and works out each target.
/// Files named directly are converted whatever their type, as long as LibreOffice reads it.
Plan plan(const QStringList &inputs, const Options &options);

/// The hidden file a result is written to before it is complete.
QString partialPath(const QString &target);

/// Converts one file with the running engine (LokEngine::start() first).
/// @p message gets a short explanation for Skipped and Failed.
Result convert(const Job &job, const Options &options, QString *message = nullptr);

/// "converted", "skipped" or "failed".
QString resultName(Result result);
Result resultFromName(const QString &name);

/// One line of a CSV report, quoted as needed.
QString csvLine(const QStringList &fields);
}
