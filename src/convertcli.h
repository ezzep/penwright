// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "batchconvert.h"

#include <QByteArray>
#include <QStringList>

/// "penwright --convert": batch conversion from the command line, without opening a window.
///
///   penwright --convert [--to odt|docx|pdf|rtf] [--output DIR] [--no-subfolders]
///             [--overwrite] [--new-dates] [--report FILE.csv] FILES-OR-FOLDERS...
///
/// The Convert dialog runs the same command in a child process with a job file (--jobs) and
/// machine-readable progress (--json), so a file that crashes LibreOffice can't take the
/// open documents with it.
namespace ConvertCli
{
/// True if @p argv asks for command-line conversion (checked before any QApplication exists).
bool wanted(int argc, char **argv);

/// Runs the conversion. Needs a QCoreApplication. Returns the process exit code:
/// 0 all converted or skipped, 1 some failed, 2 bad arguments or the engine didn't start.
int run(const QStringList &arguments);

/// Job file used by --jobs: the options and the exact list of files.
QByteArray writeJobFile(const QVector<BatchConvert::Job> &jobs, const BatchConvert::Options &options);
bool readJobFile(const QByteArray &data, QVector<BatchConvert::Job> *jobs, BatchConvert::Options *options);
}
