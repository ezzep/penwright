// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QBrush>
#include <QObject>
#include <QString>

/// The app's looks. Classic is the default: a warm yellow workspace in the spirit of
/// 1990s word processors, drawn with Penwright's own colors.
class Theme : public QObject
{
    Q_OBJECT
public:
    enum Id { Classic, Blue, Dark, System };
    Q_ENUM(Id)

    static Theme &instance();
    static QList<Id> all() { return {Classic, Blue, Dark, System}; }
    static QString key(Id id);  ///< settings and action name part: "classic", "blue", ...
    static QString name(Id id); ///< menu text

    Id current() const { return m_current; }
    /// The theme saved in the settings (Classic if none).
    static Id saved();
    /// Applies @p id to the whole application and saves it.
    void apply(Id id);

    /// What surrounds the page in the document view.
    QBrush workspace(qreal devicePixelRatio) const;
    /// True when documents should be shown on a dark page.
    bool darkPage() const;
    /// Background for the divider tabs above the page.
    QColor dividerColor() const;

Q_SIGNALS:
    void changed(Theme::Id id);

private:
    Theme() = default;
    Id m_current = System;
};
