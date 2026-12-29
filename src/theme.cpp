// SPDX-License-Identifier: GPL-3.0-or-later
#include "theme.h"
#include "i18n.h"

#include <QApplication>
#include <QFileInfo>
#include <QIcon>
#include <QPainter>
#include <QPalette>
#include <QPixmap>
#include <QSettings>

namespace
{
QPalette makePalette(const QColor &window, const QColor &text, const QColor &base, const QColor &alternate,
                     const QColor &button, const QColor &highlight, const QColor &highlightedText, const QColor &tooltip)
{
    QPalette p;
    p.setColor(QPalette::Window, window);
    p.setColor(QPalette::WindowText, text);
    p.setColor(QPalette::Base, base);
    p.setColor(QPalette::AlternateBase, alternate);
    p.setColor(QPalette::Text, text);
    p.setColor(QPalette::Button, button);
    p.setColor(QPalette::ButtonText, text);
    p.setColor(QPalette::Highlight, highlight);
    p.setColor(QPalette::HighlightedText, highlightedText);
    p.setColor(QPalette::ToolTipBase, tooltip);
    p.setColor(QPalette::ToolTipText, text);
    p.setColor(QPalette::PlaceholderText, text.lightness() > 128 ? text.darker(160) : text.lighter(160));
    p.setColor(QPalette::Light, button.lighter(130));
    p.setColor(QPalette::Midlight, button.lighter(115));
    p.setColor(QPalette::Mid, button.darker(130));
    p.setColor(QPalette::Dark, button.darker(160));
    p.setColor(QPalette::Shadow, Qt::black);
    p.setColor(QPalette::BrightText, Qt::red);
    const QColor disabled = text.lightness() > 128 ? QColor(0x7a, 0x7a, 0x7a) : QColor(0x9a, 0x9a, 0x9a);
    for (auto role : {QPalette::WindowText, QPalette::Text, QPalette::ButtonText})
        p.setColor(QPalette::Disabled, role, disabled);
    return p;
}

// Bars and panels get a light tint so the theme reads at a glance; the widget style draws the rest.
QString styleSheetFor(const QColor &bar, const QColor &barEdge, const QColor &text)
{
    return QStringLiteral(
               // The desktop may have menu bar colors of its own (KDE does), so set the text too.
               "QMenuBar { background: %1; color: %3; }"
               "QMenuBar::item { background: transparent; color: %3; padding: 4px 8px; }"
               "QMenuBar::item:selected, QMenuBar::item:pressed { background: %2; }"
               "QToolBar { background: %1; border-bottom: 1px solid %2; }"
               "QStatusBar { background: %1; border-top: 1px solid %2; color: %3; }"
               "QDockWidget::title { background: %1; padding: 3px; }")
        .arg(bar.name(), barEdge.name(), text.name());
}
}

Theme &Theme::instance()
{
    static Theme theme;
    return theme;
}

QString Theme::key(Id id)
{
    switch (id) {
    case Classic:
        return QStringLiteral("classic");
    case Blue:
        return QStringLiteral("blue");
    case Dark:
        return QStringLiteral("dark");
    case System:
        return QStringLiteral("system");
    }
    return {};
}

QString Theme::name(Id id)
{
    switch (id) {
    case Classic:
        return i18n("&Classic Yellow");
    case Blue:
        return i18n("&Blue");
    case Dark:
        return i18n("&Dark");
    case System:
        return i18n("&System Colors");
    }
    return {};
}

Theme::Id Theme::saved()
{
    const QString k = QSettings().value(QStringLiteral("Appearance/theme"), key(Classic)).toString();
    for (Id id : all()) {
        if (key(id) == k)
            return id;
    }
    return Classic;
}

void Theme::apply(Id id)
{
    m_current = id;
    QSettings().setValue(QStringLiteral("Appearance/theme"), key(id));
    auto *app = qobject_cast<QApplication *>(QCoreApplication::instance());
    if (app) {
        switch (id) {
        case Classic:
            app->setPalette(makePalette(QColor(0xEE, 0xEB, 0xDA), QColor(0x1E, 0x1C, 0x10), Qt::white, QColor(0xF7, 0xF4, 0xE4),
                                        QColor(0xE6, 0xE1, 0xC4), QColor(0x9C, 0x8F, 0x00), Qt::white, QColor(0xFF, 0xFC, 0xD8)));
            app->setStyleSheet(styleSheetFor(QColor(0xE9, 0xE3, 0xBE), QColor(0xB8, 0xAE, 0x6A), QColor(0x1E, 0x1C, 0x10)));
            break;
        case Blue:
            app->setPalette(makePalette(QColor(0xE6, 0xED, 0xF7), QColor(0x14, 0x1E, 0x2E), Qt::white, QColor(0xF1, 0xF5, 0xFB),
                                        QColor(0xD9, 0xE4, 0xF3), QColor(0x2F, 0x63, 0xB0), Qt::white, QColor(0xF4, 0xF8, 0xFF)));
            app->setStyleSheet(styleSheetFor(QColor(0xD3, 0xE0, 0xF2), QColor(0x8D, 0xA7, 0xCC), QColor(0x14, 0x1E, 0x2E)));
            break;
        case Dark:
            app->setPalette(makePalette(QColor(0x2B, 0x2D, 0x30), QColor(0xE2, 0xE2, 0xE2), QColor(0x1E, 0x1F, 0x22), QColor(0x26, 0x28, 0x2B),
                                        QColor(0x36, 0x38, 0x3C), QColor(0x3D, 0x7B, 0xD9), Qt::white, QColor(0x3A, 0x3D, 0x41)));
            app->setStyleSheet(styleSheetFor(QColor(0x25, 0x27, 0x2A), QColor(0x44, 0x47, 0x4C), QColor(0xE2, 0xE2, 0xE2)));
            break;
        case System:
            app->setStyleSheet(QString());
            app->setPalette(QPalette()); // an empty palette means the desktop's colors again
            break;
        }
    }
    // Breeze ships its icons in a light and a dark set; follow the theme when Breeze is in use.
    const QString icons = QIcon::themeName();
    if (icons == QLatin1String("breeze") || icons == QLatin1String("breeze-dark")) {
        const QString wanted = darkPage() ? QStringLiteral("breeze-dark") : QStringLiteral("breeze");
        bool installed = false;
        for (const QString &dir : QIcon::themeSearchPaths())
            installed = installed || QFileInfo::exists(dir + QLatin1Char('/') + wanted + QStringLiteral("/index.theme"));
        if (installed && wanted != icons)
            QIcon::setThemeName(wanted);
    }
    Q_EMIT changed(id);
}

QBrush Theme::workspace(qreal dpr) const
{
    switch (m_current) {
    case Classic: {
        // A fine olive-and-silver checker that reads as warm yellow-green, one device pixel per dot.
        QPixmap dots(2, 2);
        dots.fill(QColor(0xC0, 0xC0, 0xC0));
        QPainter p(&dots);
        p.fillRect(0, 0, 1, 1, QColor(0x80, 0x80, 0x00));
        p.fillRect(1, 1, 1, 1, QColor(0x80, 0x80, 0x00));
        p.end();
        dots.setDevicePixelRatio(qMax<qreal>(1.0, dpr));
        return QBrush(dots);
    }
    case Blue:
        return QColor(0x73, 0x8A, 0xAF);
    case Dark:
        return QColor(0x1A, 0x1B, 0x1D);
    case System:
        return QApplication::palette().color(QPalette::Window).darker(115);
    }
    return Qt::gray;
}

bool Theme::darkPage() const
{
    if (m_current == System)
        return QApplication::palette().color(QPalette::Window).lightness() < 110;
    return m_current == Dark;
}

QColor Theme::dividerColor() const
{
    switch (m_current) {
    case Classic:
        return QColor(0xF3, 0xE9, 0x8C);
    case Blue:
        return QColor(0xC9, 0xD9, 0xF0);
    case Dark:
        return QColor(0x33, 0x36, 0x3A);
    case System:
        return QApplication::palette().color(QPalette::Button);
    }
    return {};
}
