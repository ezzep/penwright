// SPDX-License-Identifier: GPL-3.0-or-later
#include "claudepanel.h"
#include "i18n.h"

#include <QChildEvent>
#include <QClipboard>
#include <QDeadlineTimer>
#include <QDesktopServices>
#include <QDialog>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QKeyEvent>
#include <QLabel>
#include <QMessageBox>
#include <QStandardPaths>
#include <QThread>
#include <QToolButton>
#include <QVBoxLayout>
#include <QWebEngineDownloadRequest>
#include <QWebEngineNewWindowRequest>
#include <QWebEnginePage>
#include <QWebEngineProfile>
#include <QWebEngineScript>
#include <QWebEngineSettings>
#include <QWebEngineView>

#include <algorithm>

namespace
{
QWebEngineProfile *s_profile = nullptr;
QUrl s_testHome;

void saveDownload(QWebEngineDownloadRequest *download)
{
    QWidget *window = nullptr;
    if (download->page()) {
        if (auto *view = QWebEngineView::forPage(download->page()))
            window = view->window();
    }
    const QString folder = QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);
    const QString path = QFileDialog::getSaveFileName(window, i18n("Save File from Claude"),
                                                      QDir(folder).filePath(download->suggestedFileName()));
    if (path.isEmpty()) {
        download->cancel();
        return;
    }
    download->setDownloadDirectory(QFileInfo(path).absolutePath());
    download->setDownloadFileName(QFileInfo(path).fileName());
    QObject::connect(download, &QWebEngineDownloadRequest::stateChanged, download,
                     [download, path](QWebEngineDownloadRequest::DownloadState state) {
                         if (state == QWebEngineDownloadRequest::DownloadInterrupted)
                             QMessageBox::warning(nullptr, i18n("Could Not Save"),
                                                  i18n("Could not save %1.\n\n%2", path, download->interruptReasonString()));
                     });
    download->accept();
}

/// Whether this process has files open in @p folder (Linux only, like the panel).
bool hasOpenFiles(const QString &folder)
{
    const auto fds = QDir(QStringLiteral("/proc/self/fd")).entryInfoList(QDir::Files | QDir::System);
    return std::any_of(fds.begin(), fds.end(), [&](const QFileInfo &fd) { return fd.symLinkTarget().startsWith(folder); });
}

/// One profile for every window, with its own folder: the sign-in is remembered between runs,
/// and shared with no other browser.
QWebEngineProfile *claudeProfile()
{
    if (!s_profile) {
        s_profile = new QWebEngineProfile(QStringLiteral("claude"));
        s_profile->setPersistentStoragePath(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation)
                                            + QStringLiteral("/claude"));
        s_profile->setCachePath(QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + QStringLiteral("/claude"));
        // Claude's "Copy" buttons.
        s_profile->settings()->setAttribute(QWebEngineSettings::JavascriptCanAccessClipboard, true);
        QObject::connect(s_profile, &QWebEngineProfile::downloadRequested, s_profile, saveDownload);
    }
    return s_profile;
}

void openInBrowser(const QUrl &url)
{
    if (url.scheme() == QLatin1String("https") || url.scheme() == QLatin1String("http")
        || url.scheme() == QLatin1String("mailto"))
        QDesktopServices::openUrl(url);
}

bool isWithin(const QString &host, QLatin1String domain)
{
    return host == domain || host.endsWith(QLatin1Char('.') + domain);
}

/// Links that lead away from Claude open in the user's browser; the panel stays on the chat.
class ClaudePage : public QWebEnginePage
{
public:
    ClaudePage(const QUrl &home, QObject *parent)
        : QWebEnginePage(claudeProfile(), parent)
        , m_home(home.host())
    {
    }

protected:
    bool acceptNavigationRequest(const QUrl &url, NavigationType type, bool mainFrame) override
    {
        const QString host = url.host();
        if (mainFrame && type == NavigationTypeLinkClicked && !host.isEmpty() && host != m_home
            && !isWithin(host, QLatin1String("claude.ai")) && !isWithin(host, QLatin1String("claude.com"))
            && !isWithin(host, QLatin1String("anthropic.com"))) {
            openInBrowser(url);
            return false;
        }
        return true;
    }

private:
    QString m_home;
};

/// Keys that still reach Penwright while the chat has the focus. Everything else is the chat's,
/// so that Ctrl+B, Ctrl+Z or Ctrl+Enter there never change the document.
bool isWindowKey(const QKeyEvent *key)
{
    const auto mods = key->modifiers() & (Qt::ControlModifier | Qt::ShiftModifier | Qt::AltModifier | Qt::MetaModifier);
    if (mods == Qt::ControlModifier) {
        switch (key->key()) {
        case Qt::Key_S: case Qt::Key_N: case Qt::Key_O: case Qt::Key_P: case Qt::Key_W: case Qt::Key_Q:
            return true;
        }
    } else if (mods == (Qt::ControlModifier | Qt::ShiftModifier)) {
        switch (key->key()) {
        case Qt::Key_F: case Qt::Key_I: case Qt::Key_J: case Qt::Key_K: case Qt::Key_L:
            return true;
        }
    }
    return mods == Qt::AltModifier; // menus
}

// Runs in the page. Pastes into the chat box the way Ctrl+V would, at the end of what is
// already there; returns false while there is no chat box (loading, signing in).
const char kInsertScript[] = R"((function(host, text) {
    if (location.hostname !== host)
        return false;
    const usable = e => e.isContentEditable && e.getClientRects().length > 0;
    const box = [...document.querySelectorAll('[data-testid="chat-input"]')].find(usable)
        || [...document.querySelectorAll('[contenteditable="true"]')].filter(usable).pop();
    if (!box)
        return false;
    box.focus();
    const end = document.createRange();
    end.selectNodeContents(box);
    end.collapse(false);
    const selection = getSelection();
    selection.removeAllRanges();
    selection.addRange(end);
    if (/\S[^\n]*$/.test(box.innerText)) // after what is typed there, not run into it
        text = '\n\n' + text;
    const data = new DataTransfer();
    data.setData('text/plain', text);
    const paste = new ClipboardEvent('paste', {clipboardData: data, bubbles: true, cancelable: true});
    if (box.dispatchEvent(paste))
        document.execCommand('insertText', false, text);
    return true;
}))";
}

ClaudePanel::ClaudePanel(QWidget *parent)
    : QWidget(parent)
    , m_home(s_testHome.isEmpty() ? QUrl(QStringLiteral("https://claude.ai/new")) : s_testHome)
{
    m_layout = new QVBoxLayout(this);
    m_layout->setContentsMargins(0, 0, 0, 0);
    m_layout->setSpacing(0);
    auto *row = new QHBoxLayout;
    row->setContentsMargins(4, 2, 4, 2);
    const auto button = [&](const QString &icon, const QString &text, const QString &tip) {
        auto *b = new QToolButton(this);
        b->setIcon(QIcon::fromTheme(icon));
        b->setText(text);
        b->setToolTip(tip);
        b->setAutoRaise(true);
        b->setFocusPolicy(Qt::NoFocus);
        row->addWidget(b);
        return b;
    };
    QToolButton *send = button(QStringLiteral("document-send"), i18n("Send Selection"),
                               i18n("Put the text selected in the document into the chat box"));
    send->setObjectName(QStringLiteral("claudeSendSelection"));
    send->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    connect(send, &QToolButton::clicked, this, &ClaudePanel::sendSelectionRequested);
    row->addStretch(1);
    connect(button(QStringLiteral("document-new"), i18n("New"), i18n("New chat")), &QToolButton::clicked, this, [this] {
        if (m_view)
            m_view->load(m_home);
    });
    connect(button(QStringLiteral("view-refresh"), i18n("Reload"), i18n("Reload")), &QToolButton::clicked, this, [this] {
        if (m_view)
            m_view->reload();
    });
    connect(button(QStringLiteral("internet-web-browser"), i18n("Browser"), i18n("Open this chat in your browser")),
            &QToolButton::clicked, this, [this] { openInBrowser(m_view ? m_view->url() : m_home); });
    m_layout->addLayout(row);

    m_note = new QLabel(this);
    m_note->setObjectName(QStringLiteral("claudeNote"));
    m_note->setWordWrap(true);
    m_note->setMargin(6);
    m_note->hide();
    connect(m_note, &QLabel::linkActivated, this, [this] {
        QGuiApplication::clipboard()->setText(m_pending);
        m_pending.clear();
        updateNote();
    });
    m_layout->addWidget(m_note);

    m_retry.setInterval(500);
    connect(&m_retry, &QTimer::timeout, this, &ClaudePanel::tryInsert);
}

ClaudePanel::~ClaudePanel() = default;

void ClaudePanel::setHomeForTesting(const QUrl &home)
{
    s_testHome = home;
}

void ClaudePanel::shutdown()
{
    if (!s_profile)
        return;
    const QString storage = QFileInfo(s_profile->persistentStoragePath()).canonicalFilePath() + QLatin1Char('/');
    delete s_profile;
    s_profile = nullptr;
    // The web engine still writes cookies on its own threads for a moment. Leaving before that
    // (LokEngine::exitNow ends the process at once) could lose a sign-in made just now.
    for (QDeadlineTimer limit(3000); hasOpenFiles(storage) && !limit.hasExpired();)
        QThread::msleep(2);
}

void ClaudePanel::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    if (!m_view)
        createView();
}

void ClaudePanel::createView()
{
    m_view = new QWebEngineView(this);
    m_view->setMinimumSize(200, 120);
    m_view->installEventFilter(this); // see eventFilter
    auto *page = new ClaudePage(m_home, m_view);
    m_view->setPage(page);
    m_layout->addWidget(m_view, 1);

    connect(page, &QWebEnginePage::newWindowRequested, this, [this](QWebEngineNewWindowRequest &request) {
        if (request.destination() != QWebEngineNewWindowRequest::InNewDialog) {
            openInBrowser(request.requestedUrl());
            return;
        }
        // A sign-in window reports back to the page that opened it, so it has to be ours.
        auto *dialog = new QDialog(this);
        dialog->setAttribute(Qt::WA_DeleteOnClose);
        dialog->setWindowTitle(i18n("Claude"));
        dialog->resize(520, 680);
        auto *layout = new QVBoxLayout(dialog);
        layout->setContentsMargins(0, 0, 0, 0);
        auto *popup = new QWebEngineView(dialog);
        popup->setPage(new QWebEnginePage(claudeProfile(), popup));
        layout->addWidget(popup);
        connect(popup->page(), &QWebEnginePage::windowCloseRequested, dialog, &QDialog::close);
        connect(popup, &QWebEngineView::titleChanged, dialog, [dialog, popup] {
            dialog->setWindowTitle(popup->url().host() + QStringLiteral(" - ") + popup->title());
        });
        request.openIn(popup->page());
        dialog->show();
    });
    connect(page, &QWebEnginePage::renderProcessTerminated, this,
            [this](QWebEnginePage::RenderProcessTerminationStatus status) {
                m_inserting = false;
                if (status != QWebEnginePage::NormalTerminationStatus) {
                    m_note->setText(i18n("The Claude page stopped working. Use Reload to bring it back."));
                    m_note->show();
                }
            });
    connect(page, &QWebEnginePage::loadStarted, this, [this] {
        m_inserting = false;
        updateNote();
    });
    m_view->load(m_home);
}

bool ClaudePanel::event(QEvent *event)
{
    // Keys the page had no use for come back here, where they would be tried as shortcuts again.
    if ((event->type() == QEvent::ShortcutOverride || event->type() == QEvent::KeyPress)
        && !isWindowKey(static_cast<QKeyEvent *>(event))) {
        event->accept();
        return true;
    }
    return QWidget::event(event);
}

bool ClaudePanel::eventFilter(QObject *watched, QEvent *event)
{
    // The web engine takes keys through a child widget it makes by itself, now and then a new one.
    if (watched == m_view && event->type() == QEvent::ChildAdded) {
        QObject *child = static_cast<QChildEvent *>(event)->child();
        if (child->isWidgetType())
            child->installEventFilter(this);
    } else if (event->type() == QEvent::ShortcutOverride && !isWindowKey(static_cast<QKeyEvent *>(event))) {
        event->accept();
        return true;
    }
    return QWidget::eventFilter(watched, event);
}

void ClaudePanel::addToChat(const QString &text)
{
    if (text.trimmed().isEmpty())
        return;
    if (!m_pending.isEmpty())
        m_pending += QStringLiteral("\n\n");
    m_pending += text.trimmed();
    m_retry.start();
    tryInsert();
}

void ClaudePanel::tryInsert()
{
    if (m_pending.isEmpty()) {
        m_retry.stop();
        return;
    }
    updateNote();
    if (!m_view || m_inserting)
        return;
    m_inserting = true;
    const QString text = m_pending;
    const QByteArray args = QJsonDocument(QJsonArray{m_home.host(), text + QStringLiteral("\n\n")}).toJson(QJsonDocument::Compact);
    const QString script = QString::fromLatin1(kInsertScript) + QStringLiteral("(...") + QString::fromUtf8(args)
        + QLatin1Char(')');
    // Its own script world: the page's code can't see or change what runs here.
    m_view->page()->runJavaScript(script, QWebEngineScript::ApplicationWorld, [this, text](const QVariant &done) {
        m_inserting = false;
        if (!done.toBool() || !m_pending.startsWith(text))
            return;
        m_pending = m_pending.mid(text.size()).trimmed(); // more may have been sent meanwhile
        updateNote();
        m_view->setFocus();
        Q_EMIT textAdded();
    });
}

void ClaudePanel::updateNote()
{
    m_note->setVisible(!m_pending.isEmpty());
    if (!m_pending.isEmpty())
        m_note->setText(i18n("Your selection goes into the chat box when Claude is ready. Sign in below if asked, "
                             "or <a href=\"copy\">copy it instead</a>."));
}
