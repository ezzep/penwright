// SPDX-License-Identifier: GPL-3.0-or-later
#include "documentview.h"
#include "lokdocument.h"
#include "lokkeys.h"

#include <LibreOfficeKit/LibreOfficeKitEnums.h>

#include <QApplication>
#include <QInputMethodEvent>
#include <QKeyEvent>
#include <QPainter>
#include <QScrollBar>
#include <QStyleHints>
#include <QWheelEvent>
#include <cmath>

namespace
{
constexpr int TilePixels = 256; // device pixels per tile edge
constexpr double MinZoom = 0.25;
constexpr double MaxZoom = 6.0;
constexpr int PageMargin = 16; // logical pixels of space above and below the pages
constexpr int GlideMs = 90; // how long the cursor takes to glide to a new spot
constexpr int TypingWindowMs = 1000; // a cursor move this soon after a keystroke counts as typing

quint64 tileKey(int col, int row)
{
    return (quint64(quint32(col)) << 32) | quint32(row);
}
}

DocumentView::DocumentView(QWidget *parent)
    : QAbstractScrollArea(parent)
{
    setFocusPolicy(Qt::StrongFocus);
    setAttribute(Qt::WA_InputMethodEnabled);
    viewport()->setAttribute(Qt::WA_OpaquePaintEvent);
    viewport()->setCursor(Qt::IBeamCursor);
    setFrameShape(QFrame::NoFrame);
    m_tiles.setMaxCost(400);

    m_blink.setInterval(qMax(200, QApplication::cursorFlashTime() / 2));
    connect(&m_blink, &QTimer::timeout, this, [this] {
        m_blinkOn = !m_blinkOn;
        viewport()->update(twipsToView(m_cursor).toAlignedRect().adjusted(-2, -2, 2, 2));
    });

    m_glide.setStartValue(0.0);
    m_glide.setEndValue(1.0);
    m_glide.setDuration(GlideMs);
    m_glide.setEasingCurve(QEasingCurve::OutCubic);
    connect(&m_glide, &QVariantAnimation::valueChanged, this, [this] { viewport()->update(glideArea()); });
    connect(&m_glide, &QVariantAnimation::finished, this, [this] {
        const QRect area = glideArea();
        m_reveal = {};
        dropOldTiles();
        viewport()->update(area);
    });
}

void DocumentView::setSmoothTyping(bool on)
{
    m_smooth = on;
    if (!on) {
        m_glide.stop();
        m_reveal = {};
        dropOldTiles();
        viewport()->update();
    }
}

QRectF DocumentView::shownCursor() const
{
    const QRectF target(m_cursor);
    if (!isGliding())
        return target;
    const double t = m_glide.currentValue().toDouble();
    return QRectF(m_glideFrom.x() + (target.x() - m_glideFrom.x()) * t,
                  m_glideFrom.y() + (target.y() - m_glideFrom.y()) * t,
                  m_glideFrom.width() + (target.width() - m_glideFrom.width()) * t,
                  m_glideFrom.height() + (target.height() - m_glideFrom.height()) * t);
}

QRect DocumentView::glideArea() const
{
    QRectF twips = QRectF(m_cursor);
    if (isGliding())
        twips = twips.united(m_glideFrom);
    if (!m_reveal.isEmpty())
        twips = twips.united(m_reveal);
    return twipsToView(twips.toAlignedRect()).toAlignedRect().adjusted(-3, -3, 3, 3);
}

void DocumentView::glideCursorTo(const QRect &target, const QRect &previous)
{
    // "from" is where the cursor is drawn now, which is mid-glide when typing fast.
    const QRectF from = m_glideFrom;
    const double s = pixelsPerTwip();
    const QPointF jump = (QRectF(target).center() - from.center()) * s;
    // Long jumps (Ctrl+End, a click far away, a new page) just move.
    if (!m_smooth || previous.height() <= 0 || target.height() <= 0 || from.height() <= 0
        || std::abs(jump.y()) > viewport()->height() / 2.0 || std::abs(jump.x()) > viewport()->width()) {
        m_glide.stop();
        m_reveal = {};
        dropOldTiles();
        return;
    }

    // Letters just typed at the end of a line sit between the old and the new cursor.
    // Cover them with the page color and uncover them as the cursor glides past.
    const bool typing = m_typed.isValid() && m_typed.elapsed() < TypingWindowMs;
    const bool sameLine = std::abs(target.y() - previous.y()) <= target.height() / 4
        && std::abs(target.height() - previous.height()) <= target.height() / 4;
    const int advance = target.x() - previous.x();
    QColor color;
    const QRectF letters(previous.x(), target.y(), advance, target.height());
    if (typing && sameLine && advance > 0 && advance < 4 * target.height() && flatOldColor(letters, &color)) {
        const bool continues = !m_reveal.isEmpty() && color == m_revealColor
            && std::abs(m_reveal.y() - letters.y()) <= target.height() / 4 && m_reveal.right() <= letters.left() + 1;
        m_reveal = continues ? m_reveal.united(letters) : letters;
        m_revealColor = color;
    } else {
        m_reveal = {};
    }
    dropOldTiles();
    m_glide.stop();
    m_glide.start();
}

bool DocumentView::flatOldColor(const QRectF &twips, QColor *color) const
{
    const double dpr = devicePixelRatioF();
    const double s = pixelsPerTwip() * dpr; // device pixels per twip
    const int x0 = int(std::ceil(twips.left() * s)) + 1;
    const int x1 = int(std::floor(twips.right() * s)) - 1;
    const int y0 = int(std::ceil(twips.top() * s)) + 1;
    const int y1 = int(std::floor(twips.bottom() * s)) - 1;
    if (x1 < x0 || y1 < y0 || (x1 - x0 + 1) * (y1 - y0 + 1) > 40000)
        return false;
    QRgb first = 0;
    bool haveFirst = false;
    for (int y = y0; y <= y1; ++y) {
        for (int x = x0; x <= x1; ++x) {
            const int col = x / TilePixels;
            const int row = y / TilePixels;
            const quint64 key = tileKey(col, row);
            const QImage *tile = nullptr;
            const auto old = m_oldTiles.constFind(key);
            if (old != m_oldTiles.constEnd())
                tile = &old.value();
            else
                tile = m_tiles.object(key);
            if (!tile)
                return false;
            const QRgb px = tile->pixel(x - col * TilePixels, y - row * TilePixels);
            if (!haveFirst) {
                first = px;
                haveFirst = true;
            } else if (std::abs(qRed(px) - qRed(first)) > 4 || std::abs(qGreen(px) - qGreen(first)) > 4
                       || std::abs(qBlue(px) - qBlue(first)) > 4) {
                return false;
            }
        }
    }
    *color = QColor::fromRgb(first);
    return haveFirst;
}

void DocumentView::keepOldTile(quint64 key)
{
    if (m_oldTiles.contains(key))
        return;
    if (const QImage *tile = m_tiles.object(key))
        m_oldTiles.insert(key, *tile); // implicitly shared, no copy
}

void DocumentView::dropOldTiles()
{
    m_oldTiles.clear();
}

void DocumentView::setDocument(LokDocument *document)
{
    if (m_doc)
        disconnect(m_doc, nullptr, this, nullptr);
    m_doc = document;
    m_tiles.clear();
    m_cursor = {};
    m_selection.clear();
    m_glide.stop();
    m_reveal = {};
    dropOldTiles();
    if (m_doc) {
        connect(m_doc, &LokDocument::invalidated, this, &DocumentView::invalidateTwips);
        connect(m_doc, &LokDocument::sizeChanged, this, [this] { updateScrollBars(); });
        connect(m_doc, &LokDocument::cursorMoved, this, [this](const QRect &r) {
            const QRect oldArea = glideArea();
            const QRect previous = m_cursor;
            m_glideFrom = shownCursor();
            m_cursor = r;
            viewport()->update(oldArea);
            glideCursorTo(r, previous);
            viewport()->update(glideArea());
            restartBlink();
            if (m_cursorToTop) {
                m_cursorToTop = false;
                verticalScrollBar()->setValue(int(r.y() * pixelsPerTwip()) - viewport()->height() / 6);
            } else {
                ensureCursorVisible();
            }
        });
        connect(m_doc, &LokDocument::cursorVisibilityChanged, this, [this](bool visible) {
            m_cursorVisible = visible;
            viewport()->update();
        });
        connect(m_doc, &LokDocument::selectionChanged, this, [this](const QVector<QRect> &rects) {
            m_selection = rects;
            viewport()->update();
        });
    }
    updateScrollBars();
    viewport()->update();
}

double DocumentView::pixelsPerTwip() const
{
    return m_zoom * logicalDpiX() / 1440.0;
}

int DocumentView::documentOffsetX() const
{
    if (!m_doc)
        return 0;
    const int docWidth = int(std::ceil(m_doc->documentSize().width() * pixelsPerTwip()));
    return qMax(0, (viewport()->width() - docWidth) / 2);
}

QRectF DocumentView::twipsToView(const QRect &twips) const
{
    const double s = pixelsPerTwip();
    return QRectF(twips.x() * s - horizontalScrollBar()->value() + documentOffsetX(),
                  twips.y() * s - verticalScrollBar()->value() + PageMargin,
                  twips.width() * s,
                  twips.height() * s);
}

QPoint DocumentView::viewToTwips(const QPointF &pos) const
{
    const double s = pixelsPerTwip();
    return QPoint(int((pos.x() + horizontalScrollBar()->value() - documentOffsetX()) / s),
                  int((pos.y() + verticalScrollBar()->value() - PageMargin) / s));
}

void DocumentView::updateScrollBars()
{
    if (!m_doc) {
        horizontalScrollBar()->setRange(0, 0);
        verticalScrollBar()->setRange(0, 0);
        return;
    }
    const double s = pixelsPerTwip();
    const int w = int(std::ceil(m_doc->documentSize().width() * s));
    const int h = int(std::ceil(m_doc->documentSize().height() * s)) + 2 * PageMargin;
    const QSize vp = viewport()->size();
    horizontalScrollBar()->setRange(0, qMax(0, w - vp.width()));
    horizontalScrollBar()->setPageStep(vp.width());
    horizontalScrollBar()->setSingleStep(24);
    verticalScrollBar()->setRange(0, qMax(0, h - vp.height()));
    verticalScrollBar()->setPageStep(vp.height());
    verticalScrollBar()->setSingleStep(48);
    updateVisibleArea();
    Q_EMIT viewChanged();
}

void DocumentView::setMarginWidget(QWidget *widget, int width)
{
    m_marginWidget = widget;
    m_marginWidth = widget ? width : 0;
    setViewportMargins(0, 0, m_marginWidth, 0); // resizes the viewport, which updates the scroll bars
    placeMarginWidget();
    if (widget)
        widget->show();
    updateScrollBars();
    viewport()->update();
}

void DocumentView::placeMarginWidget()
{
    if (!m_marginWidget)
        return;
    const QRect page = viewport()->geometry();
    m_marginWidget->setGeometry(page.right() + 1, page.top(), m_marginWidth, page.height());
}

bool DocumentView::pageFits() const
{
    return m_doc && m_doc->documentSize().width() * pixelsPerTwip() <= viewport()->width() + 1;
}

QBrush DocumentView::workspaceBrush() const
{
    return m_workspace.style() == Qt::NoBrush ? QBrush(palette().color(QPalette::Window).darker(115)) : m_workspace;
}

void DocumentView::setMarks(const QVector<Mark> &marks)
{
    m_marks = marks;
    viewport()->update();
}

void DocumentView::showTwips(const QRect &twips)
{
    const QRectF r = twipsToView(twips);
    const int margin = 24;
    if (r.top() < margin || r.bottom() > viewport()->height() - margin)
        verticalScrollBar()->setValue(verticalScrollBar()->value() + int(r.top()) - viewport()->height() / 3);
}

void DocumentView::updateVisibleArea()
{
    if (!m_doc)
        return;
    const QPoint topLeft = viewToTwips(QPointF(0, 0));
    const QPoint bottomRight = viewToTwips(QPointF(viewport()->width(), viewport()->height()));
    m_doc->setVisibleArea(QRect(QPoint(qMax(0, topLeft.x()), qMax(0, topLeft.y())), bottomRight));
}

void DocumentView::setZoom(double zoom)
{
    zoom = qBound(MinZoom, zoom, MaxZoom);
    if (qFuzzyCompare(zoom, m_zoom))
        return;
    // Keep the point at the top of the view in place.
    const double fraction = verticalScrollBar()->maximum() > 0
        ? double(verticalScrollBar()->value()) / verticalScrollBar()->maximum() : 0.0;
    m_zoom = zoom;
    m_tiles.clear();
    m_glide.stop();
    m_reveal = {};
    dropOldTiles();
    updateScrollBars();
    verticalScrollBar()->setValue(int(fraction * verticalScrollBar()->maximum()));
    viewport()->update();
    Q_EMIT zoomChanged(m_zoom);
}

void DocumentView::zoomIn()
{
    setZoom(m_zoom * 1.2);
}

void DocumentView::zoomOut()
{
    setZoom(m_zoom / 1.2);
}

void DocumentView::zoomToPageWidth()
{
    setZoom(pageWidthZoom());
}

double DocumentView::pageWidthZoom() const
{
    if (!m_doc || m_doc->documentSize().width() <= 0)
        return m_zoom;
    const double widthAtOne = m_doc->documentSize().width() * logicalDpiX() / 1440.0;
    return (viewport()->width() - 2 * PageMargin) / widthAtOne;
}

void DocumentView::scrollToTwips(const QPoint &twips)
{
    const double s = pixelsPerTwip();
    verticalScrollBar()->setValue(int(twips.y() * s));
}

void DocumentView::invalidateTwips(const QRect &twips)
{
    // While typing, remember what the page looked like before, so the next cursor move
    // can tell whether the new letters landed on plain page (see glideCursorTo).
    const bool keepOld = m_smooth && ((m_typed.isValid() && m_typed.elapsed() < TypingWindowMs) || isGliding());
    if (twips.isNull() || twips.width() <= 0 || twips.height() <= 0) {
        if (keepOld) {
            const auto keys = m_tiles.keys();
            for (quint64 key : keys)
                keepOldTile(key);
        }
        m_tiles.clear();
        viewport()->update();
        return;
    }
    const double tileLogical = TilePixels / devicePixelRatioF();
    const double s = pixelsPerTwip();
    const int c0 = int(std::floor(twips.left() * s / tileLogical));
    const int c1 = int(std::floor((twips.left() + twips.width()) * s / tileLogical));
    const int r0 = int(std::floor(twips.top() * s / tileLogical));
    const int r1 = int(std::floor((twips.top() + twips.height()) * s / tileLogical));
    for (int c = c0; c <= c1; ++c) {
        for (int r = r0; r <= r1; ++r) {
            if (keepOld)
                keepOldTile(tileKey(c, r));
            m_tiles.remove(tileKey(c, r));
        }
    }
    viewport()->update(twipsToView(twips).toAlignedRect().adjusted(-1, -1, 1, 1));
}

void DocumentView::setWorkspaceBrush(const QBrush &brush)
{
    m_workspace = brush;
    viewport()->update();
}

void DocumentView::refreshTiles()
{
    m_tiles.clear();
    m_glide.stop();
    m_reveal = {};
    dropOldTiles();
    viewport()->update();
}

void DocumentView::paintEvent(QPaintEvent *event)
{
    QPainter p(viewport());
    p.fillRect(event->rect(), workspaceBrush());
    if (!m_doc)
        return;

    const double dpr = devicePixelRatioF();
    const double tileLogical = TilePixels / dpr;
    const double s = pixelsPerTwip();
    const QSize docTwips = m_doc->documentSize();
    const double docW = docTwips.width() * s;
    const double docH = docTwips.height() * s;

    // Visible area in document pixels.
    const double ox = documentOffsetX() - horizontalScrollBar()->value();
    const double oy = PageMargin - verticalScrollBar()->value();
    const QRectF visible = QRectF(event->rect()).translated(-ox, -oy).intersected(QRectF(0, 0, docW, docH));
    if (visible.isEmpty())
        return;

    const int c0 = int(std::floor(visible.left() / tileLogical));
    const int c1 = int(std::floor((visible.right() - 0.001) / tileLogical));
    const int r0 = int(std::floor(visible.top() / tileLogical));
    const int r1 = int(std::floor((visible.bottom() - 0.001) / tileLogical));

    for (int r = r0; r <= r1; ++r) {
        for (int c = c0; c <= c1; ++c) {
            const quint64 key = tileKey(c, r);
            QImage *tile = m_tiles.object(key);
            if (!tile) {
                const int tx0 = int(std::lround(c * tileLogical / s));
                const int ty0 = int(std::lround(r * tileLogical / s));
                const int tx1 = int(std::lround((c + 1) * tileLogical / s));
                const int ty1 = int(std::lround((r + 1) * tileLogical / s));
                tile = new QImage(m_doc->render(QSize(TilePixels, TilePixels), QRect(tx0, ty0, tx1 - tx0, ty1 - ty0)));
                tile->setDevicePixelRatio(dpr);
                m_tiles.insert(key, tile, 1);
            }
            p.drawImage(QPointF(ox + c * tileLogical, oy + r * tileLogical), *tile);
        }
    }

    // Commented text, and the line from the open comment's text to its card.
    for (const Mark &mark : std::as_const(m_marks)) {
        for (const QRect &r : mark.rects)
            p.fillRect(twipsToView(r), mark.fill);
        if (!mark.lineFrom.isNull()) {
            const QRectF from = twipsToView(mark.lineFrom);
            p.setPen(QPen(mark.line, 1, Qt::DashLine));
            p.drawLine(QPointF(from.right(), from.bottom()), QPointF(viewport()->width(), from.bottom()));
        }
    }

    // Selection, then the text cursor, both drawn by us as LibreOfficeKit expects.
    if (!m_selection.isEmpty()) {
        QColor sel = palette().color(QPalette::Highlight);
        sel.setAlpha(90);
        for (const QRect &r : std::as_const(m_selection))
            p.fillRect(twipsToView(r), sel);
    }
    // Typed letters the gliding cursor hasn't reached yet stay covered.
    const auto toView = [this, s](const QRectF &t) {
        return QRectF(t.x() * s - horizontalScrollBar()->value() + documentOffsetX(),
                      t.y() * s - verticalScrollBar()->value() + PageMargin, t.width() * s, t.height() * s);
    };
    const QRectF shown = shownCursor();
    if (!m_reveal.isEmpty() && isGliding()) {
        QRectF cover = m_reveal;
        cover.setLeft(qMax(cover.left(), shown.left()));
        if (cover.width() > 0)
            p.fillRect(toView(cover), m_revealColor);
    }
    if (m_cursorVisible && m_blinkOn && hasFocus() && !m_cursor.isNull()) {
        QRectF c = toView(shown);
        c.setWidth(qMax(1.5, c.width()));
        p.fillRect(c, Qt::black);
    }
}

void DocumentView::resizeEvent(QResizeEvent *event)
{
    QAbstractScrollArea::resizeEvent(event);
    placeMarginWidget();
    updateScrollBars();
}

void DocumentView::scrollContentsBy(int, int)
{
    viewport()->update();
    updateVisibleArea();
    Q_EMIT viewChanged();
}

void DocumentView::ensureCursorVisible()
{
    if (m_cursor.isNull())
        return;
    const QRectF c = twipsToView(m_cursor);
    const int margin = 24;
    QScrollBar *v = verticalScrollBar();
    if (c.top() < margin)
        v->setValue(v->value() + int(c.top()) - margin);
    else if (c.bottom() > viewport()->height() - margin)
        v->setValue(v->value() + int(c.bottom()) - viewport()->height() + margin);
    QScrollBar *h = horizontalScrollBar();
    if (c.left() < margin)
        h->setValue(h->value() + int(c.left()) - margin);
    else if (c.right() > viewport()->width() - margin)
        h->setValue(h->value() + int(c.right()) - viewport()->width() + margin);
}

void DocumentView::restartBlink()
{
    m_blinkOn = true;
    if (hasFocus())
        m_blink.start();
}

void DocumentView::sendKey(QKeyEvent *event, bool press)
{
    if (!m_doc)
        return;
    const int type = press ? LOK_KEYEVENT_KEYINPUT : LOK_KEYEVENT_KEYUP;
    const Qt::KeyboardModifiers mods = event->modifiers();
    const QString text = event->text();
    const bool shortcutMods = mods & (Qt::ControlModifier | Qt::AltModifier);

    // Ordinary typing: send the characters themselves.
    if (!shortcutMods && !text.isEmpty() && text.at(0).unicode() >= 0x20 && text.at(0).unicode() != 0x7f) {
        for (const QChar ch : text)
            m_doc->postKey(type, ch.unicode(), 0);
        if (press)
            m_typed.start();
        return;
    }
    // Editing keys, arrows, and shortcuts that no menu action took.
    const int code = LokKeys::keyCode(event->key());
    if (code)
        m_doc->postKey(type, 0, code | LokKeys::modifiers(mods));
}

void DocumentView::keyPressEvent(QKeyEvent *event)
{
    sendKey(event, true);
    restartBlink();
    event->accept();
}

void DocumentView::keyReleaseEvent(QKeyEvent *event)
{
    if (!event->isAutoRepeat())
        sendKey(event, false);
    event->accept();
}

void DocumentView::inputMethodEvent(QInputMethodEvent *event)
{
    // Dead keys and input methods deliver finished text here.
    if (m_doc) {
        if (!event->commitString().isEmpty())
            m_typed.start();
        for (const QChar ch : event->commitString()) {
            m_doc->postKey(LOK_KEYEVENT_KEYINPUT, ch.unicode(), 0);
            m_doc->postKey(LOK_KEYEVENT_KEYUP, ch.unicode(), 0);
        }
    }
    event->accept();
}

QVariant DocumentView::inputMethodQuery(Qt::InputMethodQuery query) const
{
    if (query == Qt::ImCursorRectangle)
        return twipsToView(m_cursor).toAlignedRect();
    if (query == Qt::ImEnabled)
        return true;
    return QAbstractScrollArea::inputMethodQuery(query);
}

void DocumentView::sendMouse(int type, QMouseEvent *event, int count)
{
    if (!m_doc)
        return;
    // A release reports no buttons held, but LibreOffice wants to know which one went up.
    const Qt::MouseButtons buttons = type == LOK_MOUSEEVENT_MOUSEBUTTONUP ? event->button() : event->buttons();
    m_doc->postMouse(type, viewToTwips(event->position()), count, LokKeys::mouseButtons(buttons),
                     LokKeys::modifiers(event->modifiers()));
}

void DocumentView::mousePressEvent(QMouseEvent *event)
{
    setFocus(Qt::MouseFocusReason);
    if (event->button() == Qt::RightButton)
        m_lastContextPos = event->position().toPoint();
    // A third quick click selects the paragraph.
    m_clickCount = (m_clickCount == 2 && m_lastRelease.isValid()
                    && m_lastRelease.elapsed() < QApplication::doubleClickInterval()) ? 3 : 1;
    sendMouse(LOK_MOUSEEVENT_MOUSEBUTTONDOWN, event, m_clickCount);
}

void DocumentView::mouseDoubleClickEvent(QMouseEvent *event)
{
    m_clickCount = 2;
    sendMouse(LOK_MOUSEEVENT_MOUSEBUTTONDOWN, event, 2);
}

void DocumentView::mouseReleaseEvent(QMouseEvent *event)
{
    sendMouse(LOK_MOUSEEVENT_MOUSEBUTTONUP, event, m_clickCount);
    m_lastRelease.start();
    if (m_clickCount == 3)
        m_clickCount = 1;
}

void DocumentView::mouseMoveEvent(QMouseEvent *event)
{
    if (event->buttons() != Qt::NoButton)
        sendMouse(LOK_MOUSEEVENT_MOUSEMOVE, event, 1);
}

void DocumentView::wheelEvent(QWheelEvent *event)
{
    if (event->modifiers() & Qt::ControlModifier) {
        const int steps = event->angleDelta().y() / 120;
        if (steps)
            setZoom(m_zoom * std::pow(1.1, steps));
        event->accept();
        return;
    }
    QAbstractScrollArea::wheelEvent(event);
}

void DocumentView::focusInEvent(QFocusEvent *event)
{
    QAbstractScrollArea::focusInEvent(event);
    restartBlink();
    viewport()->update();
}

void DocumentView::focusOutEvent(QFocusEvent *event)
{
    QAbstractScrollArea::focusOutEvent(event);
    m_blink.stop();
    viewport()->update();
}

bool DocumentView::focusNextPrevChild(bool)
{
    return false; // Tab belongs to the document.
}
