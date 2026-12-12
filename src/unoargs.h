// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QByteArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QString>
#include <initializer_list>
#include <utility>

/// Builds the JSON argument object LibreOfficeKit expects for a UNO command:
/// {"Name": {"type": "string", "value": "..."}, ...}
namespace UnoArgs
{
struct Arg {
    QString name;
    QString type;
    QJsonValue value;
};

inline Arg string(const QString &name, const QString &value) { return {name, QStringLiteral("string"), value}; }
inline Arg boolean(const QString &name, bool value) { return {name, QStringLiteral("boolean"), value}; }
inline Arg longValue(const QString &name, qint64 value) { return {name, QStringLiteral("long"), value}; }
inline Arg shortValue(const QString &name, int value) { return {name, QStringLiteral("short"), value}; }
inline Arg floatValue(const QString &name, double value) { return {name, QStringLiteral("float"), value}; }

inline QByteArray build(std::initializer_list<Arg> args)
{
    QJsonObject obj;
    for (const Arg &a : args)
        obj.insert(a.name, QJsonObject{{QStringLiteral("type"), a.type}, {QStringLiteral("value"), a.value}});
    return QJsonDocument(obj).toJson(QJsonDocument::Compact);
}
}
