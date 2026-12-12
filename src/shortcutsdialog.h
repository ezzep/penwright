// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QDialog>
#include <QHash>
#include <QKeySequence>

class QAction;
class QTreeWidget;
class QKeySequenceEdit;
class QLineEdit;

/// Keyboard shortcut editor for builds without KDE Frameworks (KDE builds use KXmlGui's own).
/// Custom shortcuts are kept in the settings under "Shortcuts/<action name>".
class ShortcutsDialog : public QDialog
{
    Q_OBJECT
public:
    ShortcutsDialog(const QHash<QString, QAction *> &actions, QWidget *parent = nullptr);

    /// Saved shortcut for @p name, or @p fallback when the user never changed it.
    static QKeySequence saved(const QString &name, const QKeySequence &fallback);
    /// Applies a changed shortcut to every open window's action called @p name.
    static void applyEverywhere(const QString &name, const QKeySequence &key);

private:
    void accept() override;
    void filter(const QString &text);
    void selectionChanged();

    QHash<QString, QAction *> m_actions;
    QHash<QString, QKeySequence> m_edited; // name -> new key
    QTreeWidget *m_tree = nullptr;
    QKeySequenceEdit *m_edit = nullptr;
    QLineEdit *m_search = nullptr;
};
