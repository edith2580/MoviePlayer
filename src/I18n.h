#pragma once

#include <QString>
#include <QStringList>

#include <vector>

// The app's text in each language, from JSON files anyone can add.
//
// A language is one file named after its code, such as ko.json or pt-BR.json:
//
//   {
//     "meta": { "name": "Korean (한국어)", "author": "...", "appVersion": "0.1.9" },
//     "strings": { "menu.openFile": "파일 열기...", "osd.speed": "배속 %1배" }
//   }
//
// Korean and English are built in. Files in the language folders add languages or replace
// built-in text key by key, so a file may hold only some keys. A key a language lacks shows
// in English, then in Korean. %1, %2... mark where numbers and names go: a translation must
// use the same ones as the Korean text, or it's ignored. Text is always shown as plain text.
namespace I18n {

struct Language {
    QString code;  // The file's name without .json, such as "ko".
    QString name;  // meta.name, shown in the language list.
};

// Reads every language and picks `code`, or the system's language when it's empty or
// missing. Call once, before any window is made: a change applies after a restart.
void Initialize(const QString& code);

QString CurrentCode();
std::vector<Language> Languages();  // Sorted by name.

// Where a user can always add a language file. Others are searched too: see I18n.cpp.
QString UserDirectory();

// Problems found in the language files, for the log.
QStringList LoadWarnings();

QString Text(const QString& key);

}  // namespace I18n

// The text for `key` in the chosen language. Fill %1, %2... with QString::arg.
inline QString Tr(const char* key) {
    return I18n::Text(QString::fromLatin1(key));
}
