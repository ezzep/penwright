// SPDX-License-Identifier: GPL-3.0-or-later
#include "lokdocument.h"
#include "lokengine.h"
#include "unoargs.h"

#include <LibreOfficeKit/LibreOfficeKitEnums.h>

#include <QFile>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMetaObject>
#include <QTimer>
#include <utility>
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

QString lockFilePath(const QString &documentPath)
{
    const QFileInfo info(documentPath);
    return info.absoluteDir().filePath(QStringLiteral(".~lock.") + info.fileName() + QLatin1Char('#'));
}

std::optional<DocumentLock> documentLock(const QString &documentPath)
{
    QFile file(lockFilePath(documentPath));
    if (!file.open(QIODevice::ReadOnly))
        return std::nullopt;
    // "<full name>,<user>,<host>,<date>,<profile url>;"
    QString line = QString::fromUtf8(file.readAll()).trimmed();
    if (line.endsWith(QLatin1Char(';')))
        line.chop(1);
    const QStringList parts = line.split(QLatin1Char(','));
    DocumentLock lock;
    lock.user = parts.value(0).trimmed().isEmpty() ? parts.value(1) : parts.value(0);
    lock.host = parts.value(2);
    lock.since = parts.value(3);
    lock.profile = parts.value(4);
    return lock;
}

bool removeDocumentLock(const QString &documentPath)
{
    return QFile::remove(lockFilePath(documentPath));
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
    m_doc->initializeForRendering(R"({".uno:SpellOnline":{"type":"boolean","value":"true"}})");
    m_viewId = m_doc->getView();
    m_bgra = m_doc->getTileMode() == LOK_TILEMODE_BGRA;
    m_doc->registerCallback(&LokDocument::callback, this);
    refreshSize();
    // Should the engine never say it's ready, don't hold commands forever.
    QTimer::singleShot(3000, this, &LokDocument::markReady);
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
    activate();
    return m_doc->getParts();
}

QImage LokDocument::render(const QSize &pixelSize, const QRect &twips) const
{
    activate();
    QImage image(pixelSize, m_bgra ? QImage::Format_ARGB32_Premultiplied : QImage::Format_RGBA8888_Premultiplied);
    if (image.isNull() || twips.isEmpty())
        return image;
    image.fill(Qt::transparent);
    // paintPartTile, not paintTile: newer LibreOffice (25.x and later) only sends repaint
    // requests for areas painted through paintPartTile (see LokEngine::start). Writer has a
    // single part (0) and mode 0.
    m_doc->paintPartTile(image.bits(), 0, 0, pixelSize.width(), pixelSize.height(),
                         twips.x(), twips.y(), twips.width(), twips.height());
    return image;
}

void LokDocument::postKey(int type, int charCode, int keyCode)
{
    activate();
    m_doc->postKeyEvent(type, charCode, keyCode);
}

void LokDocument::postMouse(int type, const QPoint &twips, int count, int buttons, int modifiers)
{
    activate();
    m_doc->postMouseEvent(type, twips.x(), twips.y(), count, buttons, modifiers);
}

void LokDocument::reactivateFrame()
{
    // LibreOffice sends UNO commands to the desktop's "active frame". On Windows its hidden
    // document windows lose that status (there is no real focus to keep it), and every
    // command then fails with "Failed to dispatch". Switching views is what sets the
    // active frame again, so keep a spare view of the document to switch through.
    if (m_spareViewId < 0) {
        m_spareViewId = m_doc->createView();
        if (m_spareViewId < 0)
            return;
    }
    m_doc->setView(m_spareViewId);
    m_doc->setView(m_viewId);
}

void LokDocument::setVisibleArea(const QRect &twips)
{
    if (twips.isEmpty() || twips == m_visibleArea)
        return;
    m_visibleArea = twips;
    activate();
    m_doc->setClientVisibleArea(twips.x(), twips.y(), twips.width(), twips.height());
}

void LokDocument::setDarkPage(bool dark)
{
    // The color scheme belongs to the whole engine, so this changes every open document.
    LokEngine::instance().setDarkPages(dark);
    uno(".uno:ChangeTheme", UnoArgs::build({UnoArgs::string(QStringLiteral("NewTheme"), LokEngine::colorSchemeName(dark))}));
}

void LokDocument::activate() const
{
    // Newer LibreOffice (25.x and later) answers getView() per document, so it can't tell
    // whether another document's view is the current one. setView() returns early when the
    // view is already current, so calling it every time is cheap.
    if (m_viewId >= 0)
        m_doc->setView(m_viewId);
}

QString LokDocument::viewDebug() const
{
    return QStringLiteral("view %1, current %2, %3 views").arg(m_viewId).arg(m_doc->getView()).arg(m_doc->getViewsCount());
}

void LokDocument::markReady()
{
    if (m_ready)
        return;
    m_ready = true;
    const auto pending = std::exchange(m_pendingUno, {});
    for (const auto &[command, args] : pending)
        uno(command, args);
}

void LokDocument::uno(const QByteArray &command, const QByteArray &jsonArgs)
{
    if (!m_ready) {
        m_pendingUno.append({command, jsonArgs});
        return;
    }
    activate();
    static const bool debug = qEnvironmentVariableIsSet("PENWRIGHT_DEBUG_CALLBACKS");
    const char *args = jsonArgs.isEmpty() ? nullptr : jsonArgs.constData();
    m_doc->postUnoCommand(command.constData(), args, debug);
#ifdef Q_OS_WIN
    lok::Office *office = LokEngine::instance().office();
    char *error = office->getError();
    const bool failed = error && qstrncmp(error, "Failed to dispatch", 18) == 0;
    if (error)
        office->freeError(error);
    if (failed) {
        reactivateFrame();
        m_doc->postUnoCommand(command.constData(), args, debug);
    }
#endif
}

bool LokDocument::saveAs(const QString &path, const QString &format, bool takeOwnership, QString *error)
{
    activate();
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

QVector<QRect> LokDocument::pageRects() const
{
    activate();
    char *rects = m_doc->getPartPageRectangles();
    if (!rects)
        return {};
    const QVector<QRect> result = parseLokRects(QByteArray(rects));
    free(rects);
    return result;
}

QJsonValue LokDocument::commandValues(const QByteArray &command) const
{
    activate();
    char *values = m_doc->getCommandValues(command.constData());
    if (!values)
        return {};
    const QJsonObject obj = QJsonDocument::fromJson(QByteArray(values)).object();
    free(values);
    return obj.value(QStringLiteral("commandValues"));
}

QByteArray LokDocument::selection(const QByteArray &mimeType) const
{
    activate();
    char *text = m_doc->getTextSelection(mimeType.constData());
    if (!text)
        return {};
    QByteArray result(text);
    free(text);
    return result;
}

bool LokDocument::paste(const QByteArray &mimeType, const QByteArray &data)
{
    activate();
    return m_doc->paste(mimeType.constData(), data.constData(), size_t(data.size()));
}

void LokDocument::callback(int type, const char *payload, void *data)
{
    auto *self = static_cast<LokDocument *>(data);
    const QByteArray copy(payload ? payload : "");
    static const bool debug = qEnvironmentVariableIsSet("PENWRIGHT_DEBUG_CALLBACKS");
    static const bool debugTiles = qEnvironmentVariableIsSet("PENWRIGHT_DEBUG_TILES");
    if ((debug && type != LOK_CALLBACK_INVALIDATE_TILES) || (debugTiles && type == LOK_CALLBACK_INVALIDATE_TILES))
        qDebug("lok callback %d: %s", type, copy.left(type == LOK_CALLBACK_CONTEXT_MENU ? 20000 : 200).constData());
    // LibreOffice may call us from its own thread; hop to ours.
    QMetaObject::invokeMethod(self, [self, type, copy] { self->handleCallback(type, copy); }, Qt::QueuedConnection);
}

void LokDocument::handleCallback(int type, const QByteArray &payload)
{
    // The view is live once it reports a cursor or a command state.
    if (!m_ready && (type == LOK_CALLBACK_INVALIDATE_VISIBLE_CURSOR || type == LOK_CALLBACK_STATE_CHANGED))
        QTimer::singleShot(50, this, &LokDocument::markReady);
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
    case LOK_CALLBACK_CONTEXT_MENU: {
        const QJsonObject obj = QJsonDocument::fromJson(payload).object();
        const QJsonArray menu = obj.value(QStringLiteral("menu")).toArray();
        if (!menu.isEmpty())
            Q_EMIT contextMenuRequested(menu);
        break;
    }
    case LOK_CALLBACK_SEARCH_NOT_FOUND:
        Q_EMIT searchNotFound(QString::fromUtf8(payload));
        break;
    case LOK_CALLBACK_SEARCH_RESULT_SELECTION: {
        const QJsonObject obj = QJsonDocument::fromJson(payload).object();
        // LibreOffice writes highlightAll as a string ("true"); accept a real boolean too.
        const QJsonValue all = obj.value(QStringLiteral("highlightAll"));
        Q_EMIT searchFound(obj.value(QStringLiteral("searchString")).toString(),
                           obj.value(QStringLiteral("searchResultSelection")).toArray().size(),
                           all.toBool() || all.toString() == QLatin1String("true"));
        break;
    }
    case LOK_CALLBACK_CONTEXT_CHANGED: {
        const QJsonObject obj = QJsonDocument::fromJson(payload).object();
        Q_EMIT contextChanged(obj.value(QStringLiteral("context")).toString());
        break;
    }
    default:
        break;
    }
}
