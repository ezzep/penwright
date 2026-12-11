// SPDX-License-Identifier: GPL-3.0-or-later
#include "lokdocument.h"
#include "lokengine.h"

#include <LibreOfficeKit/LibreOfficeKitEnums.h>

#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMetaObject>
#include <QUrl>

QRect parseLokRect(const QByteArray &input)
{
    QByteArray payload = input.trimmed();
    if (payload.startsWith('{')) {
        const QJsonObject obj = QJsonDocument::fromJson(payload).object();
        payload = obj.value(QStringLiteral("rectangle")).toString().toUtf8();
    }
    if (payload.isEmpty() || payload == "EMPTY" || payload.startsWith("EMPTY"))
        return {};
    const QList<QByteArray> parts = payload.split(',');
    if (parts.size() < 4)
        return {};
    bool ok[4];
    const int x = parts[0].trimmed().toInt(&ok[0]);
    const int y = parts[1].trimmed().toInt(&ok[1]);
    const int w = parts[2].trimmed().toInt(&ok[2]);
    const int h = parts[3].trimmed().toInt(&ok[3]);
    if (!(ok[0] && ok[1] && ok[2] && ok[3]))
        return {};
    return QRect(x, y, w, h);
}

QVector<QRect> parseLokRects(const QByteArray &payload)
{
    QVector<QRect> rects;
    for (const QByteArray &part : payload.split(';')) {
        const QRect r = parseLokRect(part);
        if (!r.isNull())
            rects.append(r);
    }
    return rects;
}

std::unique_ptr<LokDocument> LokDocument::open(const QString &path, QString *error)
{
    LokEngine &engine = LokEngine::instance();
    if (!engine.start(error))
        return nullptr;

    QByteArray url;
    if (path.isEmpty()) {
        url = "private:factory/swriter";
    } else {
        const QFileInfo info(path);
        if (!info.exists()) {
            if (error)
                *error = QStringLiteral("%1 does not exist.").arg(path);
            return nullptr;
        }
        url = QUrl::fromLocalFile(info.absoluteFilePath()).toEncoded();
    }

    lok::Document *doc = engine.office()->documentLoad(url.constData(), "Language=en-US");
    if (!doc) {
        if (error) {
            char *msg = engine.office()->getError();
            *error = msg ? QString::fromUtf8(msg) : QStringLiteral("LibreOffice could not open the file.");
            if (msg)
                engine.office()->freeError(msg);
        }
        return nullptr;
    }
    return std::unique_ptr<LokDocument>(new LokDocument(doc));
}

LokDocument::LokDocument(lok::Document *doc)
    : m_doc(doc)
{
    m_doc->initializeForRendering("{}");
    m_bgra = m_doc->getTileMode() == LOK_TILEMODE_BGRA;
    m_doc->registerCallback(&LokDocument::callback, this);
    refreshSize();
}

LokDocument::~LokDocument()
{
    m_doc->registerCallback(nullptr, nullptr);
    m_doc.reset();
}

void LokDocument::refreshSize()
{
    long w = 0, h = 0;
    m_doc->getDocumentSize(&w, &h);
    m_size = QSize(int(w), int(h));
}

int LokDocument::pageCount() const
{
    return m_doc->getParts();
}

QImage LokDocument::render(const QSize &pixelSize, const QRect &twips) const
{
    QImage image(pixelSize, m_bgra ? QImage::Format_ARGB32_Premultiplied : QImage::Format_RGBA8888_Premultiplied);
    if (image.isNull() || twips.isEmpty())
        return image;
    image.fill(Qt::transparent);
    m_doc->paintTile(image.bits(), pixelSize.width(), pixelSize.height(),
                     twips.x(), twips.y(), twips.width(), twips.height());
    return image;
}

void LokDocument::postKey(int type, int charCode, int keyCode)
{
    m_doc->postKeyEvent(type, charCode, keyCode);
}

void LokDocument::postMouse(int type, const QPoint &twips, int count, int buttons, int modifiers)
{
    m_doc->postMouseEvent(type, twips.x(), twips.y(), count, buttons, modifiers);
}

void LokDocument::uno(const QByteArray &command, const QByteArray &jsonArgs)
{
    m_doc->postUnoCommand(command.constData(), jsonArgs.isEmpty() ? nullptr : jsonArgs.constData());
}

bool LokDocument::saveAs(const QString &path, const QString &format, bool takeOwnership, QString *error)
{
    const QByteArray url = QUrl::fromLocalFile(QFileInfo(path).absoluteFilePath()).toEncoded();
    const QByteArray fmt = format.toUtf8();
    const bool ok = m_doc->saveAs(url.constData(), fmt.constData(), takeOwnership ? "TakeOwnership" : nullptr);
    if (!ok && error) {
        char *msg = LokEngine::instance().office()->getError();
        *error = msg && *msg ? QString::fromUtf8(msg) : QStringLiteral("LibreOffice could not save %1.").arg(path);
        if (msg)
            LokEngine::instance().office()->freeError(msg);
    }
    return ok;
}

QByteArray LokDocument::selection(const QByteArray &mimeType) const
{
    char *text = m_doc->getTextSelection(mimeType.constData());
    if (!text)
        return {};
    QByteArray result(text);
    free(text);
    return result;
}

bool LokDocument::paste(const QByteArray &mimeType, const QByteArray &data)
{
    return m_doc->paste(mimeType.constData(), data.constData(), size_t(data.size()));
}

void LokDocument::callback(int type, const char *payload, void *data)
{
    auto *self = static_cast<LokDocument *>(data);
    const QByteArray copy(payload ? payload : "");
    // LibreOffice may call us from its own thread; hop to ours.
    QMetaObject::invokeMethod(self, [self, type, copy] { self->handleCallback(type, copy); }, Qt::QueuedConnection);
}

void LokDocument::handleCallback(int type, const QByteArray &payload)
{
    switch (type) {
    case LOK_CALLBACK_INVALIDATE_TILES:
        Q_EMIT invalidated(parseLokRect(payload));
        break;
    case LOK_CALLBACK_INVALIDATE_VISIBLE_CURSOR: {
        const QRect r = parseLokRect(payload);
        if (!r.isNull())
            Q_EMIT cursorMoved(r);
        break;
    }
    case LOK_CALLBACK_CURSOR_VISIBLE:
        Q_EMIT cursorVisibilityChanged(payload.trimmed() == "true");
        break;
    case LOK_CALLBACK_TEXT_SELECTION:
        Q_EMIT selectionChanged(parseLokRects(payload));
        break;
    case LOK_CALLBACK_STATE_CHANGED: {
        QString command, value;
        if (payload.startsWith('{')) {
            const QJsonObject obj = QJsonDocument::fromJson(payload).object();
            command = obj.value(QStringLiteral("commandName")).toString();
            value = obj.value(QStringLiteral("state")).toVariant().toString();
        } else {
            const int eq = payload.indexOf('=');
            if (eq < 0)
                break;
            command = QString::fromUtf8(payload.left(eq));
            value = QString::fromUtf8(payload.mid(eq + 1));
        }
        if (command.isEmpty())
            break;
        m_states.insert(command, value);
        Q_EMIT stateChanged(command, value);
        break;
    }
    case LOK_CALLBACK_DOCUMENT_SIZE_CHANGED:
        refreshSize();
        Q_EMIT sizeChanged(m_size);
        Q_EMIT invalidated(QRect());
        break;
    case LOK_CALLBACK_HYPERLINK_CLICKED:
        Q_EMIT hyperlinkClicked(QString::fromUtf8(payload));
        break;
    default:
        break;
    }
}
