// SPDX-License-Identifier: GPL-3.0-or-later
#include "languagetoolserver.h"
#include "i18n.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QProcessEnvironment>
#include <QStandardPaths>
#include <QTcpSocket>
#include <QTimer>

#ifdef Q_OS_LINUX
#include <csignal>
#include <sys/prctl.h>
#endif

LanguageToolServer &LanguageToolServer::instance()
{
    static LanguageToolServer server;
    return server;
}

QString LanguageToolServer::classPath(const QString &serverJar, const QString &resourceDir)
{
    // The server jar alone isn't enough everywhere. Arch splits LanguageTool up: the jars sit
    // side by side in /usr/share/java/languagetool (the server jar's manifest doesn't list
    // them), and the rules and word lists live in /usr/share/languagetool. Put all of it on
    // the class path, as Arch's own launcher does.
    const QFileInfo info(serverJar);
    const QDir dir = info.absoluteDir();
    QStringList entries;
    if (QFileInfo(resourceDir + QStringLiteral("/org/languagetool")).isDir())
        entries << resourceDir;
    entries << info.absoluteFilePath();
    for (const QString &name : dir.entryList({QStringLiteral("*.jar")}, QDir::Files, QDir::Name)) {
        const QString path = dir.filePath(name);
        if (path != info.absoluteFilePath())
            entries << path;
    }
    if (dir.exists(QStringLiteral("libs")))
        entries << dir.filePath(QStringLiteral("libs")) + QStringLiteral("/*");
    return entries.join(QDir::listSeparator());
}

QStringList LanguageToolServer::launchCommand(int port)
{
    const QString portArg = QString::number(port);
    // A server jar, run with Java directly: the most reliable way across packagings.
    QString java = QStandardPaths::findExecutable(QStringLiteral("java"));
    QStringList jars;
#ifdef Q_OS_WIN
    // The Windows installer can carry its own Java and LanguageTool beside penwright.exe.
    const QDir app(QCoreApplication::applicationDirPath());
    if (QFileInfo::exists(app.filePath(QStringLiteral("jre/bin/java.exe"))))
        java = app.filePath(QStringLiteral("jre/bin/java.exe"));
    jars << app.filePath(QStringLiteral("languagetool/languagetool-server.jar"));
#endif
#ifdef Q_OS_MACOS
    // Apps started from the Dock don't see Homebrew's PATH, and /usr/bin/java is only a stub
    // that asks to install Java. Homebrew's LanguageTool brings its own Java (openjdk).
    for (const char *jdk : {"/opt/homebrew/opt/openjdk/bin/java", "/usr/local/opt/openjdk/bin/java"}) {
        if (QFileInfo::exists(QLatin1String(jdk))) {
            java = QLatin1String(jdk);
            break;
        }
    }
#endif
    jars << QStringList{
        QStringLiteral("/usr/share/java/languagetool/languagetool-server.jar"), // Arch
        QStringLiteral("/usr/share/languagetool/languagetool-server.jar"),
        QStringLiteral("/opt/languagetool/languagetool-server.jar"),
        // Homebrew on a Mac (Apple silicon, then Intel)
        QStringLiteral("/opt/homebrew/opt/languagetool/libexec/languagetool-server.jar"),
        QStringLiteral("/usr/local/opt/languagetool/libexec/languagetool-server.jar"),
    };
    // A downloaded copy unpacked into Penwright's data folder also works.
    const QDir local(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation));
    for (const QString &dir : local.entryList({QStringLiteral("LanguageTool*")}, QDir::Dirs, QDir::Name | QDir::Reversed))
        jars << local.filePath(dir + QStringLiteral("/languagetool-server.jar"));
    if (!java.isEmpty()) {
        for (const QString &jar : std::as_const(jars)) {
            if (QFileInfo::exists(jar))
                return {java, QStringLiteral("-cp"), classPath(jar), QStringLiteral("org.languagetool.server.HTTPServer"),
                        QStringLiteral("--port"), portArg};
        }
    }
    // The packaged launcher script, which accepts --http to run as a server. (Arch's script
    // runs $JAVA_HOME/bin/java, so ensureRunning sets JAVA_HOME when it isn't set.)
    const QString launcher = QStandardPaths::findExecutable(QStringLiteral("languagetool"));
    if (!launcher.isEmpty())
        return {launcher, QStringLiteral("--http"), QStringLiteral("--port"), portArg};
    return {};
}

bool LanguageToolServer::portAnswers(const QString &host, int port, int timeoutMs) const
{
    QTcpSocket socket;
    socket.connectToHost(host, quint16(port));
    return socket.waitForConnected(timeoutMs);
}

void LanguageToolServer::ensureRunning(bool enabled, const QUrl &url)
{
    m_url = url;
    if (!enabled) {
        setStatus(Status::Off);
        return;
    }
    const QString host = url.host();
    const bool local = host == QLatin1String("localhost") || host == QLatin1String("127.0.0.1") || host == QLatin1String("::1");
    if (!local) {
        setStatus(Status::Remote);
        return;
    }
    const int port = url.port(8081);
    if (portAnswers(host, port, 300)) {
        setStatus(Status::Running);
        return;
    }
    if (m_process && m_process->state() != QProcess::NotRunning) {
        setStatus(Status::Starting);
        return;
    }
    const QStringList command = launchCommand(port);
    if (command.isEmpty()) {
        setStatus(Status::Unavailable);
        return;
    }
    m_process = new QProcess(this);
    m_process->setProgram(command.first());
    m_process->setArguments(command.mid(1));
    if (!qEnvironmentVariableIsSet("JAVA_HOME")) {
        // Arch's launcher script runs $JAVA_HOME/bin/java.
        const QString java = QStandardPaths::findExecutable(QStringLiteral("java"));
        if (!java.isEmpty()) {
            QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
            env.insert(QStringLiteral("JAVA_HOME"), QFileInfo(QFileInfo(java).canonicalFilePath()).dir().absolutePath().chopped(4));
            m_process->setProcessEnvironment(env);
        }
    }
    m_process->setProcessChannelMode(QProcess::MergedChannels);
    m_process->setStandardOutputFile(QProcess::nullDevice());
    // If Penwright dies, take the server with it.
#ifdef Q_OS_LINUX
    m_process->setChildProcessModifier([] { ::prctl(PR_SET_PDEATHSIG, SIGTERM); });
#endif
    connect(m_process, &QProcess::finished, this, [this] {
        if (m_status == Status::Starting || m_status == Status::Running)
            setStatus(Status::Failed);
    });
    m_process->start();
    setStatus(Status::Starting);
    waitForStartup(60); // LanguageTool takes a few seconds to load its rules
}

void LanguageToolServer::waitForStartup(int attemptsLeft)
{
    QTimer::singleShot(1000, this, [this, attemptsLeft] {
        if (m_status != Status::Starting)
            return;
        if (portAnswers(m_url.host(), m_url.port(8081), 200))
            setStatus(Status::Running);
        else if (attemptsLeft > 0)
            waitForStartup(attemptsLeft - 1);
        else
            setStatus(Status::Failed);
    });
}

void LanguageToolServer::stop()
{
    if (!m_process)
        return;
    m_process->disconnect(this);
    m_process->terminate();
    if (!m_process->waitForFinished(2000))
        m_process->kill();
    delete m_process;
    m_process = nullptr;
}

void LanguageToolServer::setStatus(Status status)
{
    if (status == m_status)
        return;
    m_status = status;
    Q_EMIT statusChanged(status);
}

QString LanguageToolServer::statusText() const
{
    switch (m_status) {
    case Status::Off:
        return i18n("Grammar checking is off.");
    case Status::Remote:
        return i18n("Using the LanguageTool server at %1.", m_url.toString());
    case Status::Running:
        return i18n("LanguageTool is running at %1.", m_url.toString());
    case Status::Starting:
        return i18n("Starting LanguageTool…");
    case Status::Unavailable:
        return i18n("LanguageTool is not installed. Install the \"languagetool\" package for grammar checking.");
    case Status::Failed:
        return i18n("LanguageTool could not be started.");
    }
    return {};
}
