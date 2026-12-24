// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QAbstractScrollArea>
#include <QBrush>
#include <QCache>
#include <QElapsedTimer>
#include <QImage>
#include <QHash>
#include <QTimer>
#include <QVariantAnimation>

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
    /// The zoom at which the page just fills the width of the view.
    double pageWidthZoom() const;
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

    /// Smooth typing: the cursor glides to its new place and typed letters are
    /// uncovered behind it, instead of both jumping. On by default.
    bool smoothTyping() const { return m_smooth; }
    void setSmoothTyping(bool on);
    /// The cursor as it is drawn right now (mid-glide while animating), in document twips.
    QRectF shownCursor() const;
    /// Where a document rectangle is on screen, in viewport pixels.
    QRectF twipsToView(const QRect &twips) const;
    /// Scrolls so that @p twips is comfortably in view; does nothing if it already is.
    void showTwips(const QRect &twips);

    /// Puts @p widget in a strip of @p width pixels right of the page, beside the scroll bar.
    /// Null takes the strip away. The widget must be a child of this view.
    void setMarginWidget(QWidget *widget, int width);
    /// True if the whole width of the page is visible.
    bool pageFits() const;
    QBrush workspaceBrush() const;

    /// Highlights drawn over the page: the text a comment is about, and a line from there
    /// to the strip on the right for the comment that is open.
    struct Mark {
        QVector<QRect> rects; // twips
        QColor fill;
        QRect lineFrom; // twips; null for no line
        QColor line;
    };
    void setMarks(const QVector<Mark> &marks);

    bool isGliding() const { return m_glide.state() == QAbstractAnimation::Running; }

Q_SIGNALS:
    void zoomChanged(double zoom);
    /// The page moved on screen: scrolled, zoomed or resized.
    void viewChanged();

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
    QPoint viewToTwips(const QPointF &pos) const;
    void updateScrollBars();
    void placeMarginWidget();
    /// Tells the engine what is on screen; Writer spell-checks the visible part first.
    void updateVisibleArea();
    void invalidateTwips(const QRect &twips);
    void ensureCursorVisible();
    void sendKey(QKeyEvent *event, bool press);
    void sendMouse(int type, QMouseEvent *event, int count);
    void restartBlink();
    /// Starts the cursor's glide from where it is drawn now to @p target (twips).
    void glideCursorTo(const QRect &target, const QRect &previous);
    /// The repainted part of the screen the glide touches, in viewport pixels.
    QRect glideArea() const;
    /// Old page color under @p twips if it was one flat color before the latest edit.
    bool flatOldColor(const QRectF &twips, QColor *color) const;
    void keepOldTile(quint64 key);
    void dropOldTiles();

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
    QWidget *m_marginWidget = nullptr;
    int m_marginWidth = 0;
    QVector<Mark> m_marks;

    // Smooth typing.
    bool m_smooth = true;
    QVariantAnimation m_glide;   // 0..1 progress from m_glideFrom to m_cursor
    QRectF m_glideFrom;          // twips
    QRectF m_reveal;             // twips: newly typed letters still covered, right of the gliding cursor
    QColor m_revealColor;        // the page color that covers them
    QElapsedTimer m_typed;       // since the last typed character
    QHash<quint64, QImage> m_oldTiles; // tiles as they were before the latest repaint request
};
