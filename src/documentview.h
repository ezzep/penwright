// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QAbstractScrollArea>
#include <QBrush>
#include <QCache>
#include <QElapsedTimer>
#include <QImage>
#include <QTimer>

class LokDocument;

/// Shows a LibreOffice document as a scrollable stack of pages and forwards
/// keyboard and mouse input to the engine. Pages are drawn in cached tiles.
class DocumentView : public QAbstractScrollArea
{
    Q_OBJECT
public:
    explicit DocumentView(QWidget *parent = nullptr);

    void setDocument(LokDocument *document);
    LokDocument *document() const { return m_doc; }
    QSize sizeHint() const override { return QSize(860, 900); }

    double zoom() const { return m_zoom; }
    void setZoom(double zoom);
    void zoomIn();
    void zoomOut();
    void zoomToPageWidth();
    /// Scrolls so the document point @p twips is at the top of the view.
    void scrollToTwips(const QPoint &twips);
    /// The next time the cursor moves, scroll it near the top of the view (after a jump).
    void bringNextCursorToTop() { m_cursorToTop = true; }

    /// Where the last right-click landed, in viewport pixels (for placing the context menu).
    QPoint lastContextPos() const { return m_lastContextPos; }

    /// What is painted around the pages. An empty brush means a shade of the window color.
    void setWorkspaceBrush(const QBrush &brush);
    /// Drops every cached tile and repaints (after the page colors change).
    void refreshTiles();

Q_SIGNALS:
    void zoomChanged(double zoom);

protected:
    void paintEvent(QPaintEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void scrollContentsBy(int dx, int dy) override;
    void keyPressEvent(QKeyEvent *event) override;
    void keyReleaseEvent(QKeyEvent *event) override;
    void inputMethodEvent(QInputMethodEvent *event) override;
    QVariant inputMethodQuery(Qt::InputMethodQuery query) const override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
    void focusInEvent(QFocusEvent *event) override;
    void focusOutEvent(QFocusEvent *event) override;
    bool focusNextPrevChild(bool next) override;

private:
    double pixelsPerTwip() const;
    /// Left edge of the document in viewport pixels, centering it when narrower than the view.
    int documentOffsetX() const;
    QRectF twipsToView(const QRect &twips) const;
    QPoint viewToTwips(const QPointF &pos) const;
    void updateScrollBars();
    /// Tells the engine what is on screen; Writer spell-checks the visible part first.
    void updateVisibleArea();
    void invalidateTwips(const QRect &twips);
    void ensureCursorVisible();
    void sendKey(QKeyEvent *event, bool press);
    void sendMouse(int type, QMouseEvent *event, int count);
    void restartBlink();

    LokDocument *m_doc = nullptr;
    double m_zoom = 1.0;
    QCache<quint64, QImage> m_tiles;
    QRect m_cursor;
    bool m_cursorVisible = true;
    bool m_blinkOn = true;
    QTimer m_blink;
    QVector<QRect> m_selection;
    int m_clickCount = 1;
    bool m_cursorToTop = false;
    QElapsedTimer m_lastRelease;
    QPoint m_lastContextPos;
    QBrush m_workspace;
};
