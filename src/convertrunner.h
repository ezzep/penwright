// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "batchconvert.h"

#include <QObject>
#include <QProcess>
#include <QTimer>
#include <memory>

class QTemporaryFile;

/// Runs a batch conversion in a child "penwright --convert" process and reports progress.
///
/// If LibreOffice crashes or hangs on a file, that file is marked failed and a new child
/// carries on with the rest, so one bad file never stops the batch (or the open app).
class ConvertRunner : public QObject
{
    Q_OBJECT
public:
    explicit ConvertRunner(QObject *parent = nullptr);
    ~ConvertRunner() override;

    /// The penwright executable to run (default: this program).
    void setProgram(const QString &program) { m_program = program; }
    /// How long one file may take before it counts as stuck.
    void setFileTimeout(int ms) { m_fileTimeoutMs = ms; }

    void start(const QVector<BatchConvert::Job> &jobs, const BatchConvert::Options &options);
    /// Stops after killing the child; the file in progress is left unconverted.
    void cancel();
    bool isRunning() const { return m_running; }

Q_SIGNALS:
    void fileStarted(int index);
    void fileFinished(int index, BatchConvert::Result result, const QString &message);
    /// Every file has a result (or the run was cancelled).
    void finished(bool cancelled);

private:
    void launch();
    void readOutput();
    void onExited(int exitCode, QProcess::ExitStatus status);
    void onStuck();
    void failCurrentAndContinue(const QString &message);
    void finish(bool cancelled);

    QString m_program;
    int m_fileTimeoutMs = 180000;
    QVector<BatchConvert::Job> m_jobs;
    BatchConvert::Options m_options;
    QProcess *m_process = nullptr;
    std::unique_ptr<QTemporaryFile> m_jobFile;
    QTimer m_watchdog;
    QByteArray m_buffer;
    QByteArray m_stderr;
    int m_offset = 0;     // index of the child's first job in m_jobs
    int m_next = 0;       // first job without a result
    int m_current = -1;   // job the child is working on
    int m_failedStarts = 0;
    bool m_running = false;
    bool m_cancelled = false;
};
