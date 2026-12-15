// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QObject>
#include <QProcess>
#include <QUrl>

/// Makes sure a LanguageTool server is answering for grammar checking.
///
/// LibreOffice's built-in LanguageTool checker sends each paragraph to the server named
/// in the settings. When that is this computer and nothing answers, Penwright starts the
/// locally installed LanguageTool (Arch: the "languagetool" package) and stops it on exit.
class LanguageToolServer : public QObject
{
    Q_OBJECT
public:
    enum class Status {
        Off,         ///< grammar checking is turned off
        Remote,      ///< a server on another computer; not probed
        Running,     ///< something already answers on the local port
        Starting,    ///< we launched LanguageTool and are waiting for it
        Unavailable, ///< nothing answers and LanguageTool isn't installed
        Failed,      ///< we launched it but it exited
    };
    Q_ENUM(Status)

    static LanguageToolServer &instance();

    /// Checks @p url and starts a local server if needed. Returns at once; watch statusChanged().
    void ensureRunning(bool enabled, const QUrl &url);
    /// Stops the server if Penwright started it.
    void stop();

    Status status() const { return m_status; }
    QString statusText() const;
    /// How Penwright would start LanguageTool here, or empty if it can't find it.
    static QStringList launchCommand(int port);
    /// The Java class path for a LanguageTool server jar, with the jars and rule files it needs.
    static QString classPath(const QString &serverJar, const QString &resourceDir = QStringLiteral("/usr/share/languagetool"));

Q_SIGNALS:
    void statusChanged(LanguageToolServer::Status status);

private:
    LanguageToolServer() = default;
    void setStatus(Status status);
    bool portAnswers(const QString &host, int port, int timeoutMs) const;
    void waitForStartup(int attemptsLeft);

    Status m_status = Status::Off;
    QProcess *m_process = nullptr;
    QUrl m_url;
};
