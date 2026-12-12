#include "AppLog.h"

#include <QCoreApplication>
#include <QDate>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMutex>
#include <QMutexLocker>
#include <QStandardPaths>
#include <QSysInfo>
#include <QTime>

namespace AppLog {
namespace {

constexpr const char* kFilePrefix = "MoviePlayer-";
constexpr const char* kFileSuffix = ".log";

QMutex& Lock() {
    static QMutex mutex;
    return mutex;
}

struct State {
    bool enabled = false;
    QFile file;
    QDate fileDate;
    QString directory;  // Resolved once, on first use.
};

State& GetState() {
    static State state;
    return state;
}

// Whether a file can be made in the folder, which needn't exist yet but whose parent must.
// Checked by trying, since a folder's permissions (ACLs on Windows) say little up front.
bool CanWriteIn(const QString& dir) {
    const bool existed = QFileInfo(dir).isDir();
    if (!existed && !QDir().mkpath(dir)) {
        return false;
    }
    QFile probe(QDir(dir).filePath(QStringLiteral(".write-test-%1").arg(QCoreApplication::applicationPid())));
    const bool ok = probe.open(QIODevice::WriteOnly);
    if (ok) {
        probe.close();
        probe.remove();
    }
    if (!existed) {
        QDir().rmdir(dir);  // Made only to try: it comes back with the first log line.
    }
    return ok;
}

QString PreferredDirectory() {
#if defined(Q_OS_MACOS)
    // Writing inside the app bundle would break its code signature.
    return QDir::home().filePath(QStringLiteral("Library/Logs/MoviePlayer"));
#else
    QString base = QCoreApplication::applicationDirPath();
#if defined(Q_OS_LINUX)
    // An AppImage runs from a read-only mount: use the folder the .AppImage file sits in.
    const QString appImage = qEnvironmentVariable("APPIMAGE");
    if (!appImage.isEmpty()) {
        base = QFileInfo(appImage).absolutePath();
    }
#endif
    return QDir(base).filePath(QStringLiteral("logs"));
#endif
}

QString FallbackDirectory() {
    return QDir(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation)).filePath(QStringLiteral("logs"));
}

// Call with the lock held.
const QString& ResolvedDirectory(State& state) {
    if (state.directory.isEmpty()) {
        const QString preferred = PreferredDirectory();
        state.directory = CanWriteIn(preferred) ? preferred : FallbackDirectory();
    }
    return state.directory;
}

void RemoveOldFiles(const QString& dir) {
    const QDateTime cutoff = QDateTime::currentDateTime().addDays(-kKeepDays);
    const QStringList pattern{QString::fromLatin1(kFilePrefix) + QLatin1Char('*') + QString::fromLatin1(kFileSuffix)};
    for (const QFileInfo& entry : QDir(dir).entryInfoList(pattern, QDir::Files)) {
        if (entry.lastModified() < cutoff) {
            QFile::remove(entry.absoluteFilePath());
        }
    }
}

// Opens today's file, or keeps the one already open for today. Call with the lock held.
bool EnsureFile(State& state) {
    const QDate today = QDate::currentDate();
    if (state.file.isOpen() && state.fileDate == today) {
        return true;
    }
    state.file.close();
    const QString dir = ResolvedDirectory(state);
    if (!QDir().mkpath(dir)) {
        return false;
    }
    const QString name = QString::fromLatin1(kFilePrefix) + today.toString(Qt::ISODate) + QString::fromLatin1(kFileSuffix);
    state.file.setFileName(QDir(dir).filePath(name));
    if (!state.file.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text)) {
        return false;
    }
    state.fileDate = today;
    return true;
}

// Call with the lock held.
void WriteLocked(State& state, const QString& source, const QString& level, const QString& text) {
    if (!state.enabled || !EnsureFile(state)) {
        return;
    }
    const QString line = QStringLiteral("%1 [%2] %3: %4\n")
                             .arg(QTime::currentTime().toString(QStringLiteral("HH:mm:ss.zzz")), source, level,
                                  text.trimmed());
    state.file.write(line.toUtf8());
    // Unbuffered, so the lines before a crash or a hang make it to the file.
    state.file.flush();
}

QtMessageHandler previousHandler = nullptr;

// Set while this thread holds the lock. A Qt warning raised in there (by QFile, say) must not
// come back through the handler and wait on the lock it already holds.
thread_local bool insideLog = false;

class LockedScope {
public:
    LockedScope() : locker_(&Lock()) { insideLog = true; }
    ~LockedScope() { insideLog = false; }
    LockedScope(const LockedScope&) = delete;
    LockedScope& operator=(const LockedScope&) = delete;

private:
    QMutexLocker<QMutex> locker_;
};

void HandleQtMessage(QtMsgType type, const QMessageLogContext& context, const QString& message) {
    if (!insideLog && type != QtDebugMsg) {
        const char* level = type == QtInfoMsg       ? "info"
                            : type == QtWarningMsg  ? "warn"
                            : type == QtCriticalMsg ? "error"
                                                    : "fatal";
        Write(QStringLiteral("qt"), QString::fromLatin1(level), message);
    }
    if (previousHandler) {
        previousHandler(type, context, message);
    }
}

}  // namespace

void SetEnabled(bool enabled) {
    LockedScope scope;
    State& state = GetState();
    if (state.enabled == enabled) {
        return;
    }
    if (enabled) {
        state.enabled = true;
        RemoveOldFiles(ResolvedDirectory(state));
        WriteLocked(state, QStringLiteral("app"), QStringLiteral("info"),
                    QStringLiteral("Logging started: MoviePlayer %1, %2 (%3)")
                        .arg(QCoreApplication::applicationVersion(), QSysInfo::prettyProductName(),
                             QSysInfo::currentCpuArchitecture()));
    } else {
        WriteLocked(state, QStringLiteral("app"), QStringLiteral("info"), QStringLiteral("Logging stopped"));
        state.enabled = false;
        state.file.close();
    }
}

bool IsEnabled() {
    LockedScope scope;
    return GetState().enabled;
}

QString Directory() {
    LockedScope scope;
    return ResolvedDirectory(GetState());
}

void Write(const QString& source, const QString& level, const QString& text) {
    LockedScope scope;
    WriteLocked(GetState(), source, level, text);
}

void InstallQtMessageHandler() {
    previousHandler = qInstallMessageHandler(HandleQtMessage);
}

}  // namespace AppLog
