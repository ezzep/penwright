// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QTimer>
#include <QUrl>
#include <QWidget>

class QLabel;
class QVBoxLayout;
class QWebEngineView;

/// The Claude panel: claude.ai in a small browser of its own, beside the document, signed in
/// with the user's normal account. Only text the user sends with "Send Selection" is put into
/// the chat box, and the user presses Enter: nothing is ever submitted on its own.
///
/// The web engine starts the first time the panel is shown, so it costs nothing until then.
class ClaudePanel : public QWidget
{
    Q_OBJECT
public:
    explicit ClaudePanel(QWidget *parent = nullptr);
    ~ClaudePanel() override;

    /// Puts @p text into the chat box, now or as soon as there is one (after signing in).
    void addToChat(const QString &text);
    bool hasPendingText() const { return !m_pending.isEmpty(); }

    QWebEngineView *view() const { return m_view; }
    QSize sizeHint() const override { return {400, 600}; }

    /// Panels made after this open @p home instead of claude.ai.
    static void setHomeForTesting(const QUrl &home);

    /// Closes the browser profile so the sign-in is on disk. Call once, after every window is gone.
    static void shutdown();

Q_SIGNALS:
    void sendSelectionRequested();
    /// The pending text is in the chat box.
    void textAdded();

protected:
    void showEvent(QShowEvent *event) override;
    bool event(QEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void createView();
    void tryInsert();
    void updateNote();

    QUrl m_home;
    QString m_pending;
    bool m_inserting = false;
    QTimer m_retry;
    QVBoxLayout *m_layout = nullptr;
    QLabel *m_note = nullptr;
    QWebEngineView *m_view = nullptr;
};
