// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QString>
#include <QStringList>

/// Spelling, grammar and thesaurus setup for the LibreOffice engine.
///
/// LibreOffice reads its linguistic settings from the profile when it starts, so
/// prepareProfile() must run before LokEngine::start(). It:
///  - registers the bundled SCOWL "large" American English dictionary,
///  - installs the biblical word list and the personal dictionary as user dictionaries,
///  - points LibreOffice's built-in LanguageTool checker at the configured server.
namespace WritingTools
{
struct Settings {
    bool grammar = true;
    /// LanguageTool server root, without the /v2 suffix.
    QString languageToolUrl = QStringLiteral("http://localhost:8081");
};

/// Penwright's shared data folder (dictionaries, word lists). PENWRIGHT_DATA_DIR overrides it.
QString dataDir();
/// The bundled hunspell .aff file, or empty if it isn't installed.
QString bundledDictionary();
/// The biblical word list (plain text, one word per line), or empty if it isn't installed.
QString biblicalWordList();

/// Words from a plain list: one per line, blank lines and lines starting with # skipped.
QStringList readWordList(const QString &path);

/// The user dictionary that "Add to Dictionary" writes to.
QString personalDictionaryPath(const QString &profileDir);
/// Adds @p word to the personal dictionary. LibreOffice reads it at the next start;
/// callers should also tell the running engine to ignore the word (SpellCheckIgnoreAll).
bool addToPersonalDictionary(const QString &profileDir, const QString &word);

/// Writes the settings above into the LibreOffice profile at @p profileDir.
bool prepareProfile(const QString &profileDir, const Settings &settings, QString *error = nullptr);

/// The settings saved by the app (QSettings), with defaults.
Settings loadSettings();
void saveSettings(const Settings &settings);
}
