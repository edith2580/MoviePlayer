#include "ContextMenu.h"

#include <QAction>
#include <QFileInfo>
#include <QMenu>

#include <array>
#include <functional>

#include "I18n.h"
#include "TimeFormat.h"

namespace {

constexpr std::array<double, 8> kSpeeds{0.5, 0.75, 1.0, 1.25, 1.5, 1.75, 2.0, 3.0};
constexpr std::array<AspectMode, 5> kAspects{
    AspectMode::Original, AspectMode::Ratio16x9, AspectMode::Ratio4x3, AspectMode::Ratio235x100, AspectMode::Stretch,
};
constexpr std::array<int, 4> kRotations{0, 90, 180, 270};
constexpr std::array<VideoAdjustment, kVideoAdjustmentCount> kAdjustments{
    VideoAdjustment::Brightness, VideoAdjustment::Contrast, VideoAdjustment::Saturation, VideoAdjustment::Hue, VideoAdjustment::Gamma,
};
constexpr std::array<ShortcutAction, kVideoAdjustmentCount> kLowerActions{
    ShortcutAction::BrightnessDown, ShortcutAction::ContrastDown, ShortcutAction::SaturationDown, ShortcutAction::HueDown, ShortcutAction::GammaDown,
};
constexpr std::array<ShortcutAction, kVideoAdjustmentCount> kRaiseActions{
    ShortcutAction::BrightnessUp, ShortcutAction::ContrastUp, ShortcutAction::SaturationUp, ShortcutAction::HueUp, ShortcutAction::GammaUp,
};

// '&' marks a shortcut letter in menu text, so a literal one has to be doubled.
QString EscapeForMenu(const QString& text) {
    QString escaped = text;
    escaped.replace(QLatin1Char('&'), QStringLiteral("&&"));
    return escaped;
}

// Shows the action's current key at the right of the menu item, if it has one.
QString WithKey(const QString& label, const ShortcutTable& shortcuts, ShortcutAction action) {
    const KeyChord chord = shortcuts[static_cast<size_t>(action)];
    return chord == kNoKey ? label : label + QLatin1Char('\t') + KeyChordName(chord);
}

// The action's own name, as in the shortcut list.
QString WithKey(ShortcutAction action, const ShortcutTable& shortcuts) {
    return WithKey(ShortcutLabel(action), shortcuts, action);
}

QAction* AddItem(QMenu* menu, const QString& text, bool checked = false, bool enabled = true) {
    QAction* action = menu->addAction(text);
    action->setCheckable(checked);
    action->setChecked(checked);
    action->setEnabled(enabled);
    return action;
}

QAction* ExecAt(QMenu& menu, PopupPlace place) {
    QPoint pos = place.point;
    if (place.centered) {
        const QSize hint = menu.sizeHint();
        pos -= QPoint(hint.width() / 2, hint.height() / 2);
    }
    return menu.exec(pos);
}

}  // namespace

std::optional<size_t> ShowChapterMenu(QWidget* owner, PopupPlace place, const PlaybackState& state) {
    QMenu menu(owner);
    std::optional<size_t> picked;
    for (size_t i = 0; i < state.chapters.size(); ++i) {
        const Chapter& chapter = state.chapters[i];
        const bool current = state.chapter && *state.chapter == static_cast<int64_t>(i);
        QAction* act = AddItem(&menu, EscapeForMenu(chapter.title) + QLatin1Char('\t') + FormatTime(chapter.time), current);
        QObject::connect(act, &QAction::triggered, [&picked, i] { picked = i; });
    }
    ExecAt(menu, place);
    return picked;
}

PlaylistChoice ShowPlaylistMenu(QWidget* owner, PopupPlace place, const QStringList& files, size_t current,
                                bool autoAdvance, RepeatMode repeat) {
    QMenu menu(owner);
    PlaylistChoice choice;

    QObject::connect(AddItem(&menu, Tr("playlist.autoAdvance"), autoAdvance), &QAction::triggered, [&] {
        choice.action = PlaylistChoice::Action::ToggleAutoAdvance;
    });
    QObject::connect(AddItem(&menu, Tr("playlist.repeatOne"), repeat == RepeatMode::One), &QAction::triggered, [&] {
        choice.action = PlaylistChoice::Action::ToggleRepeatOne;
    });
    QObject::connect(AddItem(&menu, Tr("playlist.repeatAll"), repeat == RepeatMode::All), &QAction::triggered, [&] {
        choice.action = PlaylistChoice::Action::ToggleRepeatAll;
    });
    menu.addSeparator();

    if (files.isEmpty()) {
        AddItem(&menu, Tr("playlist.empty"), false, false);
    }
    for (qsizetype i = 0; i < files.size(); ++i) {
        const QString name = QFileInfo(files[i]).fileName();
        const size_t idx = static_cast<size_t>(i);
        QAction* act = AddItem(&menu, QString::number(i + 1) + QStringLiteral(". ") + EscapeForMenu(name), idx == current);
        QObject::connect(act, &QAction::triggered, [&choice, idx] {
            choice.action = PlaylistChoice::Action::Play;
            choice.index = idx;
        });
    }
    ExecAt(menu, place);
    return choice;
}

QString AspectLabel(AspectMode aspect) {
    switch (aspect) {
    case AspectMode::Ratio16x9:
        return QStringLiteral("16:9");
    case AspectMode::Ratio4x3:
        return QStringLiteral("4:3");
    case AspectMode::Ratio235x100:
        return QStringLiteral("2.35:1");
    case AspectMode::Stretch:
        return Tr("aspect.stretch");
    case AspectMode::Original:
        break;
    }
    return Tr("aspect.original");
}

QString VideoAdjustmentLabel(VideoAdjustment adjustment) {
    switch (adjustment) {
    case VideoAdjustment::Contrast:
        return Tr("adjust.contrast");
    case VideoAdjustment::Saturation:
        return Tr("adjust.saturation");
    case VideoAdjustment::Hue:
        return Tr("adjust.hue");
    case VideoAdjustment::Gamma:
        return Tr("adjust.gamma");
    case VideoAdjustment::Brightness:
        break;
    }
    return Tr("adjust.brightness");
}

QString TrackLabel(const MediaTrack& track) {
    QString label;
    if (!track.externalFileName.isEmpty()) {
        label = Tr("track.external").arg(track.externalFileName);
    } else {
        label = !track.title.isEmpty()      ? track.title
              : !track.language.isEmpty()   ? track.language
                                            : Tr("track.number").arg(track.id);
        if (!track.title.isEmpty() && !track.language.isEmpty()) {
            label += QStringLiteral(" [") + track.language + QStringLiteral("]");
        }
        if (!track.codec.isEmpty()) {
            label += QStringLiteral(" (") + track.codec + QStringLiteral(")");
        }
    }
    if (track.channels > 0) {
        label += QLatin1Char(' ') + QString::number(track.channels) + QStringLiteral("ch");
    }
    return label;
}

MenuChoice ShowContextMenu(QWidget* owner, QPoint screenPoint, const PlaybackState& state, const ShortcutTable& shortcuts) {
    const bool fileOpen = !state.fileName.isEmpty();
    QMenu menu(owner);
    MenuChoice choice;

    QObject::connect(AddItem(&menu, Tr("menu.openFile")), &QAction::triggered, [&] {
        choice.action = MenuChoice::Action::OpenVideo;
    });
    menu.addSeparator();

    // Subtitle menu
    QMenu* subMenu = menu.addMenu(Tr("menu.subtitles"));
    bool anySubSelected = false;
    for (const MediaTrack& track : state.tracks) {
        anySubSelected = anySubSelected || (track.type == TrackType::Subtitle && track.selected);
    }
    QObject::connect(AddItem(subMenu, Tr("menu.subtitlesOff"), !anySubSelected, fileOpen), &QAction::triggered, [&] {
        choice.action = MenuChoice::Action::SelectSubtitle;
        choice.trackId = std::nullopt;
    });
    for (const MediaTrack& track : state.tracks) {
        if (track.type == TrackType::Subtitle) {
            const int64_t id = track.id;
            QObject::connect(AddItem(subMenu, EscapeForMenu(TrackLabel(track)), track.selected), &QAction::triggered, [&, id] {
                choice.action = MenuChoice::Action::SelectSubtitle;
                choice.trackId = id;
            });
        }
    }
    subMenu->addSeparator();
    QObject::connect(AddItem(subMenu, Tr("menu.openSubtitle"), false, fileOpen), &QAction::triggered, [&] {
        choice.action = MenuChoice::Action::OpenSubtitle;
    });
    const QString subDelayText = Tr("menu.resetSubtitleDelay").arg(QString::asprintf("%+.1f", state.subtitleDelay));
    QObject::connect(AddItem(subMenu, subDelayText, false, state.subtitleDelay != 0.0), &QAction::triggered, [&] {
        choice.action = MenuChoice::Action::ResetSubtitleDelay;
    });
    QMenu* encodingMenu = subMenu->addMenu(Tr("menu.subtitleEncoding"));
    QObject::connect(AddItem(encodingMenu, Tr("menu.encodingKorean"), state.subtitleEncoding == SubtitleEncoding::Korean),
                     &QAction::triggered, [&] {
                         choice.action = MenuChoice::Action::SetSubtitleEncoding;
                         choice.encoding = SubtitleEncoding::Korean;
                     });
    QObject::connect(AddItem(encodingMenu, Tr("menu.encodingAuto"), state.subtitleEncoding == SubtitleEncoding::Auto),
                     &QAction::triggered, [&] {
                         choice.action = MenuChoice::Action::SetSubtitleEncoding;
                         choice.encoding = SubtitleEncoding::Auto;
                     });

    // Audio menu
    bool hasAudio = false;
    for (const MediaTrack& track : state.tracks) {
        if (track.type == TrackType::Audio) {
            hasAudio = true;
            break;
        }
    }
    QMenu* audioMenu = menu.addMenu(Tr("menu.audio"));
    audioMenu->setEnabled(fileOpen && hasAudio);
    for (const MediaTrack& track : state.tracks) {
        if (track.type == TrackType::Audio) {
            const int64_t id = track.id;
            QObject::connect(AddItem(audioMenu, EscapeForMenu(TrackLabel(track)), track.selected), &QAction::triggered, [&, id] {
                choice.action = MenuChoice::Action::SelectAudio;
                choice.trackId = id;
            });
        }
    }
    audioMenu->addSeparator();
    const QString audioDelayText = Tr("menu.resetAudioDelay").arg(QString::asprintf("%+.1f", state.audioDelay));
    QObject::connect(AddItem(audioMenu, audioDelayText, false, state.audioDelay != 0.0), &QAction::triggered, [&] {
        choice.action = MenuChoice::Action::ResetAudioDelay;
    });

    // Playback menu
    QMenu* playbackMenu = menu.addMenu(Tr("menu.playback"));
    QMenu* speedMenu = playbackMenu->addMenu(Tr("menu.speed"));
    for (double spd : kSpeeds) {
        const QString label = Tr("menu.speedValue").arg(QString::asprintf("%g", spd));
        QObject::connect(AddItem(speedMenu, label, state.speed == spd), &QAction::triggered, [&, spd] {
            choice.action = MenuChoice::Action::SetSpeed;
            choice.speed = spd;
        });
    }
    playbackMenu->addSeparator();
    QObject::connect(AddItem(playbackMenu, WithKey(ShortcutAction::LoopStart, shortcuts), false, fileOpen),
                     &QAction::triggered, [&] { choice.action = MenuChoice::Action::LoopStart; });
    QObject::connect(AddItem(playbackMenu, WithKey(ShortcutAction::LoopEnd, shortcuts), false, fileOpen),
                     &QAction::triggered, [&] { choice.action = MenuChoice::Action::LoopEnd; });
    QObject::connect(AddItem(playbackMenu, WithKey(ShortcutAction::LoopClear, shortcuts), false,
                             state.loopStart.has_value() || state.loopEnd.has_value()),
                     &QAction::triggered, [&] { choice.action = MenuChoice::Action::ClearLoop; });
    playbackMenu->addSeparator();
    QObject::connect(AddItem(playbackMenu, WithKey(ShortcutAction::FrameForward, shortcuts), false, fileOpen),
                     &QAction::triggered, [&] { choice.action = MenuChoice::Action::StepForward; });
    QObject::connect(AddItem(playbackMenu, WithKey(ShortcutAction::FrameBackward, shortcuts), false, fileOpen),
                     &QAction::triggered, [&] { choice.action = MenuChoice::Action::StepBackward; });

    // Video menu
    QMenu* videoMenu = menu.addMenu(Tr("menu.video"));
    QMenu* aspectMenu = videoMenu->addMenu(Tr("menu.aspect"));
    for (AspectMode asp : kAspects) {
        QObject::connect(AddItem(aspectMenu, AspectLabel(asp), state.aspect == asp), &QAction::triggered, [&, asp] {
            choice.action = MenuChoice::Action::SetAspect;
            choice.aspect = asp;
        });
    }
    QMenu* rotationMenu = videoMenu->addMenu(Tr("menu.rotation"));
    for (int rot : kRotations) {
        const QString label = rot == 0 ? Tr("menu.rotationNone") : Tr("menu.rotationDegrees").arg(rot);
        QObject::connect(AddItem(rotationMenu, label, state.rotation == rot), &QAction::triggered, [&, rot] {
            choice.action = MenuChoice::Action::SetRotation;
            choice.rotation = rot;
        });
    }
    QMenu* adjustMenu = videoMenu->addMenu(Tr("menu.adjust"));
    bool anyAdjusted = false;
    for (size_t i = 0; i < kAdjustments.size(); ++i) {
        const int value = state.adjustments[i];
        anyAdjusted = anyAdjusted || value != 0;
        const VideoAdjustment adj = kAdjustments[i];
        const QString name = VideoAdjustmentLabel(adj);
        const QString lower = Tr("menu.adjustLower").arg(name, QString::asprintf("%+d", value));
        const QString raise = Tr("menu.adjustRaise").arg(name, QString::asprintf("%+d", value));
        QObject::connect(AddItem(adjustMenu, WithKey(lower, shortcuts, kLowerActions[i])), &QAction::triggered, [&, adj] {
            choice.action = MenuChoice::Action::AdjustVideo;
            choice.adjustment = adj;
            choice.adjustmentDirection = -1;
        });
        QObject::connect(AddItem(adjustMenu, WithKey(raise, shortcuts, kRaiseActions[i])), &QAction::triggered, [&, adj] {
            choice.action = MenuChoice::Action::AdjustVideo;
            choice.adjustment = adj;
            choice.adjustmentDirection = 1;
        });
    }
    adjustMenu->addSeparator();
    QObject::connect(AddItem(adjustMenu, WithKey(Tr("menu.resetAll"), shortcuts, ShortcutAction::VideoReset), false, anyAdjusted),
                     &QAction::triggered, [&] { choice.action = MenuChoice::Action::ResetVideo; });

    menu.addSeparator();
    QObject::connect(AddItem(&menu, WithKey(Tr("menu.settings"), shortcuts, ShortcutAction::OpenSettings)),
                     &QAction::triggered, [&] { choice.action = MenuChoice::Action::OpenSettings; });

    menu.exec(screenPoint);
    return choice;
}
