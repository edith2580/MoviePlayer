#include "SettingsDialog.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDate>
#include <QDesktopServices>
#include <QDir>
#include <QDialog>
#include <QFont>
#include <QFontDatabase>
#include <QFrame>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QIcon>
#include <QKeyEvent>
#include <QLabel>
#include <QMessageBox>
#include <QMetaObject>
#include <QProgressBar>
#include <QProxyStyle>
#include <QPushButton>
#include <QSpinBox>
#include <QTabWidget>
#include <QTreeWidget>
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>
#include <optional>
#include <set>

#include "AppInfo.h"
#include "AppLog.h"
#include "AppUpdater.h"
#include "FileAssociation.h"
#include "I18n.h"

namespace {

constexpr int kPreviewPointSize = 18;

// Preserves the native OS button look while adding comfortable padding around text.
class PaddedButtonStyle : public QProxyStyle {
public:
    using QProxyStyle::QProxyStyle;

    QSize sizeFromContents(ContentsType type, const QStyleOption* option, const QSize& size,
                           const QWidget* widget) const override {
        QSize result = QProxyStyle::sizeFromContents(type, option, size, widget);
        if (type == CT_PushButton) {
            result.setWidth(std::max(result.width() + 24, 80));
            result.setHeight(std::max(result.height() + 8, 30));
        }
        return result;
    }
};

class SettingsDialog : public QDialog {
public:
    SettingsDialog(QWidget* owner, const Preferences& current, const std::function<void(const Preferences&)>& apply)
        : QDialog(owner), owner_(owner), working_(current), applied_(current), apply_(apply) {
        setWindowTitle(Tr("settings.title"));
        setModal(true);
        setMinimumSize(540, 480);

        auto* mainLayout = new QVBoxLayout(this);
        mainLayout->setContentsMargins(12, 12, 12, 12);
        mainLayout->setSpacing(10);
        tabs_ = new QTabWidget(this);
        tabs_->addTab(BuildGeneralPage(), Tr("settings.tabGeneral"));
        tabs_->addTab(BuildSubtitlePage(), Tr("settings.tabSubtitles"));
        tabs_->addTab(BuildShortcutPage(), Tr("settings.tabShortcuts"));
        tabs_->addTab(BuildAboutPage(), Tr("settings.tabAbout"));
        mainLayout->addWidget(tabs_, 1);

        auto* buttonRow = new QHBoxLayout();
        buttonRow->setSpacing(8);
        buttonRow->addStretch(1);
        okButton_ = new QPushButton(Tr("button.ok"), this);
        cancelButton_ = new QPushButton(Tr("button.cancel"), this);
        applyButton_ = new QPushButton(Tr("button.apply"), this);
        okButton_->setDefault(true);
        buttonRow->addWidget(okButton_);
        buttonRow->addWidget(cancelButton_);
        buttonRow->addWidget(applyButton_);
        mainLayout->addLayout(buttonRow);

        buttonStyle_ = new PaddedButtonStyle();
        buttonStyle_->setParent(this);
        for (QPushButton* btn : findChildren<QPushButton*>()) {
            btn->setStyle(buttonStyle_);
        }

        connect(okButton_, &QPushButton::clicked, this, [this] {
            Apply();
            accept();
        });
        connect(cancelButton_, &QPushButton::clicked, this, [this] {
            StopCapture(false);
            reject();
        });
        connect(applyButton_, &QPushButton::clicked, this, [this] {
            Apply();
        });

        UpdatePreview();
        UpdateAssociationState();
        UpdateShortcutButtons();
        UpdateApplyButton();
        loading_ = false;
    }

    ~SettingsDialog() override {
        StopCapture(false);
    }

protected:
    bool eventFilter(QObject* watched, QEvent* event) override {
        if (capturing_) {
            if (event->type() == QEvent::ShortcutOverride) {
                event->accept();
                return true;
            }
            if (event->type() == QEvent::KeyPress) {
                auto* keyEvent = static_cast<QKeyEvent*>(event);
                if (!IsModifierKey(keyEvent->key())) {
                    const KeyChord chord = ChordFromKeyEvent(keyEvent);
                    if (CanBeShortcut(chord)) {
                        AssignCapturedChord(chord);
                    } else {
                        shortcutStatus_->setText(Tr("settings.keyNotAllowed").arg(KeyChordName(chord)));
                    }
                }
                return true;
            }
            if (event->type() == QEvent::KeyRelease) {
                return true;
            }
            if (event->type() == QEvent::MouseButtonPress ||
                event->type() == QEvent::MouseButtonDblClick ||
                event->type() == QEvent::WindowDeactivate) {
                StopCapture(true);
                return false;
            }
        }
        return QDialog::eventFilter(watched, event);
    }

private:
    QWidget* BuildGeneralPage() {
        auto* page = new QWidget(this);
        auto* layout = new QVBoxLayout(page);

        auto* languageGroup = new QGroupBox(Tr("settings.language"), page);
        auto* languageLayout = new QVBoxLayout(languageGroup);
        auto* languageRow = new QHBoxLayout();
        languageCombo_ = new QComboBox(languageGroup);
        languageCombo_->addItem(Tr("settings.languageAuto"), QString());
        for (const I18n::Language& language : I18n::Languages()) {
            languageCombo_->addItem(language.name, language.code);
        }
        languageCombo_->setCurrentIndex(std::max(0, languageCombo_->findData(working_.language)));
        languageRow->addWidget(languageCombo_);
        languageRow->addStretch(1);
        languageLayout->addLayout(languageRow);
        auto* languageHint = new QLabel(Tr("settings.languageHint"), languageGroup);
        languageHint->setWordWrap(true);
        languageLayout->addWidget(languageHint);
        auto* languageFolderRow = new QHBoxLayout();
        languageFolderRow->setSpacing(8);
        auto* languagePath = new QLabel(
            Tr("settings.languageFolder").arg(QDir::toNativeSeparators(I18n::UserDirectory())), languageGroup);
        languagePath->setTextInteractionFlags(Qt::TextSelectableByMouse);
        languagePath->setWordWrap(true);
        languageFolderRow->addWidget(languagePath, 1);
        auto* languageOpenBtn = new QPushButton(Tr("button.openFolder"), languageGroup);
        languageFolderRow->addWidget(languageOpenBtn);
        languageLayout->addLayout(languageFolderRow);
        layout->addWidget(languageGroup);

        auto* playGroup = new QGroupBox(Tr("settings.playback"), page);
        auto* playLayout = new QVBoxLayout(playGroup);

        auto* seekRow = new QHBoxLayout();
        seekRow->addWidget(new QLabel(Tr("settings.seekStep"), playGroup));
        seekSpin_ = new QSpinBox(playGroup);
        seekSpin_->setRange(kMinSeekSeconds, kMaxSeekSeconds);
        seekSpin_->setValue(working_.seekSeconds);
        seekRow->addWidget(seekSpin_);
        seekRow->addWidget(new QLabel(Tr("settings.seekUnit"), playGroup));
        seekRow->addStretch(1);
        playLayout->addLayout(seekRow);

        playlistFitCheck_ = new QCheckBox(Tr("settings.fitOnPlaylistChange"), playGroup);
        playlistFitCheck_->setChecked(working_.fitWindowOnPlaylistChange);
        playLayout->addWidget(playlistFitCheck_);

        hwdecCheck_ = new QCheckBox(Tr("settings.hardwareDecoding"), playGroup);
        hwdecCheck_->setChecked(working_.hardwareDecoding);
        playLayout->addWidget(hwdecCheck_);
        auto* hwdecHint = new QLabel(
            Tr("settings.hardwareDecodingHint"), playGroup);
        hwdecHint->setWordWrap(true);
        hwdecHint->setContentsMargins(20, 0, 0, 0);  // Under the checkbox's text, past its box.
        playLayout->addWidget(hwdecHint);
        layout->addWidget(playGroup);

        auto* logGroup = new QGroupBox(Tr("settings.logs"), page);
        auto* logLayout = new QVBoxLayout(logGroup);
        logCheck_ = new QCheckBox(Tr("settings.saveLogs"), logGroup);
        logCheck_->setChecked(working_.saveLogs);
        logLayout->addWidget(logCheck_);
        auto* logHint = new QLabel(
            Tr("settings.logHint")
                .arg(QDate::currentDate().toString(Qt::ISODate))
                .arg(AppLog::kKeepDays),
            logGroup);
        logHint->setWordWrap(true);
        logLayout->addWidget(logHint);
        auto* logRow = new QHBoxLayout();
        logRow->setSpacing(8);
        const QString logDir = QDir::toNativeSeparators(AppLog::Directory());
        auto* logPath = new QLabel(Tr("settings.logLocation").arg(logDir), logGroup);
        logPath->setTextInteractionFlags(Qt::TextSelectableByMouse);
        logPath->setWordWrap(true);
        logRow->addWidget(logPath, 1);
        auto* logOpenBtn = new QPushButton(Tr("button.openFolder"), logGroup);
        logRow->addWidget(logOpenBtn);
        logLayout->addLayout(logRow);
        layout->addWidget(logGroup);

        auto* assocGroup = new QGroupBox(Tr("settings.fileAssociation"), page);
        auto* assocLayout = new QVBoxLayout(assocGroup);
        assocStatus_ = new QLabel(assocGroup);
        assocLayout->addWidget(assocStatus_);

        auto* assocHint = new QLabel(
            Tr("settings.fileAssociationHint"),
            assocGroup);
        assocHint->setWordWrap(true);
        assocLayout->addWidget(assocHint);

        auto* assocButtons = new QHBoxLayout();
        assocButtons->setSpacing(8);
        assocRegisterBtn_ = new QPushButton(Tr("settings.register"), assocGroup);
        assocUnregisterBtn_ = new QPushButton(Tr("settings.unregister"), assocGroup);
        assocDefaultsBtn_ = new QPushButton(Tr("settings.openDefaultApps"), assocGroup);
        assocButtons->addWidget(assocRegisterBtn_);
        assocButtons->addWidget(assocUnregisterBtn_);
        assocButtons->addWidget(assocDefaultsBtn_);
        assocButtons->addStretch(1);
        assocLayout->addLayout(assocButtons);
        layout->addWidget(assocGroup);
        layout->addStretch(1);

        connect(seekSpin_, &QSpinBox::valueChanged, this, [this](int val) {
            if (!loading_) {
                working_.seekSeconds = std::clamp(val, kMinSeekSeconds, kMaxSeekSeconds);
                UpdateApplyButton();
            }
        });
        connect(playlistFitCheck_, &QCheckBox::toggled, this, [this](bool checked) {
            if (!loading_) {
                working_.fitWindowOnPlaylistChange = checked;
                UpdateApplyButton();
            }
        });
        connect(hwdecCheck_, &QCheckBox::toggled, this, [this](bool checked) {
            if (!loading_) {
                working_.hardwareDecoding = checked;
                UpdateApplyButton();
            }
        });
        connect(logCheck_, &QCheckBox::toggled, this, [this](bool checked) {
            if (!loading_) {
                working_.saveLogs = checked;
                UpdateApplyButton();
            }
        });
        connect(languageCombo_, &QComboBox::currentIndexChanged, this, [this] {
            if (!loading_) {
                working_.language = languageCombo_->currentData().toString();
                UpdateApplyButton();
            }
        });
        connect(languageOpenBtn, &QPushButton::clicked, this, [] {
            const QString dir = I18n::UserDirectory();
            QDir().mkpath(dir);
            QDesktopServices::openUrl(QUrl::fromLocalFile(dir));
        });
        connect(logOpenBtn, &QPushButton::clicked, this, [] {
            const QString dir = AppLog::Directory();
            QDir().mkpath(dir);  // Before the first log line, the folder isn't there yet.
            QDesktopServices::openUrl(QUrl::fromLocalFile(dir));
        });
        connect(assocRegisterBtn_, &QPushButton::clicked, this, [this] {
            if (!RegisterFileAssociation()) {
                assocStatus_->setText(Tr("settings.registerFailed"));
                return;
            }
            UpdateAssociationState();
        });
        connect(assocUnregisterBtn_, &QPushButton::clicked, this, [this] {
            UnregisterFileAssociation();
            UpdateAssociationState();
        });
        connect(assocDefaultsBtn_, &QPushButton::clicked, this, [] {
            OpenDefaultAppsSettings();
        });

        return page;
    }

    QWidget* BuildSubtitlePage() {
        auto* page = new QWidget(this);
        auto* layout = new QVBoxLayout(page);
        auto* grid = new QGridLayout();

        grid->addWidget(new QLabel(Tr("settings.font"), page), 0, 0);
        fontCombo_ = new QComboBox(page);
        FillFontList();
        grid->addWidget(fontCombo_, 0, 1, 1, 2);

        grid->addWidget(new QLabel(Tr("settings.fontSize"), page), 1, 0);
        sizeSpin_ = new QSpinBox(page);
        sizeSpin_->setRange(kMinSubtitleFontSize, kMaxSubtitleFontSize);
        sizeSpin_->setValue(working_.subtitleStyle.fontSize);
        grid->addWidget(sizeSpin_, 1, 1);
        grid->addWidget(new QLabel(Tr("settings.fontSizeRange"), page), 1, 2);

        grid->addWidget(new QLabel(Tr("settings.outline"), page), 2, 0);
        outlineCombo_ = new QComboBox(page);
        FillOutlineList();
        grid->addWidget(outlineCombo_, 2, 1);

        grid->addWidget(new QLabel(Tr("settings.height"), page), 3, 0);
        heightSpin_ = new QSpinBox(page);
        heightSpin_->setRange(0, kMaxSubtitleHeightPercent);
        heightSpin_->setValue(working_.subtitleStyle.heightPercent);
        grid->addWidget(heightSpin_, 3, 1);
        grid->addWidget(new QLabel(Tr("settings.heightRange"), page), 3, 2);
        grid->setColumnStretch(2, 1);
        layout->addLayout(grid);

        layout->addWidget(new QLabel(Tr("settings.fontPreview"), page));
        previewLabel_ = new QLabel(Tr("settings.previewText"), page);
        previewLabel_->setAlignment(Qt::AlignCenter);
        previewLabel_->setFrameStyle(QFrame::Panel | QFrame::Sunken);
        previewLabel_->setMinimumHeight(48);
        layout->addWidget(previewLabel_);

        auto* subHint = new QLabel(
            Tr("settings.subtitleHint"),
            page);
        subHint->setWordWrap(true);
        layout->addWidget(subHint);
        layout->addStretch(1);

        connect(fontCombo_, &QComboBox::currentIndexChanged, this, [this](int index) {
            if (!loading_) {
                working_.subtitleStyle.font = index <= 0 ? QString() : fontCombo_->itemText(index);
                UpdatePreview();
                UpdateApplyButton();
            }
        });
        connect(sizeSpin_, &QSpinBox::valueChanged, this, [this](int val) {
            if (!loading_) {
                working_.subtitleStyle.fontSize = std::clamp(val, kMinSubtitleFontSize, kMaxSubtitleFontSize);
                UpdateApplyButton();
            }
        });
        connect(outlineCombo_, &QComboBox::currentIndexChanged, this, [this](int index) {
            if (!loading_ && index >= 0 && static_cast<size_t>(index) < kSubtitleOutlineSizes.size()) {
                working_.subtitleStyle.outlineSize = kSubtitleOutlineSizes[static_cast<size_t>(index)];
                UpdateApplyButton();
            }
        });
        connect(heightSpin_, &QSpinBox::valueChanged, this, [this](int val) {
            if (!loading_) {
                working_.subtitleStyle.heightPercent = std::clamp(val, 0, kMaxSubtitleHeightPercent);
                UpdateApplyButton();
            }
        });

        return page;
    }

    QWidget* BuildShortcutPage() {
        auto* page = new QWidget(this);
        auto* layout = new QVBoxLayout(page);

        shortcutList_ = new QTreeWidget(page);
        shortcutList_->setColumnCount(2);
        shortcutList_->setHeaderLabels({Tr("settings.columnAction"), Tr("settings.columnShortcut")});
        shortcutList_->setRootIsDecorated(false);
        shortcutList_->setSelectionMode(QAbstractItemView::SingleSelection);
        shortcutList_->setUniformRowHeights(true);
        shortcutList_->setAttribute(Qt::WA_InputMethodEnabled, false);
        shortcutList_->header()->setStretchLastSection(true);
        shortcutList_->header()->setSectionResizeMode(0, QHeaderView::Stretch);
        shortcutList_->header()->setSectionResizeMode(1, QHeaderView::Interactive);
        FillShortcutList();
        if (shortcutList_->topLevelItemCount() > 0) {
            shortcutList_->setCurrentItem(shortcutList_->topLevelItem(0));
        }
        layout->addWidget(shortcutList_, 1);

        shortcutStatus_ = new QLabel(Tr("settings.shortcutHint"), page);
        shortcutStatus_->setWordWrap(true);
        layout->addWidget(shortcutStatus_);

        auto* btnRow = new QHBoxLayout();
        btnRow->setSpacing(8);
        shortcutChangeBtn_ = new QPushButton(Tr("settings.change"), page);
        shortcutClearBtn_ = new QPushButton(Tr("settings.clear"), page);
        shortcutDefaultsBtn_ = new QPushButton(Tr("settings.resetShortcuts"), page);
        btnRow->addWidget(shortcutChangeBtn_);
        btnRow->addWidget(shortcutClearBtn_);
        btnRow->addStretch(1);
        btnRow->addWidget(shortcutDefaultsBtn_);
        layout->addLayout(btnRow);

        connect(shortcutList_, &QTreeWidget::currentItemChanged, this, [this] {
            UpdateShortcutButtons();
        });
        connect(shortcutList_, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem* item, int) {
            const int row = shortcutList_->indexOfTopLevelItem(item);
            if (row >= 0) {
                StartCapture(row);
            }
        });
        connect(shortcutChangeBtn_, &QPushButton::clicked, this, [this] {
            const int row = SelectedShortcutRow();
            if (row >= 0) {
                StartCapture(row);
            }
        });
        connect(shortcutClearBtn_, &QPushButton::clicked, this, [this] {
            const int row = SelectedShortcutRow();
            if (row >= 0) {
                working_.shortcuts[static_cast<size_t>(row)] = kNoKey;
                ShowShortcutRow(row);
                shortcutStatus_->setText(Tr("settings.shortcutHint"));
                UpdateShortcutButtons();
                UpdateApplyButton();
            }
        });
        connect(shortcutDefaultsBtn_, &QPushButton::clicked, this, [this] {
            working_.shortcuts = DefaultShortcuts();
            FillShortcutList();
            shortcutStatus_->setText(Tr("settings.shortcutsReset"));
            UpdateShortcutButtons();
            UpdateApplyButton();
        });

        return page;
    }

    QWidget* BuildAboutPage() {
        auto* page = new QWidget(this);
        auto* layout = new QVBoxLayout(page);
        layout->setContentsMargins(12, 12, 12, 12);
        layout->setSpacing(12);

        // 1) Program info header (icon, name, version, install type, GitHub buttons)
        auto* headerRow = new QHBoxLayout();
        headerRow->setSpacing(14);

        auto* iconLabel = new QLabel(page);
        iconLabel->setPixmap(QIcon(QStringLiteral(":/res/app.ico")).pixmap(48, 48));
        iconLabel->setFixedSize(52, 52);
        iconLabel->setAlignment(Qt::AlignCenter);
        headerRow->addWidget(iconLabel, 0, Qt::AlignTop);

        auto* titleCol = new QVBoxLayout();
        titleCol->setSpacing(4);
        auto* nameLabel = new QLabel(QString::fromUtf8(AppInfo::kAppName), page);
        QFont nameFont = nameLabel->font();
        nameFont.setPointSize(nameFont.pointSize() + 3);
        nameFont.setBold(true);
        nameLabel->setFont(nameFont);
        titleCol->addWidget(nameLabel);

        const InstallKind installKind = AppUpdater::DetectInstallKind();
        auto* versionLabel = new QLabel(
            Tr("about.version")
                .arg(QCoreApplication::applicationVersion(), AppUpdater::InstallKindLabel(installKind)),
            page);
        titleCol->addWidget(versionLabel);

        auto* linkRow = new QHBoxLayout();
        linkRow->setContentsMargins(0, 6, 0, 0);
        linkRow->setSpacing(8);
        auto* githubBtn = new QPushButton(Tr("about.openGithub"), page);
        auto* releasesBtn = new QPushButton(Tr("about.releases"), page);
        linkRow->addWidget(githubBtn);
        linkRow->addWidget(releasesBtn);
        linkRow->addStretch(1);
        titleCol->addLayout(linkRow);
        headerRow->addLayout(titleCol, 1);
        layout->addLayout(headerRow);

        connect(githubBtn, &QPushButton::clicked, this, [] {
            QDesktopServices::openUrl(QUrl(QString::fromLatin1(AppInfo::kGithubUrl)));
        });
        connect(releasesBtn, &QPushButton::clicked, this, [] {
            QDesktopServices::openUrl(QUrl(QString::fromLatin1(AppInfo::kGithubReleasesUrl)));
        });

        // 2) GitHub Releases auto-update section
        auto* updateGroup = new QGroupBox(Tr("update.title"), page);
        auto* updateLayout = new QVBoxLayout(updateGroup);
        updateLayout->setContentsMargins(12, 10, 12, 12);
        updateLayout->setSpacing(8);

        updateStatus_ = new QLabel(Tr("update.idle"), updateGroup);
        updateStatus_->setWordWrap(true);
        updateLayout->addWidget(updateStatus_);

        updateProgress_ = new QProgressBar(updateGroup);
        updateProgress_->setRange(0, 100);
        updateProgress_->setValue(0);
        updateProgress_->hide();
        updateLayout->addWidget(updateProgress_);

        auto* updateBtnRow = new QHBoxLayout();
        updateBtnRow->setSpacing(8);
        checkUpdateBtn_ = new QPushButton(Tr("update.check"), updateGroup);
        applyUpdateBtn_ = new QPushButton(Tr("update.now"), updateGroup);
        applyUpdateBtn_->setEnabled(false);
        updateBtnRow->addWidget(checkUpdateBtn_);
        updateBtnRow->addWidget(applyUpdateBtn_);
        updateBtnRow->addStretch(1);
        updateLayout->addLayout(updateBtnRow);
        layout->addWidget(updateGroup);

        updater_ = new AppUpdater(this);
        connect(checkUpdateBtn_, &QPushButton::clicked, this, [this] {
            updater_->CheckForUpdates();
        });
        connect(applyUpdateBtn_, &QPushButton::clicked, this, [this] {
            if (latestRelease_.updateAvailable) {
                updater_->DownloadAndApply(latestRelease_);
            }
        });
        connect(updater_, &AppUpdater::checkStarted, this, [this] {
            checkUpdateBtn_->setEnabled(false);
            applyUpdateBtn_->setEnabled(false);
            updateProgress_->hide();
            updateStatus_->setText(Tr("update.checking"));
        });
        connect(updater_, &AppUpdater::checkFinished, this, [this](const ReleaseInfo& info) {
            latestRelease_ = info;
            checkUpdateBtn_->setEnabled(true);
            if (!info.updateAvailable) {
                applyUpdateBtn_->setEnabled(false);
                applyUpdateBtn_->setText(Tr("update.now"));
                updateStatus_->setText(
                    Tr("update.upToDate")
                        .arg(QCoreApplication::applicationVersion(), info.version));
                return;
            }
            applyUpdateBtn_->setEnabled(true);
            if (info.canAutoUpdate) {
                applyUpdateBtn_->setText(Tr("update.now"));
                updateStatus_->setText(
                    Tr("update.available")
                        .arg(info.version, info.assetName));
            } else if (!info.assetDownloadUrl.isEmpty()) {
                applyUpdateBtn_->setText(Tr("update.downloadPackage"));
                updateStatus_->setText(
                    Tr("update.available")
                        .arg(info.version, info.assetName));
            } else {
                applyUpdateBtn_->setText(Tr("update.openReleases"));
                updateStatus_->setText(
                    Tr("update.availableManual")
                        .arg(info.version));
            }
        });
        connect(updater_, &AppUpdater::checkFailed, this, [this](const QString& error) {
            checkUpdateBtn_->setEnabled(true);
            applyUpdateBtn_->setEnabled(false);
            updateStatus_->setText(error);
        });
        connect(updater_, &AppUpdater::downloadStarted, this, [this](const QString& assetName) {
            checkUpdateBtn_->setEnabled(false);
            applyUpdateBtn_->setEnabled(false);
            updateProgress_->setRange(0, 100);
            updateProgress_->setValue(0);
            updateProgress_->show();
            updateStatus_->setText(Tr("update.downloading").arg(assetName));
        });
        connect(updater_, &AppUpdater::downloadProgress, this, [this](qint64 received, qint64 total) {
            if (total > 0) {
                updateProgress_->setRange(0, 100);
                updateProgress_->setValue(static_cast<int>((received * 100) / total));
                const double recvMb = static_cast<double>(received) / (1024.0 * 1024.0);
                const double totalMb = static_cast<double>(total) / (1024.0 * 1024.0);
                updateStatus_->setText(Tr("update.progress")
                                           .arg(recvMb, 0, 'f', 1)
                                           .arg(totalMb, 0, 'f', 1));
            } else {
                updateProgress_->setRange(0, 0);
            }
        });
        connect(updater_, &AppUpdater::downloadFailed, this, [this](const QString& error) {
            updateProgress_->hide();
            checkUpdateBtn_->setEnabled(true);
            applyUpdateBtn_->setEnabled(latestRelease_.updateAvailable);
            updateStatus_->setText(error);
        });
        connect(updater_, &AppUpdater::updateReadyToApply, this, [this](bool restartRequired, const QString& message) {
            updateProgress_->hide();
            updateStatus_->setText(message);
            if (restartRequired) {
                accept();
                if (owner_) {
                    QMetaObject::invokeMethod(owner_, &QWidget::close, Qt::QueuedConnection);
                } else {
                    QMetaObject::invokeMethod(qApp, &QApplication::quit, Qt::QueuedConnection);
                }
            } else {
                checkUpdateBtn_->setEnabled(true);
                applyUpdateBtn_->setEnabled(true);
                QMessageBox::information(this, Tr("update.title"), message);
            }
        });

        // 3) Used libraries list (managed via AppInfo::kUsedLibraries)
        auto* libGroup = new QGroupBox(Tr("about.libraries"), page);
        auto* libLayout = new QVBoxLayout(libGroup);

        libraryList_ = new QTreeWidget(libGroup);
        libraryList_->setColumnCount(3);
        libraryList_->setHeaderLabels({Tr("about.columnLibrary"), Tr("about.columnLicense"), Tr("about.columnDescription")});
        libraryList_->setRootIsDecorated(false);
        libraryList_->setSelectionMode(QAbstractItemView::SingleSelection);
        libraryList_->setUniformRowHeights(true);
        libraryList_->header()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
        libraryList_->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
        libraryList_->header()->setSectionResizeMode(2, QHeaderView::Stretch);

        for (const AppInfo::LibraryInfo& lib : AppInfo::kUsedLibraries) {
            auto* item = new QTreeWidgetItem(libraryList_);
            QString displayName = QString::fromUtf8(lib.name);
            if (lib.version && lib.version[0] != '\0') {
                displayName += QStringLiteral(" (%1)").arg(QString::fromUtf8(lib.version));
            }
            item->setText(0, displayName);
            item->setText(1, QString::fromUtf8(lib.license));
            item->setText(2, Tr(lib.descriptionKey));
            if (lib.url && lib.url[0] != '\0') {
                const QString url = QString::fromUtf8(lib.url);
                item->setData(0, Qt::UserRole, url);
                item->setToolTip(0, url);
                item->setToolTip(2, url);
            }
        }
        libLayout->addWidget(libraryList_, 1);

        auto* libHint = new QLabel(Tr("about.librariesHint"), libGroup);
        libLayout->addWidget(libHint);
        layout->addWidget(libGroup, 1);

        connect(libraryList_, &QTreeWidget::itemDoubleClicked, this, [](QTreeWidgetItem* item, int) {
            if (!item) {
                return;
            }
            const QString url = item->data(0, Qt::UserRole).toString();
            if (!url.isEmpty()) {
                QDesktopServices::openUrl(QUrl(url));
            }
        });

        return page;
    }

    void FillFontList() {
        std::set<QString> names;
        for (const QString& family : QFontDatabase::families()) {
            if (!family.startsWith(QLatin1Char('@')) && QFontDatabase::isSmoothlyScalable(family)) {
                names.insert(family);
            }
        }
        if (!working_.subtitleStyle.font.isEmpty()) {
            names.insert(working_.subtitleStyle.font);
        }

        fontCombo_->addItem(Tr("settings.defaultFont"));
        int selected = 0;
        for (const QString& name : names) {
            fontCombo_->addItem(name);
            if (name == working_.subtitleStyle.font) {
                selected = fontCombo_->count() - 1;
            }
        }
        fontCombo_->setCurrentIndex(selected);
    }

    void FillOutlineList() {
        for (size_t i = 0; i < kSubtitleOutlineSizes.size(); ++i) {
            const double size = kSubtitleOutlineSizes[i];
            QString label;
            if (size == 0.0) {
                label = Tr("settings.outlineNone");
            } else if (size == kDefaultSubtitleOutlineSize) {
                label = Tr("settings.outlineDefault").arg(QString::asprintf("%g", size));
            } else {
                label = QString::asprintf("%g", size);
            }
            outlineCombo_->addItem(label);
            if (size == working_.subtitleStyle.outlineSize) {
                outlineCombo_->setCurrentIndex(static_cast<int>(i));
            }
        }
    }

    void UpdatePreview() {
        QFont font = previewLabel_->font();
        if (!working_.subtitleStyle.font.isEmpty()) {
            font.setFamily(working_.subtitleStyle.font);
        } else {
            font.setFamily(QApplication::font().family());
        }
        font.setPointSize(kPreviewPointSize);
        previewLabel_->setFont(font);
    }

    void UpdateAssociationState() {
        const bool registered = IsFileAssociationRegistered();
        assocStatus_->setText(registered ? Tr("settings.registered") : Tr("settings.notRegistered"));
#if defined(Q_OS_MACOS)
        assocRegisterBtn_->setEnabled(false);
        assocUnregisterBtn_->setEnabled(false);
        assocDefaultsBtn_->setEnabled(true);
#else
        assocRegisterBtn_->setEnabled(!registered);
        assocUnregisterBtn_->setEnabled(registered);
        assocDefaultsBtn_->setEnabled(registered);
#endif
    }

    void FillShortcutList() {
        if (shortcutList_->topLevelItemCount() == 0) {
            for (size_t i = 0; i < kShortcutCount; ++i) {
                auto* item = new QTreeWidgetItem(shortcutList_);
                item->setText(0, ShortcutLabel(static_cast<ShortcutAction>(i)));
            }
        }
        for (int row = 0; row < static_cast<int>(kShortcutCount); ++row) {
            ShowShortcutRow(row);
        }
    }

    void ShowShortcutRow(int row) {
        QTreeWidgetItem* item = shortcutList_->topLevelItem(row);
        if (!item) {
            return;
        }
        const KeyChord chord = working_.shortcuts[static_cast<size_t>(row)];
        item->setText(1, chord == kNoKey ? Tr("settings.noKey") : KeyChordName(chord));
    }

    int SelectedShortcutRow() const {
        QTreeWidgetItem* item = shortcutList_->currentItem();
        return item ? shortcutList_->indexOfTopLevelItem(item) : -1;
    }

    void UpdateShortcutButtons() {
        const int row = SelectedShortcutRow();
        shortcutChangeBtn_->setEnabled(row >= 0);
        shortcutClearBtn_->setEnabled(row >= 0 && working_.shortcuts[static_cast<size_t>(row)] != kNoKey);
    }

    void StartCapture(int row) {
        if (capturing_) {
            return;
        }
        capturing_ = true;
        capturingRow_ = row;
        if (QTreeWidgetItem* item = shortcutList_->topLevelItem(row)) {
            item->setText(1, Tr("settings.pressKey"));
        }
        shortcutStatus_->setText(Tr("settings.pressNewKey"));
        shortcutList_->setFocus();
        qApp->installEventFilter(this);
    }

    void StopCapture(bool restoreRowText) {
        if (!capturing_) {
            return;
        }
        qApp->removeEventFilter(this);
        const int row = capturingRow_;
        capturing_ = false;
        capturingRow_ = -1;
        if (restoreRowText && row >= 0) {
            ShowShortcutRow(row);
            shortcutStatus_->setText(Tr("settings.shortcutHint"));
        }
    }

    void AssignCapturedChord(KeyChord chord) {
        const int row = capturingRow_;
        StopCapture(false);
        if (row < 0) {
            return;
        }

        QString status = Tr("settings.shortcutHint");
        const size_t index = static_cast<size_t>(row);
        const std::optional<ShortcutAction> taken = FindShortcut(working_.shortcuts, chord);
        if (taken && static_cast<size_t>(*taken) != index) {
            working_.shortcuts[static_cast<size_t>(*taken)] = kNoKey;
            ShowShortcutRow(static_cast<int>(*taken));
            status = Tr("settings.keyMoved").arg(KeyChordName(chord), ShortcutLabel(*taken));
        }
        working_.shortcuts[index] = chord;
        ShowShortcutRow(row);
        shortcutStatus_->setText(status);
        UpdateShortcutButtons();
        UpdateApplyButton();
    }

    void UpdateApplyButton() {
        if (applyButton_) {
            applyButton_->setEnabled(!(working_ == applied_));
        }
    }

    void Apply() {
        if (!(working_ == applied_)) {
            const bool languageChanged = working_.language != applied_.language;
            apply_(working_);
            applied_ = working_;
            if (languageChanged) {
                QMessageBox::information(this, Tr("settings.title"), Tr("settings.languageRestart"));
            }
        }
        UpdateApplyButton();
    }

    QWidget* owner_ = nullptr;
    Preferences working_;
    Preferences applied_;
    const std::function<void(const Preferences&)>& apply_;

    QTabWidget* tabs_ = nullptr;
    QComboBox* languageCombo_ = nullptr;
    QSpinBox* seekSpin_ = nullptr;
    QCheckBox* playlistFitCheck_ = nullptr;
    QCheckBox* hwdecCheck_ = nullptr;
    QCheckBox* logCheck_ = nullptr;
    QLabel* assocStatus_ = nullptr;
    QPushButton* assocRegisterBtn_ = nullptr;
    QPushButton* assocUnregisterBtn_ = nullptr;
    QPushButton* assocDefaultsBtn_ = nullptr;

    QComboBox* fontCombo_ = nullptr;
    QSpinBox* sizeSpin_ = nullptr;
    QComboBox* outlineCombo_ = nullptr;
    QSpinBox* heightSpin_ = nullptr;
    QLabel* previewLabel_ = nullptr;

    QTreeWidget* shortcutList_ = nullptr;
    QLabel* shortcutStatus_ = nullptr;
    QPushButton* shortcutChangeBtn_ = nullptr;
    QPushButton* shortcutClearBtn_ = nullptr;
    QPushButton* shortcutDefaultsBtn_ = nullptr;

    AppUpdater* updater_ = nullptr;
    ReleaseInfo latestRelease_;
    QLabel* updateStatus_ = nullptr;
    QProgressBar* updateProgress_ = nullptr;
    QPushButton* checkUpdateBtn_ = nullptr;
    QPushButton* applyUpdateBtn_ = nullptr;
    QTreeWidget* libraryList_ = nullptr;

    QPushButton* okButton_ = nullptr;
    QPushButton* cancelButton_ = nullptr;
    QPushButton* applyButton_ = nullptr;
    QProxyStyle* buttonStyle_ = nullptr;

    bool loading_ = true;
    bool capturing_ = false;
    int capturingRow_ = -1;
};

}  // namespace

void ShowSettingsDialog(QWidget* owner, const Preferences& current, const std::function<void(const Preferences&)>& apply) {
    SettingsDialog dialog(owner, current, apply);
    dialog.exec();
}
