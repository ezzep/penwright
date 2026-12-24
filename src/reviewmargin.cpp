// SPDX-License-Identifier: GPL-3.0-or-later
#include "reviewmargin.h"

#include "documentview.h"
#include "i18n.h"
#include "lokdocument.h"

#include <QApplication>
#include <QFrame>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLocale>
#include <QMenu>
#include <QPainter>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollBar>
#include <QToolButton>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <algorithm>
#include <functional>

namespace
{
constexpr int StripWidth = 260;
constexpr int Gap = 6; // between cards, and around them
constexpr int LongestChange = 160; // characters of added or removed text on a card
constexpr double SmallestFit = 0.6; // don't shrink the page below this to make room

/// A card tells the strip when it's clicked anywhere that isn't a button.
class Card : public QFrame
{
public:
    Card(QWidget *parent, const QColor &color)
        : QFrame(parent)
        , m_color(color)
    {
        setObjectName(QStringLiteral("reviewCard"));
        setCursor(Qt::ArrowCursor);
    }
    std::function<void()> clicked;
    bool active = false;

protected:
    void mousePressEvent(QMouseEvent *event) override
    {
        event->accept();
        if (clicked)
            clicked();
    }
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        p.setPen(QPen(active ? m_color : palette().color(QPalette::Mid), active ? 1.5 : 1.0));
        p.setBrush(palette().color(QPalette::Base));
        p.drawRoundedRect(r, 4, 4);
        // The author's color, the same one their changes have in the text.
        p.setPen(Qt::NoPen);
        p.setBrush(m_color);
        p.drawRoundedRect(QRectF(r.left(), r.top(), 5, r.height()), 2, 2);
    }

private:
    QColor m_color;
};

QToolButton *textButton(const QString &text, const char *icon, QWidget *parent)
{
    auto *button = new QToolButton(parent);
    button->setText(text);
    button->setIcon(QIcon::fromTheme(QString::fromLatin1(icon)));
    button->setIconSize(QSize(16, 16));
    button->setToolButtonStyle(button->icon().isNull() ? Qt::ToolButtonTextOnly : Qt::ToolButtonTextBesideIcon);
    button->setAutoRaise(true);
    button->setFocusPolicy(Qt::NoFocus); // the document or the comment being typed keeps it
    return button;
}

/// "Ezra · 12/24/26 5:44 AM", the name in bold.
QLabel *byline(const QString &author, const QDateTime &when, QWidget *parent)
{
    QString text = QStringLiteral("<b>%1</b>").arg((author.isEmpty() ? i18n("Unknown author") : author).toHtmlEscaped());
    if (when.isValid())
        text += QStringLiteral(" · ") + QLocale().toString(when, QLocale::ShortFormat).toHtmlEscaped();
    auto *label = new QLabel(text, parent);
    label->setTextFormat(Qt::RichText);
    label->setWordWrap(true);
    QFont small = label->font();
    small.setPointSizeF(small.pointSizeF() * 0.9);
    label->setFont(small);
    return label;
}

QLabel *bodyText(const QString &text, QWidget *parent)
{
    auto *label = new QLabel(text, parent);
    label->setTextFormat(Qt::PlainText); // it's someone's words, never markup
    label->setWordWrap(true);
    return label;
}
}

ReviewMargin::ReviewMargin(DocumentView *view)
    : QWidget(view)
    , m_view(view)
{
    setObjectName(QStringLiteral("reviewMargin"));
    hide();

    m_editor = new QWidget(this);
    m_editor->hide();
    auto *column = new QVBoxLayout(m_editor);
    column->setContentsMargins(0, 2, 0, 0);
    column->setSpacing(4);
    m_text = new QPlainTextEdit(m_editor);
    m_text->setObjectName(QStringLiteral("commentText"));
    m_text->setTabChangesFocus(true);
    m_text->setFixedHeight(m_text->fontMetrics().lineSpacing() * 4 + 12);
    m_text->installEventFilter(this);
    column->addWidget(m_text);
    auto *row = new QHBoxLayout;
    row->addStretch(1);
    auto *cancel = new QPushButton(i18n("Cancel"), m_editor);
    cancel->setObjectName(QStringLiteral("commentCancel"));
    m_save = new QPushButton(i18n("Comment"), m_editor);
    m_save->setObjectName(QStringLiteral("commentSave"));
    m_save->setToolTip(i18n("Ctrl+Enter, or click back in the document"));
    for (QPushButton *button : {cancel, m_save}) {
        button->setFocusPolicy(Qt::NoFocus);
        row->addWidget(button);
    }
    column->addLayout(row);
    connect(cancel, &QPushButton::clicked, this, [this] {
        cancelDraft();
        m_view->setFocus();
    });
    connect(m_save, &QPushButton::clicked, this, [this] {
        commitDraft();
        m_view->setFocus();
    });
    connect(m_text, &QPlainTextEdit::textChanged, this, [this] {
        m_save->setEnabled(!m_text->toPlainText().trimmed().isEmpty());
    });
    // Going back to the document saves what was typed. This runs before the click that moved
    // the focus reaches the engine, so a new comment still lands on the text it was started for.
    connect(qApp, &QApplication::focusChanged, this, [this](QWidget *, QWidget *now) {
        if (now == m_view && isWriting() && !m_building)
            commitDraft();
    });

    m_refresh.setSingleShot(true);
    connect(&m_refresh, &QTimer::timeout, this, &ReviewMargin::refresh);
    connect(m_view, &DocumentView::viewChanged, this, [this] {
        if (m_view->viewport()->width() != m_viewWidth)
            makeRoom();
        layoutCards();
    });
}

void ReviewMargin::setDocument(LokDocument *doc)
{
    if (m_doc)
        disconnect(m_doc, nullptr, this, nullptr);
    m_draft = {};
    m_doc = doc;
    m_active.clear();
    m_activeFromCursor = true;
    m_comments.clear();
    m_changes.clear();
    updateItems();
    if (!doc)
        return;
    connect(doc, &LokDocument::reviewChanged, this, [this] { scheduleRefresh(50); });
    connect(doc, &LokDocument::invalidated, this, [this] {
        // Edits move the text the cards belong to.
        if (!m_items.isEmpty())
            scheduleRefresh(400);
    });
    connect(doc, &LokDocument::cursorMoved, this, &ReviewMargin::followCursor);
    scheduleRefresh(200);
}

void ReviewMargin::setShown(bool shown)
{
    m_shown = shown;
    if (!shown)
        commitDraft();
    updateItems();
}

void ReviewMargin::scheduleRefresh(int ms)
{
    // Not restarted by every keystroke: while someone types without a pause, cards still follow.
    if (!m_refresh.isActive() || m_refresh.remainingTime() > ms)
        m_refresh.start(ms);
}

void ReviewMargin::refresh()
{
    m_refresh.stop();
    const int comments = commentCount();
    const int changes = changeCount();
    m_comments = Review::comments(m_doc);
    m_changes = Review::changes(m_doc);
    if (!m_comments.isEmpty() || !m_changes.isEmpty())
        m_colors = Review::authorColors(m_doc);
    // Undo can take away the comment that is being answered or edited.
    if (m_draft.mode == Draft::Reply || m_draft.mode == Draft::Edit) {
        const uint id = m_draft.mode == Draft::Edit ? m_draft.comment : m_draft.thread;
        if (std::none_of(m_comments.cbegin(), m_comments.cend(), [id](const Review::Comment &c) { return c.id == id; }))
            m_draft = {};
    }
    updateItems();
    if (comments != commentCount() || changes != changeCount())
        Q_EMIT countsChanged();
}

int ReviewMargin::commentCount() const
{
    return int(std::count_if(m_comments.cbegin(), m_comments.cend(), [](const Review::Comment &c) { return c.thread == c.id; }));
}

QColor ReviewMargin::colorFor(const QString &author) const
{
    const auto known = m_colors.constFind(author);
    if (known != m_colors.constEnd())
        return *known;
    return QColor::fromHsv(int(qHash(author, 0) % 360), 170, 170);
}

void ReviewMargin::updateItems()
{
    m_items.clear();
    QHash<uint, int> threads;
    for (const Review::Comment &c : std::as_const(m_comments)) {
        if (c.thread == c.id) {
            threads.insert(c.id, int(m_items.size()));
            m_items.append({QStringLiteral("c%1").arg(c.id), c.anchor, c.ranges, colorFor(c.author), {c}, -1});
        }
    }
    for (const Review::Comment &c : std::as_const(m_comments)) {
        if (c.thread != c.id && threads.contains(c.thread))
            m_items[threads.value(c.thread)].thread.append(c);
    }
    QRect last;
    for (int i = 0; i < m_changes.size(); ++i) {
        const Review::Change &c = m_changes.at(i);
        // Its first line. (A change across paragraphs lists its lines in no fixed order.)
        for (const QRect &r : c.ranges)
            if (r == c.ranges.first() || r.y() < last.y() || (r.y() == last.y() && r.x() < last.x()))
                last = r;
        m_items.append({QStringLiteral("r%1").arg(c.id), last, c.ranges, colorFor(c.author), {}, i});
    }
    if (m_draft.mode == Draft::New)
        m_items.append({QStringLiteral("new"), m_draft.anchor, {}, colorFor(Review::authorName()), {}, -1});
    std::stable_sort(m_items.begin(), m_items.end(), [](const Item &a, const Item &b) {
        // Same line (give or take): left to right.
        if (qAbs(a.anchor.y() - b.anchor.y()) > 60)
            return a.anchor.y() < b.anchor.y();
        return a.anchor.x() < b.anchor.x();
    });
    if (!m_active.isEmpty() && !findItem(m_active))
        m_active.clear();
    if (m_activeFromCursor)
        followCursor();
    updateVisibility();
    layoutCards();
}

const ReviewMargin::Item *ReviewMargin::findItem(const QString &key) const
{
    for (const Item &item : m_items)
        if (item.key == key)
            return &item;
    return nullptr;
}

void ReviewMargin::updateVisibility()
{
    const bool wanted = m_shown && m_doc && !m_items.isEmpty();
    if (wanted == !isHidden())
        return;
    if (wanted) {
        const bool zoomedIn = !m_view->pageFits() && m_view->zoom() > 1.0; // on purpose: leave it
        m_view->setMarginWidget(this, StripWidth);
        m_zoomBefore = zoomedIn ? 0 : m_view->zoom();
        m_zoomFitted = m_zoomBefore;
        makeRoom();
    } else {
        m_view->setMarginWidget(nullptr, 0);
        hide();
        // Back to the earlier zoom, unless it was changed since.
        if (m_zoomBefore > 0 && qFuzzyCompare(m_view->zoom(), m_zoomFitted))
            m_view->setZoom(m_zoomBefore);
        m_zoomBefore = 0;
    }
}

void ReviewMargin::makeRoom()
{
    // Shrink the page to make room for the strip, instead of pushing it out of sight, and let
    // it grow back when the window does. Any other change of zoom is the user's: hands off.
    m_viewWidth = m_view->viewport()->width();
    if (isHidden() || m_zoomBefore <= 0)
        return;
    if (!qFuzzyCompare(m_view->zoom(), m_zoomFitted)) {
        m_zoomBefore = 0;
        return;
    }
    const double fit = m_view->pageWidthZoom();
    m_zoomFitted = fit < m_zoomBefore && fit >= SmallestFit ? fit : m_zoomBefore;
    m_view->setZoom(m_zoomFitted);
}

QString ReviewMargin::signature(const Item &item) const
{
    QStringList parts{item.color.name(), item.key == m_active ? QStringLiteral("active") : QString()};
    if (item.change >= 0) {
        const Review::Change &c = m_changes.at(item.change);
        parts << c.author << c.text.left(LongestChange + 1) << c.when.toString(Qt::ISODate) << QString::number(int(c.kind));
    }
    for (const Review::Comment &c : item.thread)
        parts << QString::number(c.id) << c.author << c.text << c.when.toString(Qt::ISODate) << (c.resolved ? QStringLiteral("done") : QString());
    if (item.key == QLatin1String("new") || (!item.thread.isEmpty() && isWriting() && m_draft.thread == item.thread.first().id))
        parts << QStringLiteral("writing %1 %2").arg(int(m_draft.mode)).arg(m_draft.comment);
    return parts.join(QChar(0x1f));
}

void ReviewMargin::dropCard(const QString &key)
{
    m_signatures.remove(key);
    if (QFrame *card = m_cards.take(key)) {
        if (card->isAncestorOf(m_editor)) {
            m_editor->hide();
            m_editor->setParent(this);
        }
        card->hide();
        card->deleteLater(); // maybe one of its own buttons is what got us here
    }
}

void ReviewMargin::layoutCards()
{
    if (m_building)
        return;
    m_building = true;
    const bool typing = m_text->hasFocus();
    const int height = this->height();
    const int width = StripWidth - 2 * Gap;

    // Only the cards that belong beside the visible part of the page.
    struct Placed {
        const Item *item;
        QFrame *card;
        int y;
    };
    QVector<Placed> placed;
    int pinned = -1;
    if (!isHidden()) {
        for (const Item &item : std::as_const(m_items)) {
            const bool writing = isWriting()
                && (item.key == QLatin1String("new") || (!item.thread.isEmpty() && item.thread.first().id == m_draft.thread));
            int y = int(m_view->twipsToView(item.anchor).top());
            if (writing)
                y = qBound(Gap, y, qMax(Gap, height - 140)); // never lose sight of what is being typed
            else if (y < -20 || y > height)
                continue;
            if (writing || (item.key == m_active && pinned < 0))
                pinned = int(placed.size());
            placed.append({&item, nullptr, y});
        }
    }
    QSet<QString> wanted;
    for (const Placed &p : std::as_const(placed))
        wanted.insert(p.item->key);
    const QStringList existing = m_cards.keys();
    for (const QString &key : existing)
        if (!wanted.contains(key))
            dropCard(key);
    for (Placed &p : placed) {
        const QString now = signature(*p.item);
        if (!m_cards.contains(p.item->key) || m_signatures.value(p.item->key) != now) {
            dropCard(p.item->key);
            m_cards.insert(p.item->key, buildCard(*p.item));
            m_signatures.insert(p.item->key, now);
        }
        p.card = m_cards.value(p.item->key);
        p.card->setFixedWidth(width);
        p.card->layout()->activate();
        p.card->setFixedHeight(p.card->layout()->hasHeightForWidth() ? p.card->layout()->totalHeightForWidth(width)
                                                                      : p.card->sizeHint().height());
    }

    // Each card sits level with its text, or just below the card above it. The active one gets
    // its place first, and the ones above it move up to make room.
    const auto pushDown = [&](int from) {
        for (int i = qMax(1, from); i < placed.size(); ++i)
            placed[i].y = qMax(placed[i].y, placed[i - 1].y + placed[i - 1].card->height() + Gap);
    };
    const auto pushUp = [&](int from) {
        for (int i = from - 1; i >= 0; --i)
            placed[i].y = qMin(placed[i].y, placed[i + 1].y - Gap - placed[i].card->height());
    };
    if (pinned >= 0) {
        const int y = placed[pinned].y;
        pushDown(1);
        placed[pinned].y = y;
        pushUp(pinned);
        for (int i = pinned + 1; i < placed.size(); ++i)
            placed[i].y = int(m_view->twipsToView(placed[i].item->anchor).top());
        pushDown(pinned + 1);
    } else {
        pushDown(1);
        // At the end of the document there's no more scrolling to bring the last ones up.
        const QScrollBar *bar = m_view->verticalScrollBar();
        if (!placed.isEmpty() && bar->value() == bar->maximum()) {
            const int overflow = placed.last().y + placed.last().card->height() + Gap - height;
            if (overflow > 0) {
                placed.last().y -= overflow;
                pushUp(int(placed.size()) - 1);
            }
        }
    }
    for (const Placed &p : std::as_const(placed)) {
        p.card->move(Gap, p.y);
        p.card->show();
    }
    if (typing && isWriting() && !m_text->hasFocus())
        m_text->setFocus();
    m_building = false;
    updateMarks();
}

void ReviewMargin::updateMarks()
{
    QVector<DocumentView::Mark> marks;
    if (!isHidden()) {
        for (const Item &item : std::as_const(m_items)) {
            const bool active = item.key == m_active || item.key == QLatin1String("new");
            const bool comment = !item.thread.isEmpty();
            if (!active && !comment)
                continue; // LibreOffice already colors and underlines the changes themselves
            QColor fill = item.color;
            fill.setAlpha(comment ? (item.thread.first().resolved ? 20 : active ? 90 : 45) : 0);
            const QRect from = comment ? item.anchor : item.ranges.isEmpty() ? item.anchor : item.ranges.last();
            marks.append({comment ? item.ranges : QVector<QRect>(), fill, active ? from : QRect(), item.color});
        }
    }
    m_view->setMarks(marks);
}

QFrame *ReviewMargin::buildCard(const Item &item)
{
    auto *card = new Card(this, item.color);
    card->active = item.key == m_active || item.key == QLatin1String("new");
    card->setProperty("reviewKey", item.key);
    auto *column = new QVBoxLayout(card);
    column->setContentsMargins(12, 6, 6, 6);
    column->setSpacing(3);
    const QString key = item.key;
    card->clicked = [this, key] {
        if (const Item *clicked = findItem(key))
            activateItem(Item(*clicked));
    };

    if (item.change >= 0) {
        const Review::Change change = m_changes.at(item.change);
        auto *row = new QHBoxLayout;
        row->setSpacing(0);
        row->addWidget(byline(change.author, change.when, card), 1);
        const uint id = change.id;
        for (bool accept : {true, false}) {
            QToolButton *button = textButton(accept ? i18n("Accept") : i18n("Reject"), accept ? "dialog-ok-apply" : "dialog-cancel", card);
            button->setObjectName(accept ? QStringLiteral("acceptChange") : QStringLiteral("rejectChange"));
            button->setToolTip(accept ? i18n("Accept this change") : i18n("Reject this change"));
            if (!button->icon().isNull())
                button->setToolButtonStyle(Qt::ToolButtonIconOnly);
            connect(button, &QToolButton::clicked, this, [this, id, accept] {
                commitDraft();
                if (accept)
                    Review::acceptChange(m_doc, id);
                else
                    Review::rejectChange(m_doc, id);
                scheduleRefresh(0);
                m_view->setFocus();
            });
            row->addWidget(button, 0, Qt::AlignTop);
        }
        column->addLayout(row);
        QString text = change.text.simplified();
        if (text.size() > LongestChange)
            text = text.left(LongestChange) + QChar(0x2026);
        using Kind = Review::Change::Kind;
        const QString what = change.kind == Kind::Insert ? i18n("Added: %1", text)
            : change.kind == Kind::Delete               ? i18n("Deleted: %1", text)
            : change.kind == Kind::Format               ? i18n("Formatting changed")
                                                        : text;
        column->addWidget(bodyText(what, card));
        return card;
    }

    for (const Review::Comment &comment : item.thread)
        addCommentTo(card, comment, item.key == m_active);
    const bool writing = item.key == QLatin1String("new") || (isWriting() && !item.thread.isEmpty() && m_draft.thread == item.thread.first().id);
    if (item.key == QLatin1String("new"))
        column->addWidget(byline(Review::authorName(), {}, card));
    if (writing && m_draft.mode != Draft::Edit) {
        column->addWidget(m_editor);
        m_editor->show();
    } else if (!writing && item.key == m_active) {
        const uint id = item.thread.first().id;
        auto *row = new QHBoxLayout;
        row->setSpacing(2);
        QToolButton *reply = textButton(i18n("Reply"), "mail-reply-sender", card);
        reply->setObjectName(QStringLiteral("replyComment"));
        connect(reply, &QToolButton::clicked, this, [this, id] { beginWriting(Draft::Reply, id, 0, {}); });
        row->addWidget(reply);
        QToolButton *resolve = textButton(item.thread.first().resolved ? i18n("Reopen") : i18n("Resolve"), "dialog-ok-apply", card);
        resolve->setObjectName(QStringLiteral("resolveComment"));
        connect(resolve, &QToolButton::clicked, this, [this, id] {
            Review::toggleResolved(m_doc, id);
            scheduleRefresh(0);
        });
        row->addWidget(resolve);
        row->addStretch(1);
        column->addLayout(row);
    }
    return card;
}

void ReviewMargin::addCommentTo(QFrame *card, const Review::Comment &comment, bool active)
{
    auto *column = static_cast<QVBoxLayout *>(card->layout());
    const bool isReply = comment.id != comment.thread;
    if (isReply) {
        auto *line = new QFrame(card);
        line->setFrameShape(QFrame::HLine);
        line->setFrameShadow(QFrame::Sunken);
        column->addWidget(line);
    }
    auto *row = new QHBoxLayout;
    row->setSpacing(0);
    QLabel *by = byline(comment.author, comment.when, card);
    row->addWidget(by, 1);
    if (active && !isWriting()) {
        QToolButton *more = textButton(QString(), "overflow-menu", card);
        more->setObjectName(QStringLiteral("commentMenu"));
        if (more->icon().isNull())
            more->setText(QStringLiteral("⋯"));
        more->setToolButtonStyle(more->icon().isNull() ? Qt::ToolButtonTextOnly : Qt::ToolButtonIconOnly);
        more->setPopupMode(QToolButton::InstantPopup);
        more->setStyleSheet(QStringLiteral("QToolButton::menu-indicator { image: none; }"));
        more->setToolTip(i18n("Edit or delete"));
        auto *menu = new QMenu(more);
        const Review::Comment c = comment;
        menu->addAction(QIcon::fromTheme(QStringLiteral("document-edit")), i18n("&Edit"), this,
                        [this, c] { beginWriting(Draft::Edit, c.thread, c.id, c.text); });
        menu->addAction(QIcon::fromTheme(QStringLiteral("edit-delete")), isReply ? i18n("&Delete Reply") : i18n("&Delete Comment"), this,
                        [this, c, isReply] {
                            Review::deleteComment(m_doc, c.id, !isReply);
                            scheduleRefresh(0);
                        });
        more->setMenu(menu);
        row->addWidget(more, 0, Qt::AlignTop);
    }
    column->addLayout(row);
    if (comment.resolved && !isReply) {
        QLabel *done = bodyText(i18n("Resolved"), card);
        done->setObjectName(QStringLiteral("resolvedLabel"));
        QFont italic = done->font();
        italic.setItalic(true);
        done->setFont(italic);
        column->addWidget(done);
    }
    if (m_draft.mode == Draft::Edit && m_draft.comment == comment.id) {
        column->addWidget(m_editor);
        m_editor->show();
        return;
    }
    QLabel *text = bodyText(comment.text, card);
    text->setEnabled(!comment.resolved); // resolved ones step back
    by->setEnabled(!comment.resolved);
    column->addWidget(text);
}

void ReviewMargin::setActive(const QString &key, bool fromCursor)
{
    m_activeFromCursor = fromCursor;
    m_active = key;
}

void ReviewMargin::followCursor()
{
    if (!m_doc || isWriting() || m_building)
        return;
    // The cursor moved, or the text around it did: which card is it in?
    const QPoint cursor = m_doc->cursorRect().center();
    const auto holds = [&cursor](const Item &item) {
        constexpr int Slack = 30; // twips: just after the last letter still counts
        for (const QRect &r : item.ranges)
            if (r.adjusted(-Slack, 0, Slack, 0).contains(cursor))
                return true;
        return !item.thread.isEmpty() && item.anchor.adjusted(-Slack, 0, Slack, 0).contains(cursor);
    };
    const Item *current = findItem(m_active);
    QString key;
    if (current && holds(*current)) {
        key = m_active;
    } else {
        for (const Item &item : std::as_const(m_items)) {
            if (holds(item) && (key.isEmpty() || !item.thread.isEmpty())) // a comment before a change
                key = item.key;
        }
    }
    const bool changed = key != m_active;
    setActive(key, true);
    if (changed)
        layoutCards();
}

void ReviewMargin::activateItem(const Item &item)
{
    if (item.key == QLatin1String("new") || (isWriting() && !item.thread.isEmpty() && item.thread.first().id == m_draft.thread)) {
        m_text->setFocus();
        return;
    }
    commitDraft();
    setActive(item.key, false);
    m_view->showTwips(item.anchor);
    if (item.change >= 0 && item.change < m_changes.size()) {
        Review::goToChange(m_doc, m_changes.at(item.change).id); // selects it
        m_view->setFocus();
    }
    layoutCards();
}

void ReviewMargin::stepComment(bool forward)
{
    commitDraft();
    refresh();
    QVector<Item> threads;
    int current = -1;
    for (const Item &item : std::as_const(m_items)) {
        if (item.thread.isEmpty())
            continue;
        if (item.key == m_active)
            current = int(threads.size());
        threads.append(item);
    }
    if (threads.isEmpty())
        return;
    int next = -1;
    if (current >= 0) {
        next = (current + (forward ? 1 : -1) + int(threads.size())) % int(threads.size());
    } else {
        // From the cursor: the nearest one after (or before) it.
        const QRect cursor = m_doc->cursorRect();
        const auto after = [&cursor](const Item &item) {
            return item.anchor.y() > cursor.y() + 60 || (item.anchor.y() > cursor.y() - 60 && item.anchor.x() >= cursor.x());
        };
        int firstAfter = 0;
        while (firstAfter < threads.size() && !after(threads.at(firstAfter)))
            ++firstAfter;
        next = (forward ? firstAfter : firstAfter - 1 + int(threads.size())) % int(threads.size());
    }
    activateItem(threads.at(next));
}

void ReviewMargin::stepChange(bool forward)
{
    commitDraft();
    refresh();
    if (m_changes.isEmpty())
        return;
    for (int i = 0; i < m_changes.size(); ++i) {
        if (m_active == QStringLiteral("r%1").arg(m_changes.at(i).id)) {
            const int next = (i + (forward ? 1 : -1) + int(m_changes.size())) % int(m_changes.size());
            const Item *item = findItem(QStringLiteral("r%1").arg(m_changes.at(next).id));
            if (item)
                activateItem(Item(*item));
            return;
        }
    }
    // Not on a change now: the engine knows which one comes next in the text.
    setActive({}, true);
    m_doc->uno(forward ? QByteArrayLiteral(".uno:NextTrackedChange") : QByteArrayLiteral(".uno:PreviousTrackedChange"), {}, true);
    m_view->setFocus();
}

void ReviewMargin::startComment()
{
    if (!m_doc)
        return;
    if (m_draft.mode == Draft::New) {
        m_text->setFocus();
        return;
    }
    commitDraft();
    m_draft.anchor = m_doc->cursorRect();
    beginWriting(Draft::New, 0, 0, {});
}

void ReviewMargin::beginWriting(Draft::Mode mode, uint thread, uint comment, const QString &text)
{
    if (isWriting())
        commitDraft();
    m_draft.mode = mode;
    m_draft.thread = thread;
    m_draft.comment = comment;
    m_text->setPlainText(text);
    m_text->moveCursor(QTextCursor::End);
    m_text->setPlaceholderText(mode == Draft::Reply ? i18n("Write a reply") : i18n("Write a comment"));
    m_save->setText(mode == Draft::New ? i18n("Comment") : mode == Draft::Reply ? i18n("Reply") : i18n("Save"));
    m_save->setEnabled(!text.trimmed().isEmpty());
    updateItems();
    m_text->setFocus();
}

bool ReviewMargin::commitDraft()
{
    if (!isWriting())
        return false;
    const Draft draft = m_draft;
    const QString text = m_text->toPlainText().trimmed();
    m_draft = {};
    bool changed = !text.isEmpty() && m_doc;
    if (changed && draft.mode == Draft::Edit) {
        for (const Review::Comment &c : std::as_const(m_comments))
            if (c.id == draft.comment && c.text == text)
                changed = false;
    }
    if (changed) {
        if (draft.mode == Draft::New)
            Review::addComment(m_doc, text);
        else if (draft.mode == Draft::Reply)
            Review::reply(m_doc, draft.thread, text);
        else
            Review::editComment(m_doc, draft.comment, text);
    }
    // Read the result right away, so the finished comment takes the place of the one being typed.
    refresh();
    return changed;
}

void ReviewMargin::cancelDraft()
{
    m_draft = {};
    updateItems();
}

void ReviewMargin::paintEvent(QPaintEvent *event)
{
    QPainter p(this);
    p.setBrushOrigin(m_view->viewport()->pos() - pos()); // the pattern runs on from the page's side
    p.fillRect(event->rect(), m_view->workspaceBrush());
}

void ReviewMargin::wheelEvent(QWheelEvent *event)
{
    QApplication::sendEvent(m_view->verticalScrollBar(), event);
}

void ReviewMargin::changeEvent(QEvent *event)
{
    QWidget::changeEvent(event);
    if (event->type() == QEvent::FontChange || event->type() == QEvent::StyleChange)
        QTimer::singleShot(0, this, &ReviewMargin::layoutCards); // card heights change
}

bool ReviewMargin::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_text && (event->type() == QEvent::ShortcutOverride || event->type() == QEvent::KeyPress)) {
        auto *key = static_cast<QKeyEvent *>(event);
        const bool enter = key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter;
        const bool save = enter && (key->modifiers() & Qt::ControlModifier);
        const bool cancel = key->key() == Qt::Key_Escape;
        // Keys that format the document's text (Ctrl+B and so on) mustn't reach it from here.
        static const QList<int> formatting{Qt::Key_B, Qt::Key_I, Qt::Key_U, Qt::Key_L, Qt::Key_E, Qt::Key_R, Qt::Key_J, Qt::Key_M};
        const bool formats = key->modifiers() == Qt::ControlModifier && formatting.contains(key->key());
        if (event->type() == QEvent::ShortcutOverride) {
            if (save || cancel || formats) {
                event->accept();
                return true;
            }
        } else if (save || cancel) {
            if (save)
                commitDraft();
            else
                cancelDraft();
            m_view->setFocus();
            return true;
        } else if (formats) {
            return true;
        }
    }
    return QWidget::eventFilter(watched, event);
}
