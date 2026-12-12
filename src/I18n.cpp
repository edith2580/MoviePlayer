#include "I18n.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QLocale>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTextDocument>

#include <algorithm>
#include <array>
#include <map>
#include <optional>
#include <set>
#include <utility>

namespace I18n {
namespace {

// Language files come from anyone, so everything read from them is bounded and checked.
constexpr qint64 kMaxFileBytes = 1024 * 1024;
constexpr int kMaxFilesPerDirectory = 200;
constexpr qsizetype kMaxTextLength = 4000;
constexpr qsizetype kMaxNameLength = 80;

const QString kReferenceCode = QStringLiteral("ko");  // The source text, which the others must match.
const QString kFallbackCode = QStringLiteral("en");   // For keys a language lacks, and unknown systems.

struct LanguageData {
    QString name;
    QHash<QString, QString> strings;
};

struct State {
    std::map<QString, LanguageData> languages;  // By normalized code.
    QString current;
    // Where Text looks, in order: the chosen language, English, Korean.
    std::vector<const QHash<QString, QString>*> chain;
    QStringList warnings;
};

State& GetState() {
    static State state;
    return state;
}

// "pt_BR" and "PT-br" are the same language.
QString NormalizeCode(QString code) {
    code.replace(QLatin1Char('_'), QLatin1Char('-'));
    return code.toLower();
}

bool IsValidCode(const QString& code) {
    static const QRegularExpression pattern(QStringLiteral("^[A-Za-z]{2,3}([-_][A-Za-z0-9]{2,8})*$"));
    return pattern.match(code).hasMatch();
}

std::set<int> Placeholders(const QString& text) {
    static const QRegularExpression pattern(QStringLiteral("%(\\d{1,2})"));
    std::set<int> found;
    QRegularExpressionMatchIterator it = pattern.globalMatch(text);
    while (it.hasNext()) {
        found.insert(it.next().captured(1).toInt());
    }
    return found;
}

// Labels and message boxes show text that looks like HTML as HTML, which would let a
// language file add links or pictures. Such text is refused rather than escaped.
bool LooksLikeMarkup(const QString& text) {
    return Qt::mightBeRichText(text);
}

QString CleanName(QString name) {
    name = name.simplified();
    name.removeIf([](QChar c) { return c.category() == QChar::Other_Control || c.category() == QChar::Other_Format; });
    if (name.size() > kMaxNameLength || LooksLikeMarkup(name)) {
        return {};
    }
    return name;
}

struct FileContent {
    QString name;
    QHash<QString, QString> strings;
};

std::optional<FileContent> ReadLanguageFile(const QString& path, QStringList& warnings) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        warnings << QStringLiteral("%1: cannot open (%2)").arg(path, file.errorString());
        return std::nullopt;
    }
    if (file.size() > kMaxFileBytes) {
        warnings << QStringLiteral("%1: larger than %2 bytes, skipped").arg(path).arg(kMaxFileBytes);
        return std::nullopt;
    }
    QJsonParseError error{};
    const QJsonDocument doc = QJsonDocument::fromJson(file.read(kMaxFileBytes), &error);
    if (error.error != QJsonParseError::NoError || !doc.isObject()) {
        warnings << QStringLiteral("%1: not a JSON object (%2 at offset %3)")
                        .arg(path, error.errorString()).arg(error.offset);
        return std::nullopt;
    }
    const QJsonObject root = doc.object();
    FileContent content;
    content.name = CleanName(root.value(QStringLiteral("meta")).toObject().value(QStringLiteral("name")).toString());
    const QJsonObject strings = root.value(QStringLiteral("strings")).toObject();
    for (auto it = strings.begin(); it != strings.end(); ++it) {
        if (!it.value().isString()) {
            warnings << QStringLiteral("%1: \"%2\" is not text").arg(path, it.key());
            continue;
        }
        const QString text = it.value().toString();
        if (text.size() > kMaxTextLength) {
            warnings << QStringLiteral("%1: \"%2\" is too long").arg(path, it.key());
            continue;
        }
        if (LooksLikeMarkup(text)) {
            warnings << QStringLiteral("%1: \"%2\" looks like HTML, which isn't allowed").arg(path, it.key());
            continue;
        }
        content.strings.insert(it.key(), text);
    }
    return content;
}

QString CleanPath(const QString& path) {
    return QDir::cleanPath(QDir(path).absolutePath());
}

// Lowest priority first: a later folder's file replaces an earlier one's text, key by key.
QStringList SearchDirectories() {
    const QString appDir = QCoreApplication::applicationDirPath();
    QStringList dirs;
    dirs << QDir(appDir).filePath(QStringLiteral("languages"));  // Windows, and a build folder.
#if defined(Q_OS_MACOS)
    dirs << QDir(appDir).filePath(QStringLiteral("../Resources/languages"));
#elif defined(Q_OS_LINUX)
    dirs << QDir(appDir).filePath(QStringLiteral("../share/movieplayer/languages"));  // .deb and AppImage.
    // An AppImage is read-only inside: files can go beside the .AppImage file instead.
    const QString appImage = qEnvironmentVariable("APPIMAGE");
    if (!appImage.isEmpty()) {
        dirs << QDir(QFileInfo(appImage).absolutePath()).filePath(QStringLiteral("languages"));
    }
#endif
    dirs << UserDirectory();

    QStringList unique;
    for (const QString& dir : dirs) {
        const QString clean = CleanPath(dir);
        unique.removeAll(clean);  // Seen again later: keep the later, stronger place.
        unique << clean;
    }
    return unique;
}

void AddFile(State& state, const QString& path, bool builtIn) {
    const QString fileCode = QFileInfo(path).completeBaseName();
    if (!IsValidCode(fileCode)) {
        state.warnings << QStringLiteral("%1: the file name isn't a language code such as ko or pt-BR").arg(path);
        return;
    }
    std::optional<FileContent> content = ReadLanguageFile(path, state.warnings);
    if (!content) {
        return;
    }
    const QString code = NormalizeCode(fileCode);
    const auto reference = state.languages.find(kReferenceCode);
    const bool isReference = builtIn && code == kReferenceCode;

    LanguageData& language = state.languages[code];
    if (!content->name.isEmpty()) {
        language.name = content->name;
    }
    int ignored = 0;
    for (auto it = content->strings.cbegin(); it != content->strings.cend(); ++it) {
        if (!isReference) {
            // Only keys the app uses, with the same %1, %2... as the Korean text.
            if (reference == state.languages.end() || !reference->second.strings.contains(it.key())) {
                ++ignored;
                continue;
            }
            if (Placeholders(it.value()) != Placeholders(reference->second.strings.value(it.key()))) {
                state.warnings << QStringLiteral("%1: \"%2\" must use the same %N markers as the Korean text")
                                      .arg(path, it.key());
                continue;
            }
        }
        language.strings.insert(it.key(), it.value());
    }
    if (ignored > 0) {
        state.warnings << QStringLiteral("%1: %2 unknown keys ignored").arg(path).arg(ignored);
    }
}

void AddDirectory(State& state, const QString& dir) {
    const QFileInfoList files = QDir(dir).entryInfoList({QStringLiteral("*.json")}, QDir::Files | QDir::Readable, QDir::Name);
    int count = 0;
    for (const QFileInfo& file : files) {
        if (++count > kMaxFilesPerDirectory) {
            state.warnings << QStringLiteral("%1: more than %2 files, the rest skipped").arg(dir).arg(kMaxFilesPerDirectory);
            break;
        }
        AddFile(state, file.filePath(), false);
    }
}

QString PickLanguage(const State& state, const QString& requested) {
    const auto has = [&state](const QString& code) { return state.languages.count(code) > 0; };
    if (!requested.isEmpty() && has(NormalizeCode(requested))) {
        return NormalizeCode(requested);
    }
    for (const QString& ui : QLocale::system().uiLanguages()) {
        const QString code = NormalizeCode(ui);
        if (has(code)) {
            return code;
        }
        const QString base = code.section(QLatin1Char('-'), 0, 0);
        if (has(base)) {
            return base;
        }
    }
    return has(kFallbackCode) ? kFallbackCode : kReferenceCode;
}

}  // namespace

void Initialize(const QString& code) {
    State& state = GetState();
    state = State{};
    // The Korean text comes first: every other file is checked against it.
    AddFile(state, QStringLiteral(":/languages/ko.json"), true);
    for (const QFileInfo& file : QDir(QStringLiteral(":/languages")).entryInfoList({QStringLiteral("*.json")}, QDir::Files)) {
        if (NormalizeCode(file.completeBaseName()) != kReferenceCode) {
            AddFile(state, file.filePath(), true);
        }
    }
    for (const QString& dir : SearchDirectories()) {
        AddDirectory(state, dir);
    }
    for (auto it = state.languages.begin(); it != state.languages.end();) {
        if (it->second.strings.isEmpty()) {
            it = state.languages.erase(it);  // Nothing usable in it.
        } else {
            if (it->second.name.isEmpty()) {
                it->second.name = it->first;
            }
            ++it;
        }
    }

    state.current = PickLanguage(state, code);
    for (const QString& link : {state.current, kFallbackCode, kReferenceCode}) {
        const auto it = state.languages.find(link);
        if (it != state.languages.end() &&
            std::find(state.chain.begin(), state.chain.end(), &it->second.strings) == state.chain.end()) {
            state.chain.push_back(&it->second.strings);
        }
    }
}

QString CurrentCode() {
    return GetState().current;
}

std::vector<Language> Languages() {
    std::vector<Language> list;
    for (const auto& [code, data] : GetState().languages) {
        list.push_back({code, data.name});
    }
    std::sort(list.begin(), list.end(), [](const Language& a, const Language& b) {
        return a.name.localeAwareCompare(b.name) < 0;
    });
    return list;
}

QString UserDirectory() {
#if defined(Q_OS_WIN)
    // Beside settings.ini.
    const QString appData = qEnvironmentVariable("APPDATA");
    if (!appData.isEmpty()) {
        return CleanPath(QDir(appData).filePath(QStringLiteral("MoviePlayer/languages")));
    }
#endif
    return CleanPath(QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)).filePath(QStringLiteral("languages")));
}

QStringList LoadWarnings() {
    return GetState().warnings;
}

QString Text(const QString& key) {
    for (const QHash<QString, QString>* strings : GetState().chain) {
        const auto it = strings->constFind(key);
        if (it != strings->cend()) {
            return *it;
        }
    }
    return key;  // A key missing from the Korean file too: shows where the text belongs.
}

}  // namespace I18n
