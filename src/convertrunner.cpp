// SPDX-License-Identifier: GPL-3.0-or-later
#include "convertrunner.h"
#include "convertcli.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryFile>

ConvertRunner::ConvertRunner(QObject *parent)
    : QObject(parent)
    , m_program(QCoreApplication::applicationFilePath())
{
    m_watchdog.setSingleShot(true);
    connect(&m_watchdog, &QTimer::timeout, this, &ConvertRunner::onStuck);
}

ConvertRunner::~ConvertRunner()
{
    if (m_process) {
        m_process->disconnect(this);
        m_process->kill();
        m_process->waitForFinished(3000);
    }
}

void ConvertRunner::start(const QVector<BatchConvert::Job> &jobs, const BatchConvert::Options &options)
{
    m_jobs = jobs;
    m_options = options;
    m_next = 0;
    m_current = -1;
    m_failedStarts = 0;
    m_cancelled = false;
    m_running = true;
    if (m_jobs.isEmpty()) {
        QTimer::singleShot(0, this, [this] { finish(false); });
        return;
    }
    launch();
}

void ConvertRunner::launch()
{
    m_offset = m_next;
    m_current = -1;
    m_buffer.clear();
    m_stderr.clear();

    m_jobFile = std::make_unique<QTemporaryFile>(QDir::tempPath() + QStringLiteral("/penwright-jobs-XXXXXX.json"));
    if (!m_jobFile->open()) {
        for (int i = m_next; i < m_jobs.size(); ++i)
            Q_EMIT fileFinished(i, BatchConvert::Result::Failed, QStringLiteral("Could not write a temporary file."));
        finish(false);
        return;
    }
    m_jobFile->write(ConvertCli::writeJobFile(m_jobs.mid(m_offset), m_options));
    m_jobFile->flush();

    m_process = new QProcess(this);
    connect(m_process, &QProcess::readyReadStandardOutput, this, &ConvertRunner::readOutput);
    connect(m_process, &QProcess::readyReadStandardError, this, [this] {
        m_stderr += m_process->readAllStandardError();
        m_stderr = m_stderr.right(4000);
    });
    connect(m_process, &QProcess::finished, this, &ConvertRunner::onExited);
    // Starting the engine with a fresh profile takes a few seconds; allow for a slow disk.
    m_watchdog.start(std::max(m_fileTimeoutMs, 120000));
    m_process->start(m_program, {QStringLiteral("--convert"), QStringLiteral("--json"), QStringLiteral("--jobs"), m_jobFile->fileName()});
}

void ConvertRunner::readOutput()
{
    m_buffer += m_process->readAllStandardOutput();
    int nl;
    while ((nl = m_buffer.indexOf('\n')) >= 0) {
        const QByteArray line = m_buffer.left(nl);
        m_buffer.remove(0, nl + 1);
        const QJsonObject obj = QJsonDocument::fromJson(line).object();
        const QString event = obj.value(QStringLiteral("event")).toString();
        const int index = m_offset + obj.value(QStringLiteral("index")).toInt();
        if (event == QLatin1String("start")) {
            m_failedStarts = 0;
            m_current = index;
            m_watchdog.start(m_fileTimeoutMs);
            Q_EMIT fileStarted(index);
        } else if (event == QLatin1String("done")) {
            m_current = -1;
            m_next = index + 1;
            m_watchdog.start(m_fileTimeoutMs);
            Q_EMIT fileFinished(index, BatchConvert::resultFromName(obj.value(QStringLiteral("result")).toString()),
                                obj.value(QStringLiteral("message")).toString());
        }
    }
}

void ConvertRunner::onExited(int exitCode, QProcess::ExitStatus status)
{
    readOutput();
    m_watchdog.stop();
    m_process->deleteLater();
    m_process = nullptr;
    if (m_cancelled || !m_running)
        return;
    if (m_next >= m_jobs.size()) {
        finish(false);
        return;
    }
    if (m_current >= 0) {
        failCurrentAndContinue(QStringLiteral("LibreOffice stopped while reading this file. It may be damaged."));
        return;
    }
    // The child died before starting a file: the engine itself won't start.
    if (++m_failedStarts < 2) {
        launch();
        return;
    }
    QString why = QString::fromLocal8Bit(m_stderr).trimmed().section(QLatin1Char('\n'), -1);
    if (why.isEmpty())
        why = status == QProcess::CrashExit ? QStringLiteral("The conversion engine crashed while starting.")
                                            : QStringLiteral("The conversion engine could not start (exit code %1).").arg(exitCode);
    for (int i = m_next; i < m_jobs.size(); ++i)
        Q_EMIT fileFinished(i, BatchConvert::Result::Failed, why);
    finish(false);
}

void ConvertRunner::onStuck()
{
    if (!m_process)
        return;
    const int stuck = m_current;
    m_process->disconnect(this);
    m_process->kill();
    m_process->waitForFinished(5000);
    m_process->deleteLater();
    m_process = nullptr;
    if (stuck >= 0) {
        m_current = stuck;
        failCurrentAndContinue(QStringLiteral("Took too long; LibreOffice seems stuck on this file."));
    } else {
        for (int i = m_next; i < m_jobs.size(); ++i)
            Q_EMIT fileFinished(i, BatchConvert::Result::Failed, QStringLiteral("The conversion engine did not start."));
        finish(false);
    }
}

void ConvertRunner::failCurrentAndContinue(const QString &message)
{
    const int index = m_current;
    QFile::remove(BatchConvert::partialPath(m_jobs.at(index).target));
    m_current = -1;
    m_next = index + 1;
    Q_EMIT fileFinished(index, BatchConvert::Result::Failed, message);
    if (m_next >= m_jobs.size())
        finish(false);
    else
        launch();
}

void ConvertRunner::cancel()
{
    if (!m_running)
        return;
    m_cancelled = true;
    m_watchdog.stop();
    if (m_process) {
        m_process->disconnect(this);
        m_process->kill();
        m_process->waitForFinished(5000);
        m_process->deleteLater();
        m_process = nullptr;
    }
    if (m_current >= 0)
        QFile::remove(BatchConvert::partialPath(m_jobs.at(m_current).target));
    finish(true);
}

void ConvertRunner::finish(bool cancelled)
{
    if (!m_running)
        return;
    m_running = false;
    m_watchdog.stop();
    m_jobFile.reset();
    Q_EMIT finished(cancelled);
}
