#pragma once

#include <QString>

// Daily log files for tracking down problems, off unless turned on in the settings.
// They go to a "logs" folder next to the executable when it can be written there, and to a
// per-user folder otherwise (an admin install, an AppImage, a .deb, or a macOS app bundle).
namespace AppLog {

inline constexpr int kKeepDays = 30;  // Older log files are removed when logging starts.

// Starts or stops writing. Safe to call from any thread, like Write.
void SetEnabled(bool enabled);
bool IsEnabled();

// The folder the log files go to. It is only created once there is something to write.
QString Directory();

// Writes one line stamped with the time, into today's file. Does nothing while logging is off.
void Write(const QString& source, const QString& level, const QString& text);

// Also records Qt's own warnings and errors (qWarning and the like) while logging is on.
void InstallQtMessageHandler();

}  // namespace AppLog
