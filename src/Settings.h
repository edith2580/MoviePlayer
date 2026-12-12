#pragma once

#include <QRect>
#include <array>
#include <optional>

#include "MpvPlayer.h"
#include "Playlist.h"
#include "Shortcuts.h"

inline constexpr int kMinSeekSeconds = 1;
inline constexpr int kMaxSeekSeconds = 600;
inline constexpr int kMinSubtitleFontSize = 10;
inline constexpr int kMaxSubtitleFontSize = 150;
inline constexpr int kMaxSubtitleHeightPercent = 100;
inline constexpr std::array<double, 10> kSubtitleOutlineSizes{
    0.0, 0.5, 1.0, kDefaultSubtitleOutlineSize, 2.0, 3.0, 4.0, 5.0, 6.0, 8.0,
};

// What the settings window changes.
struct Preferences {
    int seekSeconds = 5;
    SubtitleStyle subtitleStyle;
    ShortcutTable shortcuts = DefaultShortcuts();
    bool autoAdvance = true;  // Play the next file in the playlist when one ends.
    RepeatMode repeat = RepeatMode::None;
    // Moving to another file in the playlist keeps the window's size unless this is on.
    bool fitWindowOnPlaylistChange = false;
    // Decode on the graphics card. Off decodes on the CPU, for drivers that garble some frames.
    bool hardwareDecoding = true;
    // Daily log files, for tracking down problems such as garbled frames. See AppLog.
    bool saveLogs = false;
    // The language file's code, such as "ko". Empty follows the system. Applies after a restart.
    QString language;

    bool operator==(const Preferences&) const = default;
};

// What the app remembers between runs. Stored in settings.ini.
struct Settings {
    double volume = 100.0;
    SubtitleEncoding subtitleEncoding = SubtitleEncoding::Korean;
    // The window's normal, non-maximized rectangle. Opening a video keeps its
    // position but replaces its size with one that fits the video.
    std::optional<QRect> windowPosition;
    bool windowMaximized = false;
    std::array<int, kVideoAdjustmentCount> videoAdjustments{};
    Preferences preferences;
};

// Missing or invalid values fall back to the defaults above.
Settings LoadSettings();
void SaveSettings(const Settings& settings);
