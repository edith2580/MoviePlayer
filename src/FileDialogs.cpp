#include "FileDialogs.h"

#include <QDir>
#include <QFileDialog>
#include <QFileInfo>

#include <algorithm>

#include "I18n.h"

namespace {

QString ExtensionWithDot(const QString& path) {
    const int dot = path.lastIndexOf(QLatin1Char('.'));
    return dot >= 0 ? path.mid(dot).toLower() : QString();
}

}  // namespace

QStringList PickVideoFiles(QWidget* owner) {
    QStringList patterns;
    for (const char* ext : kVideoExtensions) {
        patterns.push_back(QStringLiteral("*") + QLatin1String(ext));
    }
    const QString filter = Tr("dialog.videoFiles").arg(patterns.join(QLatin1Char(' '))) + QStringLiteral(";;") + Tr("dialog.allFiles");
    return QFileDialog::getOpenFileNames(owner, Tr("dialog.openVideo"), QString(), filter);
}

QString PickSubtitleFile(QWidget* owner) {
    QStringList patterns;
    for (const char* ext : kSubtitleExtensions) {
        patterns.push_back(QStringLiteral("*") + QLatin1String(ext));
    }
    const QString filter = Tr("dialog.subtitleFiles").arg(patterns.join(QLatin1Char(' '))) + QStringLiteral(";;") + Tr("dialog.allFiles");
    return QFileDialog::getOpenFileName(owner, Tr("dialog.openSubtitle"), QString(), filter);
}

bool IsSubtitleFile(const QString& path) {
    const QByteArray ext = ExtensionWithDot(path).toLatin1();
    if (ext.isEmpty()) {
        return false;
    }
    return std::any_of(kSubtitleExtensions.begin(), kSubtitleExtensions.end(),
                       [&](const char* known) { return ext == known; });
}

bool IsVideoFile(const QString& path) {
    const QByteArray ext = ExtensionWithDot(path).toLatin1();
    if (ext.isEmpty()) {
        return false;
    }
    return std::any_of(kVideoExtensions.begin(), kVideoExtensions.end(),
                       [&](const char* known) { return ext == known; });
}

QString FindVideoForSubtitle(const QString& subtitle) {
    const QFileInfo subtitleInfo(subtitle);
    const QString subtitleName = subtitleInfo.completeBaseName();
    const QDir dir = subtitleInfo.dir();
    if (subtitleName.isEmpty() || !dir.exists()) {
        return {};
    }

    QString best;
    qsizetype bestLength = 0;
    size_t bestRank = kVideoExtensions.size();

    const QFileInfoList entries = dir.entryInfoList(QDir::Files | QDir::NoDotAndDotDot);
    for (const QFileInfo& entry : entries) {
        const QByteArray ext = ExtensionWithDot(entry.fileName()).toLatin1();
        const auto type = std::find_if(kVideoExtensions.begin(), kVideoExtensions.end(),
                                       [&](const char* known) { return ext == known; });
        if (type == kVideoExtensions.end()) {
            continue;
        }
        const QString videoName = entry.completeBaseName();
        const bool exact = videoName.compare(subtitleName, Qt::CaseInsensitive) == 0;
        const bool tagged = subtitleName.size() > videoName.size() &&
                            subtitleName.at(videoName.size()) == QLatin1Char('.') &&
                            subtitleName.startsWith(videoName, Qt::CaseInsensitive);
        if (!exact && !tagged) {
            continue;
        }
        // The longest name is the closest match. Between formats, the list above decides.
        const size_t rank = static_cast<size_t>(type - kVideoExtensions.begin());
        if (videoName.size() > bestLength || (videoName.size() == bestLength && rank < bestRank)) {
            best = entry.absoluteFilePath();
            bestLength = videoName.size();
            bestRank = rank;
        }
    }
    return best;
}
