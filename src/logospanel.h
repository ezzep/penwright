// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "logoscatalog.h"

#include <QPointer>
#include <QTimer>
#include <QWidget>
#include <memory>

class LokDocument;
class QBoxLayout;
class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QToolButton;
class QTreeWidget;
class QTreeWidgetItem;

/// The Logos Library panel: books from the user's Logos library that fit what is being
/// written. It watches the document for Bible references ("Matthew 5", "Mt 5:3-12"), lists
/// commentaries and other books on the book referred to most, and opens them in Logos.
/// A search box finds books by title, author, subject or reference. Books the user pins (right-click)
/// stay at the top whatever the passage: sermon archives, journals and the like, which the
/// catalog doesn't tie to a Bible book.
class LogosPanel : public QWidget
{
    Q_OBJECT
public:
    explicit LogosPanel(QWidget *parent = nullptr);
    ~LogosPanel() override;

    void setDocument(LokDocument *doc);
    /// Lays the panel out in a row (docked at the top or bottom) or a column (at a side).
    void setHorizontal(bool horizontal);

    /// Reads the catalog now (also done the first time the panel is shown).
    void loadCatalog();
    /// Uses this text instead of the document's: for tests.
    void setTextForTesting(const QString &text);

    QTreeWidget *results() const { return m_results; }
    QComboBox *topics() const { return m_topics; }
    QLineEdit *searchBox() const { return m_search; }
    const Logos::Catalog *catalog() const { return m_catalog.get(); }

    /// Opens a book in Logos: with the command set in the panel's settings, else in the Logos
    /// program beside the catalog (logosres: link, its own Wine), else through ref.ly in the browser.
    void openBook(const QString &resourceId, const Logos::Reference *ref);

    /// Ids of the pinned books, in the order they were pinned. Kept between runs.
    static QStringList pinnedBooks();
    void setPinned(const QString &resourceId, bool pinned);

Q_SIGNALS:
    void catalogLoaded();

protected:
    void showEvent(QShowEvent *event) override;

private:
    void refreshText();
    void setText(const QString &text);
    void showResults();
    void addHeading(const QString &text);
    void addBook(const Logos::Resource &resource, const QString &reason, bool pinned);
    void showMessage(const QString &message, bool offerChoose);
    void chooseCatalog();
    void setOpenCommand();
    void openItem(QTreeWidgetItem *item, bool atReference);
    void showItemMenu(const QPoint &pos);
    QString catalogPath() const;
    const Logos::Reference *currentReference() const;
    const Logos::Reference *referenceToOpen(Logos::Reference &storage) const;

    QPointer<LokDocument> m_doc;
    std::unique_ptr<Logos::Catalog> m_catalog;
    bool m_loading = false;
    bool m_triedLoad = false;
    QString m_text;
    bool m_testText = false;
    QVector<Logos::Topic> m_topicList;
    QTimer m_timer;
    qint64 m_quietUntil = 0;

    QBoxLayout *m_layout = nullptr;
    QLineEdit *m_search = nullptr;
    QToolButton *m_settings = nullptr;
    QComboBox *m_topics = nullptr;
    QTreeWidget *m_results = nullptr;
    QLabel *m_status = nullptr;
    QPushButton *m_choose = nullptr;
};
