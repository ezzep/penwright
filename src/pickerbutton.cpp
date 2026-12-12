// SPDX-License-Identifier: GPL-3.0-or-later
#include "pickerbutton.h"
#include "i18n.h"

#include <QKeyEvent>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QVBoxLayout>
#include <QWidgetAction>

namespace
{
/// Lets arrow keys and Enter in the search field drive the list.
class SearchKeys : public QObject
{
public:
    SearchKeys(QListWidget *list, std::function<void()> accept, QObject *parent)
        : QObject(parent), m_list(list), m_accept(std::move(accept)) {}

    bool eventFilter(QObject *, QEvent *event) override
    {
        if (event->type() != QEvent::KeyPress)
            return false;
        auto *key = static_cast<QKeyEvent *>(event);
        int row = m_list->currentRow();
        switch (key->key()) {
        case Qt::Key_Down:
            for (int r = row + 1; r < m_list->count(); ++r)
                if (m_list->item(r)->flags() & Qt::ItemIsSelectable) { m_list->setCurrentRow(r); break; }
            return true;
        case Qt::Key_Up:
            for (int r = row - 1; r >= 0; --r)
                if (m_list->item(r)->flags() & Qt::ItemIsSelectable) { m_list->setCurrentRow(r); break; }
            return true;
        case Qt::Key_Return:
        case Qt::Key_Enter:
            m_accept();
            return true;
        default:
            return false;
        }
    }

private:
    QListWidget *m_list;
    std::function<void()> m_accept;
};
}

PickerButton::PickerButton(const QString &placeholder, QWidget *parent)
    : QToolButton(parent)
    , m_menu(new QMenu(this))
    , m_search(new QLineEdit)
    , m_list(new QListWidget)
    , m_placeholder(placeholder)
{
    setAutoRaise(true);
    setPopupMode(QToolButton::InstantPopup);
    setToolButtonStyle(Qt::ToolButtonTextOnly);
    setText(placeholder);
    setToolTip(placeholder);

    auto *panel = new QWidget;
    auto *layout = new QVBoxLayout(panel);
    layout->setContentsMargins(6, 6, 6, 6);
    m_search->setPlaceholderText(i18n("Search…"));
    m_search->setClearButtonEnabled(true);
    m_list->setMinimumSize(260, 320);
    m_list->setUniformItemSizes(true);
    layout->addWidget(m_search);
    layout->addWidget(m_list);

    auto *action = new QWidgetAction(m_menu);
    action->setDefaultWidget(panel);
    m_menu->addAction(action);
    setMenu(m_menu);

    connect(m_menu, &QMenu::aboutToShow, this, [this] {
        m_items = m_provider ? m_provider() : QStringList();
        m_search->clear();
        populate(QString());
        m_search->setFocus();
    });
    connect(m_search, &QLineEdit::textChanged, this, &PickerButton::populate);
    connect(m_list, &QListWidget::itemActivated, this, [this](QListWidgetItem *item) { choose(item->text()); });
    connect(m_list, &QListWidget::itemClicked, this, [this](QListWidgetItem *item) { choose(item->text()); });
    m_search->installEventFilter(new SearchKeys(m_list, [this] {
        if (QListWidgetItem *item = m_list->currentItem())
            choose(item->text());
        else if (m_freeText && !m_search->text().trimmed().isEmpty())
            choose(m_search->text().trimmed());
    }, this));
}

void PickerButton::setCurrent(const QString &text)
{
    m_current = text;
    setText(text.isEmpty() ? m_placeholder : text);
}

void PickerButton::populate(const QString &filter)
{
    m_list->clear();
    const auto matches = [&](const QString &s) { return filter.isEmpty() || s.contains(filter, Qt::CaseInsensitive); };

    QStringList recent;
    for (const QString &r : std::as_const(m_recent))
        if (m_items.contains(r) && matches(r))
            recent << r;
    for (const QString &r : std::as_const(recent))
        m_list->addItem(r);
    if (!recent.isEmpty()) {
        auto *sep = new QListWidgetItem;
        sep->setFlags(Qt::NoItemFlags);
        sep->setSizeHint(QSize(1, 6));
        m_list->addItem(sep);
    }
    QListWidgetItem *currentItem = nullptr;
    for (const QString &s : std::as_const(m_items)) {
        if (!matches(s))
            continue;
        auto *item = new QListWidgetItem(s, m_list);
        if (s == m_current)
            currentItem = item;
    }
    if (currentItem && filter.isEmpty())
        m_list->setCurrentItem(currentItem);
    else
        for (int r = 0; r < m_list->count(); ++r)
            if (m_list->item(r)->flags() & Qt::ItemIsSelectable) { m_list->setCurrentRow(r); break; }
    if (m_list->currentItem())
        m_list->scrollToItem(m_list->currentItem(), QAbstractItemView::PositionAtCenter);
}

void PickerButton::choose(const QString &text)
{
    if (text.isEmpty())
        return;
    m_menu->close();
    if (m_recentCount > 0) {
        m_recent.removeAll(text);
        m_recent.prepend(text);
        while (m_recent.size() > m_recentCount)
            m_recent.removeLast();
    }
    setCurrent(text);
    Q_EMIT picked(text);
}
