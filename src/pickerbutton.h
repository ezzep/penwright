// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QStringList>
#include <QToolButton>
#include <functional>

class QLineEdit;
class QListWidget;
class QMenu;

/// A status bar button that opens a searchable list, like Word Pro's
/// clickable status bar. Recently picked items are listed first.
class PickerButton : public QToolButton
{
    Q_OBJECT
public:
    explicit PickerButton(const QString &placeholder, QWidget *parent = nullptr);

    /// Called each time the list opens, so it always shows current choices.
    void setItemsProvider(std::function<QStringList()> provider) { m_provider = std::move(provider); }
    void setCurrent(const QString &text);
    QString current() const { return m_current; }
    /// How many recent picks to keep on top (0 turns it off).
    void setRecentCount(int count) { m_recentCount = count; }
    /// Allow typing a value that is not in the list (e.g. a font size of 13.5).
    void setAcceptsFreeText(bool accept) { m_freeText = accept; }

Q_SIGNALS:
    void picked(const QString &text);

private:
    void populate(const QString &filter);
    void choose(const QString &text);

    QMenu *m_menu;
    QLineEdit *m_search;
    QListWidget *m_list;
    std::function<QStringList()> m_provider;
    QStringList m_items;
    QStringList m_recent;
    QString m_current;
    QString m_placeholder;
    int m_recentCount = 0;
    bool m_freeText = false;
};
