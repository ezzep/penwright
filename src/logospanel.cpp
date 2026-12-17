// SPDX-License-Identifier: GPL-3.0-or-later
#include "logospanel.h"
#include "i18n.h"
#include "lokcommands.h"
#include "lokdocument.h"

#include <QApplication>
#include <QBoxLayout>
#include <QClipboard>
#include <QComboBox>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QHeaderView>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QProcess>
#include <QPushButton>
#include <QSettings>
#include <QStandardPaths>
#include <QThread>
#include <QToolButton>
#include <QTreeWidget>

namespace
{
const char kCatalogKey[] = "Logos/catalogPath";
const char kCommandKey[] = "Logos/openCommand";
constexpr int ResourceRole = Qt::UserRole;

QString cacheDir()
{
    return QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + QStringLiteral("/logos");
}
}

LogosPanel::LogosPanel(QWidget *parent)
    : QWidget(parent)
{
    m_layout = new QBoxLayout(QBoxLayout::TopToBottom, this);

    auto *controls = new QWidget(this);
    auto *column = new QVBoxLayout(controls);
    column->setContentsMargins(0, 0, 0, 0);
    auto *row = new QHBoxLayout;
    m_search = new QLineEdit(controls);
    m_search->setPlaceholderText(i18n("Search your library, or a reference"));
    m_search->setClearButtonEnabled(true);
    m_settings = new QToolButton(controls);
    m_settings->setIcon(QIcon::fromTheme(QStringLiteral("configure")));
    m_settings->setToolTip(i18n("Logos library settings"));
    if (m_settings->icon().isNull())
        m_settings->setText(i18n("Options"));
    m_settings->setPopupMode(QToolButton::InstantPopup);
    auto *menu = new QMenu(m_settings);
    menu->addAction(QIcon::fromTheme(QStringLiteral("document-open")), i18n("Choose Catalog File..."), this,
                    &LogosPanel::chooseCatalog);
    menu->addAction(QIcon::fromTheme(QStringLiteral("edit-find")), i18n("Find Catalog Automatically"), this, [this] {
        QSettings().remove(QLatin1String(kCatalogKey));
        loadCatalog();
    });
    menu->addAction(QIcon::fromTheme(QStringLiteral("view-refresh")), i18n("Reload Library"), this,
                    &LogosPanel::loadCatalog);
    menu->addSeparator();
    menu->addAction(i18n("How to Open Books..."), this, &LogosPanel::setOpenCommand);
    m_settings->setMenu(menu);
    row->addWidget(m_search, 1);
    row->addWidget(m_settings);
    column->addLayout(row);

    m_topics = new QComboBox(controls);
    m_topics->setToolTip(i18n("Bible books your document refers to, most first"));
    column->addWidget(m_topics);

    m_status = new QLabel(controls);
    m_status->setWordWrap(true);
    m_status->setTextInteractionFlags(Qt::TextSelectableByMouse);
    column->addWidget(m_status);
    m_choose = new QPushButton(QIcon::fromTheme(QStringLiteral("document-open")), i18n("Choose catalog.db..."), controls);
    m_choose->hide();
    column->addWidget(m_choose);
    column->addStretch(0);

    m_results = new QTreeWidget(this);
    m_results->setColumnCount(2);
    m_results->setHeaderLabels({i18n("Book"), i18n("Author")});
    m_results->setRootIsDecorated(false);
    m_results->setUniformRowHeights(true);
    m_results->setContextMenuPolicy(Qt::CustomContextMenu);
    m_results->header()->setStretchLastSection(true);
    m_results->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_results->header()->setSectionResizeMode(1, QHeaderView::Interactive);
    m_results->header()->setStretchLastSection(false);

    m_layout->addWidget(controls);
    m_layout->addWidget(m_results, 1);
    setHorizontal(false);

    connect(m_search, &QLineEdit::textChanged, this, &LogosPanel::showResults);
    connect(m_topics, &QComboBox::currentIndexChanged, this, &LogosPanel::showResults);
    connect(m_choose, &QPushButton::clicked, this, &LogosPanel::chooseCatalog);
    connect(m_results, &QTreeWidget::itemActivated, this, [this](QTreeWidgetItem *item) { openItem(item, true); });
    connect(m_results, &QTreeWidget::customContextMenuRequested, this, &LogosPanel::showItemMenu);

    m_timer.setSingleShot(true);
    connect(&m_timer, &QTimer::timeout, this, &LogosPanel::refreshText);
    showMessage(i18n("Open this panel to see books from your Logos library."), false);
}

LogosPanel::~LogosPanel() = default;

void LogosPanel::setHorizontal(bool horizontal)
{
    m_layout->setDirection(horizontal ? QBoxLayout::LeftToRight : QBoxLayout::TopToBottom);
    if (QWidget *controls = m_layout->itemAt(0)->widget()) {
        controls->setMaximumWidth(horizontal ? 280 : QWIDGETSIZE_MAX);
        controls->setMinimumWidth(horizontal ? 220 : 0);
    }
    m_results->setMinimumHeight(horizontal ? 80 : 160);
    m_results->header()->resizeSection(1, horizontal ? 240 : 120);
}

void LogosPanel::setDocument(LokDocument *doc)
{
    if (m_doc)
        disconnect(m_doc, nullptr, this, nullptr);
    m_doc = doc;
    m_testText = false;
    if (doc) {
        connect(doc, &LokDocument::invalidated, this, [this] {
            if (QDateTime::currentMSecsSinceEpoch() > m_quietUntil)
                m_timer.start(3000);
        });
        m_timer.start(500);
    } else {
        setText(QString());
    }
}

void LogosPanel::setTextForTesting(const QString &text)
{
    m_testText = true;
    setText(text);
}

void LogosPanel::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    if (!m_triedLoad)
        loadCatalog();
    if (m_doc && !m_testText)
        m_timer.start(100);
}

void LogosPanel::refreshText()
{
    if (!m_doc || m_testText)
        return;
    if (!isVisible()) {
        m_timer.start(3000); // nobody is looking; check later
        return;
    }
    const QString text = LokCommands::plainText(m_doc);
    m_quietUntil = QDateTime::currentMSecsSinceEpoch() + 800; // the export repaints
    setText(text);
}

void LogosPanel::setText(const QString &text)
{
    if (text == m_text && !m_topicList.isEmpty())
        return;
    m_text = text;
    const QVector<Logos::Topic> topics = Logos::topicsOf(text);
    // Keep the reader's choice of book when it is still referred to.
    const Logos::BibleBook *chosen = nullptr;
    if (m_topics->currentIndex() > 0 && m_topics->currentIndex() <= m_topicList.size())
        chosen = m_topicList.at(m_topics->currentIndex() - 1).reference.book;
    const bool changed = [&] {
        if (topics.size() != m_topicList.size())
            return true;
        for (int i = 0; i < topics.size(); ++i)
            if (topics[i].reference.book != m_topicList[i].reference.book
                || topics[i].mentions != m_topicList[i].mentions
                || topics[i].reference.display() != m_topicList[i].reference.display())
                return true;
        return false;
    }();
    if (!changed)
        return;
    m_topicList = topics;
    const QSignalBlocker block(m_topics);
    m_topics->clear();
    m_topics->addItem(topics.isEmpty() ? i18n("No Bible references in this document")
                                       : i18n("Writing about: %1", topics.first().reference.display()));
    int select = 0;
    for (int i = 0; i < topics.size(); ++i) {
        const Logos::Topic &t = topics[i];
        m_topics->addItem(t.mentions == 1 ? i18n("%1 (1 reference)", t.reference.display())
                                          : i18n("%1 (%2 references)", t.reference.display(), QString::number(t.mentions)));
        if (chosen && t.reference.book == chosen)
            select = i + 1;
    }
    m_topics->setCurrentIndex(select);
    showResults();
}

const Logos::Reference *LogosPanel::currentReference() const
{
    if (m_topicList.isEmpty())
        return nullptr;
    const int index = m_topics->currentIndex();
    return &m_topicList.at(index <= 0 ? 0 : index - 1).reference;
}

void LogosPanel::showResults()
{
    m_results->clear();
    if (!m_catalog || m_catalog->isEmpty()) {
        m_topics->setEnabled(false);
        return;
    }
    m_topics->setEnabled(!m_topicList.isEmpty() && m_search->text().trimmed().isEmpty());
    QVector<Logos::Match> matches;
    QString summary;
    const QString query = m_search->text().trimmed();
    if (!query.isEmpty()) {
        matches = m_catalog->search(query, 200);
        summary = matches.isEmpty() ? i18n("No books match “%1”.", query)
                                    : i18n("%1 books match “%2”.", QString::number(matches.size()), query);
    } else if (const Logos::Reference *ref = currentReference()) {
        matches = m_catalog->matchBook(*ref->book, 200);
        summary = matches.isEmpty() ? i18n("No books in your library are on %1.", ref->book->name)
                                    : i18n("%1 books on %2. Double-click one to open it at %3.", QString::number(matches.size()),
                                           ref->book->name, ref->display());
    } else {
        summary = i18n("Write a Bible reference, such as Matthew 5, or search above.");
    }
    for (const Logos::Match &m : std::as_const(matches)) {
        // Several books may be called just "Matthew"; the abbreviation tells them apart.
        QString title = m.resource->title;
        const QString abbrev = m.resource->abbreviatedTitle;
        if (!abbrev.isEmpty() && abbrev.compare(title, Qt::CaseInsensitive) != 0 && !title.contains(abbrev))
            title += QStringLiteral(" (%1)").arg(abbrev);
        auto *item = new QTreeWidgetItem(m_results, {title, m.resource->authors});
        item->setData(0, ResourceRole, m.resource->id);
        item->setIcon(0, QIcon::fromTheme(m.resource->isCommentary() ? QStringLiteral("accessories-dictionary")
                                                                    : QStringLiteral("application-epub+zip")));
        QString tip = QStringLiteral("<b>%1</b>").arg(m.resource->title.toHtmlEscaped());
        if (!m.resource->authors.isEmpty())
            tip += QStringLiteral("<br>%1").arg(m.resource->authors.toHtmlEscaped());
        if (!m.resource->series.isEmpty())
            tip += QStringLiteral("<br><i>%1</i>").arg(m.resource->series.toHtmlEscaped());
        tip += QStringLiteral("<br>%1").arg(m.reason.toHtmlEscaped());
        item->setToolTip(0, tip);
        item->setToolTip(1, m.resource->authors);
    }
    m_status->setText(summary + QLatin1Char(' ')
                      + i18n("%1 books in your library.", QString::number(m_catalog->resources().size())));
}

void LogosPanel::showMessage(const QString &message, bool offerChoose)
{
    m_results->clear();
    m_status->setText(message);
    m_choose->setVisible(offerChoose);
}

QString LogosPanel::catalogPath() const
{
    const QString saved = QSettings().value(QLatin1String(kCatalogKey)).toString();
    if (!saved.isEmpty())
        return saved;
    const QStringList found = Logos::findCatalogs();
    return found.isEmpty() ? QString() : found.first();
}

void LogosPanel::loadCatalog()
{
    if (m_loading)
        return;
    m_triedLoad = true;
    const QString path = catalogPath();
    if (path.isEmpty()) {
#ifdef Q_OS_WIN
        showMessage(i18n("Penwright could not find your Logos library. Choose its catalog.db, under "
                         "AppData\\Local\\Logos\\Data\\<id>\\LibraryCatalog in your user folder."),
                    true);
#else
        showMessage(i18n("Penwright could not find your Logos library. Choose its catalog.db, in the Wine "
                         "prefix under drive_c/users/<you>/AppData/Local/Logos/Data/<id>/LibraryCatalog."),
                    true);
#endif
        return;
    }
    m_loading = true;
    showMessage(i18n("Reading your Logos library..."), false);
    auto catalog = std::make_shared<Logos::Catalog>();
    auto error = std::make_shared<QString>();
    auto ok = std::make_shared<bool>(false);
    QThread *thread = QThread::create([catalog, error, ok, path] { *ok = catalog->load(path, cacheDir(), error.get()); });
    connect(thread, &QThread::finished, this, [this, thread, catalog, error, ok, path] {
        thread->deleteLater();
        m_loading = false;
        if (!*ok) {
            showMessage(i18n("Could not read the Logos library at %1: %2", QDir::toNativeSeparators(path), *error), true);
            return;
        }
        m_catalog = std::make_unique<Logos::Catalog>(std::move(*catalog));
        m_choose->hide();
        showResults();
        m_status->setToolTip(i18n("Catalog: %1", QDir::toNativeSeparators(path)));
        Q_EMIT catalogLoaded();
    });
    thread->start();
}

void LogosPanel::chooseCatalog()
{
    QString start = QFileInfo(catalogPath()).absolutePath();
    if (start.isEmpty() || start == QLatin1String("."))
        start = QDir::homePath();
    const QString path = QFileDialog::getOpenFileName(this, i18n("Choose the Logos Catalog"), start,
                                                      i18n("Logos catalog (catalog.db);;All files (*)"));
    if (path.isEmpty())
        return;
    QSettings().setValue(QLatin1String(kCatalogKey), path);
    loadCatalog();
}

void LogosPanel::setOpenCommand()
{
    bool ok = false;
    const QString command = QInputDialog::getText(
        this, i18n("How to Open Books"),
        i18n("Leave this empty and Penwright opens books in the Logos program it finds next to your "
             "catalog (run with its own Wine), or else in your web browser through ref.ly.\n\n"
             "Or give your own command. {link} stands for the Logos link (logosres:...) and {url} "
             "for the ref.ly web link, for example:\nenv WINEPREFIX=%1/.wine wine \"C:\\Program Files\\Logos\\Logos.exe\" {link}",
             QDir::homePath()),
        QLineEdit::Normal, QSettings().value(QLatin1String(kCommandKey)).toString(), &ok);
    if (ok)
        QSettings().setValue(QLatin1String(kCommandKey), command.trimmed());
}

void LogosPanel::openBook(const QString &resourceId, const Logos::Reference *ref)
{
    const QUrl url = Logos::linkFor(resourceId, ref);
    const QString link = Logos::appLinkFor(resourceId, ref);
    const QString command = QSettings().value(QLatin1String(kCommandKey)).toString().trimmed();
    if (!command.isEmpty()) {
        QStringList args = QProcess::splitCommand(command);
        bool placed = false;
        for (QString &a : args) {
            if (a.contains(QLatin1String("{url}")) || a.contains(QLatin1String("{link}"))) {
                a.replace(QLatin1String("{url}"), url.toString(QUrl::FullyEncoded));
                a.replace(QLatin1String("{link}"), link);
                placed = true;
            }
        }
        if (!placed)
            args << url.toString(QUrl::FullyEncoded);
        const QString program = args.takeFirst();
        QProcess::startDetached(program, args);
        return;
    }
    // Straight into the Logos program, when we can find it: works offline and skips the browser.
    if (const auto app = Logos::findApp(catalogPath(), QStandardPaths::findExecutable(QStringLiteral("wine")))) {
        const QStringList cmd = app->command(link);
        QProcess process;
        process.setProgram(cmd.first());
        process.setArguments(cmd.mid(1));
        if (!app->prefix.isEmpty()) {
            QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
            env.insert(QStringLiteral("WINEPREFIX"), app->prefix);
            env.insert(QStringLiteral("WINEDEBUG"), QStringLiteral("-all"));
            process.setProcessEnvironment(env);
        }
        process.setStandardOutputFile(QProcess::nullDevice());
        process.setStandardErrorFile(QProcess::nullDevice());
        if (process.startDetached())
            return;
    }
    QDesktopServices::openUrl(url);
}

const Logos::Reference *LogosPanel::referenceToOpen(Logos::Reference &storage) const
{
    // A reference typed in the search box ("Matthew 5:3") wins; otherwise the one the
    // document is about.
    const QString query = m_search->text().trimmed();
    if (query.isEmpty())
        return currentReference();
    const QVector<Logos::Reference> refs = Logos::findReferences(query);
    if (refs.isEmpty() || !refs.first().book)
        return nullptr;
    storage = refs.first();
    return &storage;
}

void LogosPanel::openItem(QTreeWidgetItem *item, bool atReference)
{
    if (!item)
        return;
    const QString id = item->data(0, ResourceRole).toString();
    Logos::Reference storage;
    openBook(id, atReference ? referenceToOpen(storage) : nullptr);
}

void LogosPanel::showItemMenu(const QPoint &pos)
{
    QTreeWidgetItem *item = m_results->itemAt(pos);
    if (!item)
        return;
    const QString id = item->data(0, ResourceRole).toString();
    Logos::Reference storage;
    const Logos::Reference *ref = referenceToOpen(storage);
    QMenu menu(this);
    if (ref)
        menu.addAction(i18n("Open at %1", ref->display()), this, [this, item] { openItem(item, true); });
    menu.addAction(i18n("Open in Logos"), this, [this, item] { openItem(item, false); });
    menu.addSeparator();
    const QUrl link = Logos::linkFor(id, ref);
    menu.addAction(QIcon::fromTheme(QStringLiteral("edit-copy")), i18n("Copy Link"), this,
                   [link] { QApplication::clipboard()->setText(link.toString()); });
    menu.exec(m_results->viewport()->mapToGlobal(pos));
}
