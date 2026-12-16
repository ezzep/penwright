// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "lokcommands.h"

#include <QFrame>
#include <QPointer>

class LokDocument;
class QAction;
class QLabel;
class QLineEdit;
class QToolButton;
class QPushButton;

/// The Find & Replace bar that sits above the page, as in Word Pro: find text, replacement,
/// back and forward buttons, Replace and Replace All, options, and a Done button.
/// The searching itself is LibreOffice's (.uno:ExecuteSearch).
class FindReplaceBar : public QFrame
{
    Q_OBJECT
public:
    explicit FindReplaceBar(QWidget *parent = nullptr);

    void setDocument(LokDocument *doc);

    /// Shows the bar with the find field focused. A short one-line @p selection becomes the find text.
    void showFind(const QString &selection = QString());
    /// Shows the bar with the replace field focused.
    void showReplace(const QString &selection = QString());

    void findNext();
    void findPrevious();
    void replace();
    void replaceAll();

    QString findText() const;
    QString statusText() const;
    LokCommands::SearchOptions options() const;
    void setOptions(bool matchCase, bool wholeWords, bool regularExpression);

Q_SIGNALS:
    /// The bar was closed with Done or Esc; the document should take the focus back.
    void closed();

private:
    enum class Pending { None, Find, CountForReplaceAll };
    void run(LokCommands::SearchCommand command, bool backward = false);
    void onFound(const QString &text, int count, bool all);
    void onNotFound(const QString &text);
    void setStatus(const QString &text, bool problem = false);
    void prefill(const QString &selection);
    void saveOptions() const;
    void updateButtons();

    QPointer<LokDocument> m_doc;
    QLineEdit *m_find = nullptr;
    QLineEdit *m_replace = nullptr;
    QToolButton *m_previous = nullptr;
    QToolButton *m_next = nullptr;
    QPushButton *m_replaceOne = nullptr;
    QPushButton *m_replaceAll = nullptr;
    QToolButton *m_optionsButton = nullptr;
    QAction *m_matchCase = nullptr;
    QAction *m_wholeWords = nullptr;
    QAction *m_regex = nullptr;
    QLabel *m_status = nullptr;
    Pending m_pending = Pending::None;
    QString m_pendingText;
};
