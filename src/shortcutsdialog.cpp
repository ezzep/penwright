// SPDX-License-Identifier: GPL-3.0-or-later
#include "shortcutsdialog.h"
#include "i18n.h"

#include <QAction>
#include <QApplication>
#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QKeySequenceEdit>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QSettings>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace
{
QString settingsKey(const QString &name)
{
    return QStringLiteral("Shortcuts/") + name;
}

QString plainText(const QAction *a)
{
    QString t = a->text();
    t.remove(QLatin1Char('&'));
    t.remove(QStringLiteral("…"));
    return t;
}

QKeySequence defaultOf(const QAction *a)
{
    return a->property("defaultShortcut").value<QKeySequence>();
}
}

QKeySequence ShortcutsDialog::saved(const QString &name, const QKeySequence &fallback)
{
    QSettings settings;
    if (!settings.contains(settingsKey(name)))
        return fallback;
    return QKeySequence(settings.value(settingsKey(name)).toString(), QKeySequence::PortableText);
}

void ShortcutsDialog::applyEverywhere(const QString &name, const QKeySequence &key)
{
    for (QWidget *w : QApplication::topLevelWidgets()) {
        for (QAction *a : w->findChildren<QAction *>(name))
            a->setShortcut(key);
    }
}

ShortcutsDialog::ShortcutsDialog(const QHash<QString, QAction *> &actions, QWidget *parent)
    : QDialog(parent)
    , m_actions(actions)
{
    setWindowTitle(i18n("Configure Keyboard Shortcuts"));
    resize(560, 520);
    auto *layout = new QVBoxLayout(this);

    m_search = new QLineEdit(this);
    m_search->setPlaceholderText(i18n("Search…"));
    m_search->setClearButtonEnabled(true);
    layout->addWidget(m_search);

    m_tree = new QTreeWidget(this);
    m_tree->setColumnCount(2);
    m_tree->setHeaderLabels({i18n("Action"), i18n("Shortcut")});
    m_tree->setRootIsDecorated(false);
    m_tree->setSortingEnabled(true);
    for (auto it = m_actions.cbegin(); it != m_actions.cend(); ++it) {
        auto *item = new QTreeWidgetItem(m_tree, {plainText(it.value()), it.value()->shortcut().toString(QKeySequence::NativeText)});
        item->setIcon(0, it.value()->icon());
        item->setData(0, Qt::UserRole, it.key());
    }
    m_tree->sortByColumn(0, Qt::AscendingOrder);
    m_tree->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    layout->addWidget(m_tree, 1);

    auto *row = new QHBoxLayout;
    row->addWidget(new QLabel(i18n("Shortcut:"), this));
    m_edit = new QKeySequenceEdit(this);
    m_edit->setEnabled(false);
    row->addWidget(m_edit, 1);
    auto *clear = new QPushButton(i18n("None"), this);
    auto *reset = new QPushButton(i18n("Default"), this);
    row->addWidget(clear);
    row->addWidget(reset);
    layout->addLayout(row);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel | QDialogButtonBox::RestoreDefaults, this);
    layout->addWidget(buttons);

    const auto setCurrent = [this](const QKeySequence &key) {
        QTreeWidgetItem *item = m_tree->currentItem();
        if (!item)
            return;
        const QString name = item->data(0, Qt::UserRole).toString();
        // Only one action may own a shortcut: warn and take it over.
        if (!key.isEmpty()) {
            for (int i = 0; i < m_tree->topLevelItemCount(); ++i) {
                QTreeWidgetItem *other = m_tree->topLevelItem(i);
                if (other == item || QKeySequence(other->text(1), QKeySequence::NativeText) != key)
                    continue;
                if (QMessageBox::question(this, windowTitle(),
                                          i18n("%1 is already used by \"%2\". Use it for \"%3\" instead?",
                                               key.toString(QKeySequence::NativeText), other->text(0), item->text(0)))
                    != QMessageBox::Yes) {
                    m_edit->setKeySequence(QKeySequence(item->text(1), QKeySequence::NativeText));
                    return;
                }
                other->setText(1, QString());
                m_edited.insert(other->data(0, Qt::UserRole).toString(), QKeySequence());
            }
        }
        item->setText(1, key.toString(QKeySequence::NativeText));
        m_edited.insert(name, key);
    };

    connect(m_search, &QLineEdit::textChanged, this, &ShortcutsDialog::filter);
    connect(m_tree, &QTreeWidget::currentItemChanged, this, &ShortcutsDialog::selectionChanged);
    connect(m_edit, &QKeySequenceEdit::editingFinished, this, [this, setCurrent] { setCurrent(m_edit->keySequence()); });
    connect(clear, &QPushButton::clicked, this, [this, setCurrent] {
        m_edit->clear();
        setCurrent(QKeySequence());
    });
    connect(reset, &QPushButton::clicked, this, [this, setCurrent] {
        if (QTreeWidgetItem *item = m_tree->currentItem()) {
            const QKeySequence key = defaultOf(m_actions.value(item->data(0, Qt::UserRole).toString()));
            m_edit->setKeySequence(key);
            setCurrent(key);
        }
    });
    connect(buttons->button(QDialogButtonBox::RestoreDefaults), &QPushButton::clicked, this, [this] {
        for (int i = 0; i < m_tree->topLevelItemCount(); ++i) {
            QTreeWidgetItem *item = m_tree->topLevelItem(i);
            const QString name = item->data(0, Qt::UserRole).toString();
            const QKeySequence key = defaultOf(m_actions.value(name));
            item->setText(1, key.toString(QKeySequence::NativeText));
            m_edited.insert(name, key);
        }
        selectionChanged();
    });
    connect(buttons, &QDialogButtonBox::accepted, this, &ShortcutsDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &ShortcutsDialog::reject);
}

void ShortcutsDialog::filter(const QString &text)
{
    for (int i = 0; i < m_tree->topLevelItemCount(); ++i) {
        QTreeWidgetItem *item = m_tree->topLevelItem(i);
        item->setHidden(!text.isEmpty() && !item->text(0).contains(text, Qt::CaseInsensitive)
                        && !item->text(1).contains(text, Qt::CaseInsensitive));
    }
}

void ShortcutsDialog::selectionChanged()
{
    QTreeWidgetItem *item = m_tree->currentItem();
    m_edit->setEnabled(item);
    m_edit->setKeySequence(item ? QKeySequence(item->text(1), QKeySequence::NativeText) : QKeySequence());
}

void ShortcutsDialog::accept()
{
    QSettings settings;
    for (auto it = m_edited.cbegin(); it != m_edited.cend(); ++it) {
        QAction *action = m_actions.value(it.key());
        if (!action)
            continue;
        if (it.value() == defaultOf(action))
            settings.remove(settingsKey(it.key()));
        else
            settings.setValue(settingsKey(it.key()), it.value().toString(QKeySequence::PortableText));
        applyEverywhere(it.key(), it.value());
    }
    QDialog::accept();
}
