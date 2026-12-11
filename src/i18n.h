// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#ifdef HAVE_KF6
#include <KLocalizedString>
#else
#include <QCoreApplication>
#include <QString>

// Plain-Qt stand-ins for KDE's i18n() so the same source builds without KDE Frameworks.
inline QString i18n(const char *text)
{
    return QCoreApplication::translate("penwright", text);
}
template<typename... Args>
inline QString i18n(const char *text, const Args &...args)
{
    return QCoreApplication::translate("penwright", text).arg(args...);
}
inline QString i18nc(const char *, const char *text)
{
    return i18n(text);
}
#endif
