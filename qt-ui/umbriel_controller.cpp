#include "umbriel_controller.h"
#include "focus_manager.h"
#include "media_controller.h"
#include "theme.h"

#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QScreen>
#include <QSettings>

#include <cstring>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

namespace {

QString cmdSocketPath() {
    QByteArray rt = qgetenv("XDG_RUNTIME_DIR");
    QString dir = rt.isEmpty() ? QStringLiteral("/tmp") : QString::fromUtf8(rt);
    return dir + "/wl-shimeji-cmd.sock";
}

QSize primaryScreenSize() {
    if (auto *s = QGuiApplication::primaryScreen()) {
        return s->geometry().size();
    }
    return {1920, 1080};
}

} // namespace

UmbrielController::UmbrielController(FocusManager *focus, MediaController *media, QObject *parent)
    : QObject(parent), m_focus(focus), m_media(media) {
    loadSettings();
    m_lastPhaseInt = static_cast<int>(m_focus->phase());

    m_pollTimer.setInterval(900);
    connect(&m_pollTimer, &QTimer::timeout, this, &UmbrielController::pollFocusedWindow);
    m_pollTimer.start();

    m_tilesTimer.setInterval(2200);
    connect(&m_tilesTimer, &QTimer::timeout, this, &UmbrielController::pollTiledWindows);
    m_tilesTimer.start();

    m_pulseRestoreTimer.setSingleShot(true);
    connect(&m_pulseRestoreTimer, &QTimer::timeout, this, &UmbrielController::onPulseTimerExpired);

    m_hwTimer.setInterval(15000);
    connect(&m_hwTimer, &QTimer::timeout, this, &UmbrielController::pollHardwareStatus);
    m_hwTimer.start();

    connect(m_focus, &FocusManager::stateChanged, this, &UmbrielController::onFocusStateChanged);
    if (m_media) {
        connect(m_media, &MediaController::playingStateChanged,
                this, &UmbrielController::onMediaPlayingChanged);
    }

    sendShimejiCmd(m_smartDodge ? "DODGE 1" : "DODGE 0");
    pollFocusedWindow();
    pollTiledWindows();
}

UmbrielController::~UmbrielController() {
    restoreUmbrielDefaults();
}

void UmbrielController::loadSettings() {
    QSettings s("wl_shimeji", "wl_shimeji_qt");
    m_antiDistraction = s.value("window/anti_distraction", true).toBool();
    m_blacklistText = s.value(
        "window/blacklist",
        QStringLiteral("wechat, bilibili, 哔哩哔哩, steam, youtube, douyin, 抖音, qq, discord, game"))
                          .toString();
    m_appAware = s.value("window/app_aware", true).toBool();
    m_codingAppsText = s.value(
        "window/coding_apps",
        QStringLiteral("antigravity, kitty, code, cursor, neovim, nvim, alacritty, wezterm, foot, zed, idea, clion, pycharm"))
                           .toString();
    m_effectsEnabled = s.value("window/effects_enabled", true).toBool();
    m_impactEffect = s.value("window/impact_effect", true).toBool();
    m_phaseEffect = s.value("window/phase_effect", true).toBool();

    m_spotlightEnabled = s.value("window/spotlight_enabled", true).toBool();
    m_spotlightDim = qBound(0.05, s.value("window/spotlight_dim", 0.28).toDouble(), 0.70);
    m_smartDodge = s.value("window/smart_dodge", true).toBool();
    m_splitPrank = s.value("window/split_prank", true).toBool();
    m_mediaDance = s.value("window/media_dance", true).toBool();

    m_stickyNotes.clear();
    s.beginGroup("sticky_notes");
    for (const QString &k : s.childKeys()) {
        const QString v = s.value(k).toString().trimmed();
        if (!v.isEmpty()) {
            m_stickyNotes.insert(k.toLower(), v);
        }
    }
    s.endGroup();
}

void UmbrielController::saveSettings() {
    QSettings s("wl_shimeji", "wl_shimeji_qt");
    s.setValue("window/anti_distraction", m_antiDistraction);
    s.setValue("window/blacklist", m_blacklistText);
    s.setValue("window/app_aware", m_appAware);
    s.setValue("window/coding_apps", m_codingAppsText);
    s.setValue("window/effects_enabled", m_effectsEnabled);
    s.setValue("window/impact_effect", m_impactEffect);
    s.setValue("window/phase_effect", m_phaseEffect);

    s.setValue("window/spotlight_enabled", m_spotlightEnabled);
    s.setValue("window/spotlight_dim", m_spotlightDim);
    s.setValue("window/smart_dodge", m_smartDodge);
    s.setValue("window/split_prank", m_splitPrank);
    s.setValue("window/media_dance", m_mediaDance);
}

void UmbrielController::setNoteForApp(const QString &appId, const QString &text) {
    const QString key = appId.trimmed().toLower();
    if (key.isEmpty()) return;

    QSettings s("wl_shimeji", "wl_shimeji_qt");
    s.beginGroup("sticky_notes");
    const QString trimmed = text.trimmed();
    if (trimmed.isEmpty()) {
        m_stickyNotes.remove(key);
        s.remove(key);
        if (m_lastNoteApp == key) {
            m_lastNoteApp.clear();
            emit hideToastRequested(m_primaryMascotId);
        }
    } else {
        m_stickyNotes.insert(key, trimmed);
        s.setValue(key, trimmed);
        if (m_currentWin.valid && m_currentWin.appId.toLower() == key && !m_inDistraction) {
            QScreen *scr = NoctaliaTheme::resolveScreen({}, 0, 0, m_currentWin.rect.center().x(), m_currentWin.rect.center().y());
            const QRect sg = scr ? scr->geometry() : QRect(0, 0, 1920, 1080);
            m_lastNoteApp = key;
            emit toastRequested(
                m_primaryMascotId,
                QStringLiteral("📌 [%1]\n%2").arg(m_currentWin.appId, trimmed),
                ToastKind::StickyNote, 0, false, false, false,
                scr ? scr->name() : QString(), sg.x(), sg.y(),
                qBound(160, m_currentWin.rect.right() - sg.x() - 120, sg.width() - 160),
                qBound(120, m_currentWin.rect.bottom() - sg.y() - 140, sg.height() - 140),
                sg.width(), sg.height());
        }
    }
    s.endGroup();
    emit stickyNotesChanged();
}

void UmbrielController::setAntiDistractionEnabled(bool on) {
    m_antiDistraction = on;
    saveSettings();
    if (!on && m_inDistraction) dismissDistractionAlert();
    else evaluateWindowRules(false);
}

void UmbrielController::setBlacklistText(const QString &csv) {
    m_blacklistText = csv;
    saveSettings();
    evaluateWindowRules(false);
}

void UmbrielController::setAppAwareEnabled(bool on) {
    m_appAware = on;
    saveSettings();
    if (!on) m_inCodingCompanion = false;
}

void UmbrielController::setCodingAppsText(const QString &csv) {
    m_codingAppsText = csv;
    saveSettings();
}

void UmbrielController::setEffectsEnabled(bool on) {
    m_effectsEnabled = on;
    saveSettings();
    if (!on) restoreUmbrielDefaults();
}

void UmbrielController::setImpactEffectEnabled(bool on) {
    m_impactEffect = on;
    saveSettings();
}

void UmbrielController::setPhaseEffectEnabled(bool on) {
    m_phaseEffect = on;
    saveSettings();
}

void UmbrielController::setSpotlightEnabled(bool on) {
    m_spotlightEnabled = on;
    saveSettings();
    updateSpotlightDim();
}

void UmbrielController::setSpotlightDim(double dim) {
    m_spotlightDim = qBound(0.05, dim, 0.70);
    saveSettings();
    updateSpotlightDim();
}

void UmbrielController::setSmartDodgeEnabled(bool on) {
    m_smartDodge = on;
    saveSettings();
    sendShimejiCmd(m_smartDodge ? "DODGE 1" : "DODGE 0");
}

void UmbrielController::setSplitPrankEnabled(bool on) {
    m_splitPrank = on;
    saveSettings();
}

void UmbrielController::setMediaDanceEnabled(bool on) {
    m_mediaDance = on;
    saveSettings();
    if (on && m_media && m_media->isPlaying()) {
        onMediaPlayingChanged(true);
    }
}

void UmbrielController::sendShimejiCmd(const QByteArray &cmd) {
    const QByteArray path = cmdSocketPath().toUtf8();
    int fd = socket(AF_UNIX, SOCK_DGRAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    if (fd < 0) return;

    sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    std::strncpy(addr.sun_path, path.constData(), sizeof(addr.sun_path) - 1);
    (void)sendto(fd, cmd.constData(), cmd.size(), MSG_DONTWAIT,
                 reinterpret_cast<sockaddr *>(&addr), sizeof(addr));
    close(fd);
}

void UmbrielController::applyUmbrielBorder(const QString &hexColor, int width) {
    if (!m_effectsEnabled) return;
    m_borderOverridden = true;
    const QString tomlColor = QStringLiteral("\"%1\"").arg(hexColor);
    QProcess::startDetached("umbriel", {"config", "set", "colors.border.focused", tomlColor});
    QProcess::startDetached("umbriel", {"config", "set", "appearance.border_width", QString::number(width)});
}

void UmbrielController::updateSpotlightDim() {
    const bool shouldDim = m_spotlightEnabled &&
                           m_focus->phase() == FocusManager::Phase::Study &&
                           m_focus->isRunning();
    if (shouldDim) {
        m_dimOverridden = true;
        QProcess::startDetached("umbriel", {"config", "set", "animation.dim_unfocused.dim",
                                            QString::number(m_spotlightDim, 'f', 2)});
    } else if (m_dimOverridden) {
        m_dimOverridden = false;
        QProcess::startDetached("umbriel", {"config", "unset", "animation.dim_unfocused.dim"});
    }
}

void UmbrielController::restoreUmbrielDefaults() {
    m_pulseRestoreTimer.stop();
    if (m_borderOverridden) {
        m_borderOverridden = false;
        QProcess::startDetached("umbriel", {"config", "unset", "colors.border.focused"});
        QProcess::startDetached("umbriel", {"config", "unset", "appearance.border_width"});
    }
    if (m_dimOverridden) {
        m_dimOverridden = false;
        QProcess::startDetached("umbriel", {"config", "unset", "animation.dim_unfocused.dim"});
    }
}

void UmbrielController::pulseBorder(const QString &hexColor, int width, int durationMs) {
    if (!m_effectsEnabled) return;
    applyUmbrielBorder(hexColor, width);
    m_pulseRestoreTimer.start(durationMs);
}

void UmbrielController::onPulseTimerExpired() {
    if (m_inDistraction && m_effectsEnabled && m_phaseEffect) {
        applyUmbrielBorder("#f28b9fff", 4);
    } else if (m_borderOverridden) {
        m_borderOverridden = false;
        QProcess::startDetached("umbriel", {"config", "unset", "colors.border.focused"});
        QProcess::startDetached("umbriel", {"config", "unset", "appearance.border_width"});
    }
}

void UmbrielController::testEffectPulse() {
    const bool prev = m_effectsEnabled;
    m_effectsEnabled = true;
    pulseBorder("#d6b4fcff", 5, 700);
    m_effectsEnabled = prev;
    if (!prev) {
        QTimer::singleShot(750, this, [this]() {
            if (m_borderOverridden) {
                m_borderOverridden = false;
                QProcess::startDetached("umbriel", {"config", "unset", "colors.border.focused"});
                QProcess::startDetached("umbriel", {"config", "unset", "appearance.border_width"});
            }
        });
    }
}

void UmbrielController::noteMascotSeen(uint32_t mascotId, const QString &outputName, int outX, int outY) {
    if (!m_hasPrimaryMascot) {
        m_hasPrimaryMascot = true;
        m_primaryMascotId = mascotId;
        sendShimejiCmd(m_smartDodge ? "DODGE 1" : "DODGE 0");
    }
    if (mascotId == m_primaryMascotId && !outputName.isEmpty()) {
        m_primaryOutput = outputName;
        m_primaryOutX = outX;
        m_primaryOutY = outY;
    }
}

void UmbrielController::dismissDistractionAlert() {
    m_inDistraction = false;
    m_lastAlertApp.clear();
    emit hideToastRequested(m_primaryMascotId);
    if (!m_pulseRestoreTimer.isActive() && m_borderOverridden) {
        m_borderOverridden = false;
        QProcess::startDetached("umbriel", {"config", "unset", "colors.border.focused"});
        QProcess::startDetached("umbriel", {"config", "unset", "appearance.border_width"});
    }
}

void UmbrielController::kickFocusedToScratchpad() {
    sendShimejiCmd("BEHAVIOR Kick");
    pulseBorder("#f28b9fff", 4, 320);
    QProcess::startDetached("umbriel", {"msg", "window-move-to-scratchpad"});

    QScreen *scr = NoctaliaTheme::resolveScreen(m_primaryOutput, m_primaryOutX, m_primaryOutY);
    const QRect sg = scr ? scr->geometry() : QRect(0, 0, 1920, 1080);
    m_inDistraction = false;
    m_lastAlertApp.clear();
    emit toastRequested(
        m_primaryMascotId,
        QStringLiteral("🥾 嘿咻！已把窗口踢进 Umbriel 暂存区啦~"),
        ToastKind::Celebration, 2600, false, false, false,
        scr ? scr->name() : m_primaryOutput, sg.x(), sg.y(),
        sg.width() / 2, 160, sg.width(), sg.height());
}

void UmbrielController::pushSplitLine() {
    QScreen *scr = m_hasVerticalSeam
                       ? NoctaliaTheme::resolveScreen({}, 0, 0, m_seamGlobalX, (m_seamGlobalTop + m_seamGlobalBottom) / 2)
                       : NoctaliaTheme::resolveScreen(m_primaryOutput, m_primaryOutX, m_primaryOutY);
    const QRect sg = scr ? scr->geometry() : QRect(0, 0, 1920, 1080);
    const double extent = m_splitPushed ? 0.44 : 0.58;
    m_splitPushed = !m_splitPushed;

    if (m_hasVerticalSeam) {
        const int gy = (m_seamGlobalTop + m_seamGlobalBottom) / 2;
        sendShimejiCmd(QStringLiteral("PERCH_GLOBAL %1 %2 %3 PushSplit")
                           .arg(m_primaryMascotId)
                           .arg(m_seamGlobalX)
                           .arg(gy)
                           .toUtf8());
    } else {
        sendShimejiCmd("BEHAVIOR PushSplit");
    }

    QProcess::startDetached("umbriel", {"msg", "window-set-primary-extent",
                                        QString::number(extent, 'f', 2)});
    pulseBorder("#d6b4fcff", 4, 380);
    emit toastRequested(
        m_primaryMascotId,
        QStringLiteral("😼 嘿咻！我把分屏线推歪一点点~"),
        ToastKind::Prank, 6500, false, false, true,
        scr ? scr->name() : m_primaryOutput, sg.x(), sg.y(),
        sg.width() / 2, sg.height() / 2 - 80, sg.width(), sg.height());
}

void UmbrielController::restoreSplitLine() {
    m_splitPushed = false;
    QProcess::startDetached("umbriel", {"msg", "window-set-primary-extent", "0.50"});
    sendShimejiCmd("BEHAVIOR Stand");
    QScreen *scr = NoctaliaTheme::resolveScreen(m_primaryOutput, m_primaryOutX, m_primaryOutY);
    const QRect sg = scr ? scr->geometry() : QRect(0, 0, 1920, 1080);
    emit toastRequested(
        m_primaryMascotId,
        QStringLiteral("✓ 分屏比例已还原为 50/50~"),
        ToastKind::Info, 1800, false, false, false,
        scr ? scr->name() : m_primaryOutput, sg.x(), sg.y(),
        sg.width() / 2, sg.height() / 2 - 80, sg.width(), sg.height());
}

void UmbrielController::climbTilingSeam() {
    QScreen *scr = m_hasVerticalSeam
                       ? NoctaliaTheme::resolveScreen({}, 0, 0, m_seamGlobalX, (m_seamGlobalTop + m_seamGlobalBottom) / 2)
                       : NoctaliaTheme::resolveScreen(m_primaryOutput, m_primaryOutX, m_primaryOutY);
    const QRect sg = scr ? scr->geometry() : QRect(0, 0, 1920, 1080);
    if (m_hasVerticalSeam) {
        const int gy = m_seamGlobalTop + qMax(140, (m_seamGlobalBottom - m_seamGlobalTop) / 3);
        sendShimejiCmd(QStringLiteral("PERCH_GLOBAL %1 %2 %3 SeamClimb")
                           .arg(m_primaryMascotId)
                           .arg(m_seamGlobalX)
                           .arg(gy)
                           .toUtf8());
        emit toastRequested(
            m_primaryMascotId,
            QStringLiteral("🧱 顺着平铺分屏缝爬上来偷看你~"),
            ToastKind::Info, 2600, false, false, false,
            scr ? scr->name() : m_primaryOutput, sg.x(), sg.y(),
            m_seamGlobalX - sg.x(), gy - sg.y() - 130, sg.width(), sg.height());
    } else {
        sendShimejiCmd("BEHAVIOR SeamClimb");
        emit toastRequested(
            m_primaryMascotId,
            QStringLiteral("🧱 当前只有一个平铺窗，先原地探个头~"),
            ToastKind::Info, 2400, false, false, false,
            scr ? scr->name() : m_primaryOutput, sg.x(), sg.y(),
            sg.width() / 2, 220, sg.width(), sg.height());
    }
}

void UmbrielController::screenshotWindow() {
    QTimer::singleShot(180, this, []() {
        QProcess::startDetached("umbriel", {"msg", "screenshot-window"});
    });
}

void UmbrielController::screenshotRegion() {
    QTimer::singleShot(180, this, []() {
        QProcess::startDetached("umbriel", {"msg", "screenshot-region"});
    });
}

void UmbrielController::pollTiledWindows() {
    if (m_tilesProc) return;
    m_tilesProc = new QProcess(this);
    connect(m_tilesProc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
            this, [this](int exitCode, QProcess::ExitStatus) {
        const QString out = QString::fromUtf8(m_tilesProc->readAllStandardOutput());
        m_tilesProc->deleteLater();
        m_tilesProc = nullptr;

        if (exitCode != 0 || out.isEmpty()) return;

        static const QRegularExpression re(
            R"(^\*?\s*([^\t]+)\t(.*?)\t\[(tile|float)\s+(\d+)x(\d+)\+(-?\d+)\+(-?\d+)\]\s*$)");
        QList<QRect> rects;
        for (const QString &line : out.split('\n', Qt::SkipEmptyParts)) {
            const auto m = re.match(line);
            if (!m.hasMatch()) continue;
            QRect r(m.captured(6).toInt(), m.captured(7).toInt(),
                    m.captured(4).toInt(), m.captured(5).toInt());
            if (!rects.contains(r)) {
                rects.append(r);
            }
            if (rects.size() >= 16) break;
        }
        m_tiledRects = rects;

        // Detect side-by-side vertical seam between tiled windows
        m_hasVerticalSeam = false;
        for (int i = 0; i < rects.size() && !m_hasVerticalSeam; ++i) {
            for (int j = i + 1; j < rects.size(); ++j) {
                const QRect &a = rects[i];
                const QRect &b = rects[j];
                const int overlapTop = qMax(a.top(), b.top());
                const int overlapBot = qMin(a.bottom(), b.bottom());
                if (overlapBot - overlapTop < 200) continue;

                const int gapAB = b.left() - a.right();
                const int gapBA = a.left() - b.right();
                if (gapAB >= -4 && gapAB <= 32) {
                    m_hasVerticalSeam = true;
                    m_seamGlobalX = (a.right() + b.left()) / 2;
                    m_seamGlobalTop = overlapTop;
                    m_seamGlobalBottom = overlapBot;
                    break;
                } else if (gapBA >= -4 && gapBA <= 32) {
                    m_hasVerticalSeam = true;
                    m_seamGlobalX = (b.right() + a.left()) / 2;
                    m_seamGlobalTop = overlapTop;
                    m_seamGlobalBottom = overlapBot;
                    break;
                }
            }
        }

        // Send tiled rects to wl_shimeji for lower-split shelf landing/bounce
        QString cmd = QStringLiteral("TILES %1").arg(rects.size());
        for (const QRect &r : rects) {
            cmd += QStringLiteral(" %1 %2 %3 %4").arg(r.x()).arg(r.y()).arg(r.width()).arg(r.height());
        }
        sendShimejiCmd(cmd.toUtf8());

        // Occasional playful split-push prank when idle/break (never during Study)
        const bool inStudy = (m_focus->phase() == FocusManager::Phase::Study && m_focus->isRunning());
        if (m_splitPrank && m_hasVerticalSeam && !inStudy && !m_inDistraction) {
            if (!m_splitPrankCooldown.isValid()) {
                m_splitPrankCooldown.start();
            } else if (m_splitPrankCooldown.elapsed() > 300000) { // every ~5 min chance
                m_splitPrankCooldown.restart();
                if (QRandomGenerator::global()->bounded(100) < 25) {
                    pushSplitLine();
                }
            }
        }
    });
    m_tilesProc->start("umbriel", {"windows"});
}

void UmbrielController::pollFocusedWindow() {
    if (m_pollProc) return;

    m_pollProc = new QProcess(this);
    connect(m_pollProc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
            this, [this](int exitCode, QProcess::ExitStatus) {
        const QString out = QString::fromUtf8(m_pollProc->readAllStandardOutput()).trimmed();
        m_pollProc->deleteLater();
        m_pollProc = nullptr;

        if (exitCode != 0 || out.isEmpty()) return;

        static const QRegularExpression re(
            R"(^\*?\s*([^\t]+)\t(.*?)\t\[(tile|float)\s+(\d+)x(\d+)\+(-?\d+)\+(-?\d+)\]\s*$)");
        const auto m = re.match(out.section('\n', 0, 0));
        if (!m.hasMatch()) return;

        ActiveWindowInfo next;
        next.valid = true;
        next.appId = m.captured(1).trimmed();
        next.title = m.captured(2).trimmed();
        next.floating = (m.captured(3) == "float");
        next.rect = QRect(m.captured(6).toInt(), m.captured(7).toInt(),
                          m.captured(4).toInt(), m.captured(5).toInt());

        const bool changed = (!m_currentWin.valid ||
                              m_currentWin.appId != next.appId ||
                              m_currentWin.title != next.title ||
                              m_currentWin.rect != next.rect);
        const bool rectChanged = (!m_currentWin.valid || m_currentWin.rect != next.rect);
        m_currentWin = next;

        if (rectChanged) {
            const QByteArray cmd = QStringLiteral("ACTIVE_WINDOW 1 %1 %2 %3 %4")
                                       .arg(next.rect.x())
                                       .arg(next.rect.y())
                                       .arg(next.rect.width())
                                       .arg(next.rect.height())
                                       .toUtf8();
            sendShimejiCmd(cmd);
        }

        if (changed) {
            emit activeWindowChanged(m_currentWin);
        }
        evaluateWindowRules(changed);
    });

    m_pollProc->start("umbriel", {"focused-window"});
}

bool UmbrielController::matchesKeywords(const ActiveWindowInfo &win, const QString &csv) const {
    if (!win.valid) return false;
    const QString haystack = (win.appId + " " + win.title).toLower();
    const QStringList parts = csv.split(',', Qt::SkipEmptyParts);
    for (const QString &raw : parts) {
        const QString kw = raw.trimmed().toLower();
        if (!kw.isEmpty() && haystack.contains(kw)) {
            return true;
        }
    }
    return false;
}

void UmbrielController::evaluateWindowRules(bool windowChanged) {
    if (!m_currentWin.valid) return;
    if (m_currentWin.appId.contains("wl-shimeji-qt", Qt::CaseInsensitive)) {
        return;
    }

    QScreen *winScr = NoctaliaTheme::resolveScreen({}, 0, 0, m_currentWin.rect.center().x(), m_currentWin.rect.center().y());
    const QRect winSG = winScr ? winScr->geometry() : QRect(0, 0, 1920, 1080);
    const QString winOut = winScr ? winScr->name() : m_primaryOutput;
    const bool inStudy = (m_focus->phase() == FocusManager::Phase::Study && m_focus->isRunning());
    const bool inBreak = (m_focus->phase() == FocusManager::Phase::Break && m_focus->isRunning());

    // 1. Focus-mode anti-distraction watch
    if (inStudy && m_antiDistraction && matchesKeywords(m_currentWin, m_blacklistText)) {
        const QString key = m_currentWin.appId + "|" + m_currentWin.title.left(24);
        if (!m_inDistraction || m_lastAlertApp != key) {
            m_inDistraction = true;
            m_inCodingCompanion = false;
            m_lastAlertApp = key;
            m_lastNoteApp.clear();

            const int perchGX = m_currentWin.rect.center().x();
            const int perchGY = m_currentWin.rect.top() + 132;
            sendShimejiCmd(QStringLiteral("PERCH_GLOBAL %1 %2 %3 Watch")
                               .arg(m_primaryMascotId)
                               .arg(perchGX)
                               .arg(perchGY)
                               .toUtf8());

            if (m_effectsEnabled && m_phaseEffect) {
                applyUmbrielBorder("#f28b9fff", 4);
            }

            const QString displayApp = m_currentWin.appId.isEmpty() ? m_currentWin.title : m_currentWin.appId;
            emit toastRequested(
                m_primaryMascotId,
                QStringLiteral("👀 抓到摸鱼啦！当前「%1」\n距休息还有 %2，快回去专注学习~")
                    .arg(displayApp, m_focus->formattedTime()),
                ToastKind::Warning, 0, true, true, false,
                winOut, winSG.x(), winSG.y(),
                perchGX - winSG.x(), perchGY - winSG.y() - 130, winSG.width(), winSG.height());
        }
        return;
    }

    // Left distraction window -> celebrate return!
    if (m_inDistraction) {
        m_inDistraction = false;
        m_lastAlertApp.clear();
        if (!m_pulseRestoreTimer.isActive() && m_borderOverridden) {
            m_borderOverridden = false;
            QProcess::startDetached("umbriel", {"config", "unset", "colors.border.focused"});
            QProcess::startDetached("umbriel", {"config", "unset", "appearance.border_width"});
        }
        if (inStudy) {
            const int cgx = m_currentWin.rect.right() - 105;
            const int cgy = m_currentWin.rect.bottom() - 8;
            sendShimejiCmd(QStringLiteral("PERCH_GLOBAL %1 %2 %3 Companion")
                               .arg(m_primaryMascotId).arg(cgx).arg(cgy).toUtf8());
            emit toastRequested(
                m_primaryMascotId,
                QStringLiteral("✨ 欢迎回到学习！继续保持专注~"),
                ToastKind::Celebration, 2800, false, false, false,
                winOut, winSG.x(), winSG.y(),
                cgx - winSG.x(), cgy - winSG.y() - 130, winSG.width(), winSG.height());
            if (m_effectsEnabled && m_phaseEffect) {
                pulseBorder("#a8e6b8ff", 3, 550);
            }
        } else {
            emit hideToastRequested(m_primaryMascotId);
        }
        return;
    }

    // 2. Window-bound sticky note display
    if (windowChanged) {
        const QString appKey = m_currentWin.appId.toLower();
        const QString note = m_stickyNotes.value(appKey);
        if (!note.isEmpty()) {
            if (m_lastNoteApp != appKey) {
                m_lastNoteApp = appKey;
                emit toastRequested(
                    m_primaryMascotId,
                    QStringLiteral("📌 [%1]\n%2").arg(m_currentWin.appId, note),
                    ToastKind::StickyNote, 0, false, false, false,
                    winOut, winSG.x(), winSG.y(),
                    winSG.width() - 200, winSG.height() - 180, winSG.width(), winSG.height());
            }
        } else if (!m_lastNoteApp.isEmpty()) {
            m_lastNoteApp.clear();
            emit hideToastRequested(m_primaryMascotId);
        }
    }

    // 3. App-aware companion mode: quiet corner companion when coding/terminal
    if (m_appAware && !inBreak && windowChanged) {
        const bool isCoding = matchesKeywords(m_currentWin, m_codingAppsText);
        if (isCoding) {
            if (!m_inCodingCompanion &&
                (!m_codingCompanionCooldown.isValid() || m_codingCompanionCooldown.elapsed() > 12000)) {
                m_inCodingCompanion = true;
                m_codingCompanionCooldown.start();

                const int cornerGX = m_currentWin.rect.right() - 95;
                const int cornerGY = m_currentWin.rect.bottom() - 8;
                sendShimejiCmd(QStringLiteral("PERCH_GLOBAL %1 %2 %3 Companion")
                                   .arg(m_primaryMascotId).arg(cornerGX).arg(cornerGY).toUtf8());

                if (m_lastNoteApp.isEmpty() &&
                    (!m_codingToastCooldown.isValid() || m_codingToastCooldown.elapsed() > 90000)) {
                    m_codingToastCooldown.start();
                    emit toastRequested(
                        m_primaryMascotId,
                        QStringLiteral("💻 写代码辛苦啦，我在角落安静陪你~"),
                        ToastKind::Info, 2800, false, false, false,
                        winOut, winSG.x(), winSG.y(),
                        cornerGX - winSG.x(), cornerGY - winSG.y() - 130, winSG.width(), winSG.height());
                }
            }
        } else if (m_inCodingCompanion) {
            m_inCodingCompanion = false;
            if (m_mediaDance && m_media && m_media->isPlaying()) {
                sendShimejiCmd("BEHAVIOR Dance");
            } else {
                sendShimejiCmd("BEHAVIOR Wander");
            }
        }
    }
}

void UmbrielController::onFocusStateChanged() {
    updateSpotlightDim();

    const int curPhase = static_cast<int>(m_focus->phase());
    if (curPhase == m_lastPhaseInt) return;
    m_lastPhaseInt = curPhase;

    QScreen *scr = NoctaliaTheme::resolveScreen(m_primaryOutput, m_primaryOutX, m_primaryOutY);
    const QRect sg = scr ? scr->geometry() : QRect(0, 0, 1920, 1080);
    if (m_focus->phase() == FocusManager::Phase::Study) {
        if (m_effectsEnabled && m_phaseEffect) {
            pulseBorder("#d6b4fcff", 4, 700);
        }
        evaluateWindowRules(true);
    } else if (m_focus->phase() == FocusManager::Phase::Break) {
        if (m_inDistraction) {
            dismissDistractionAlert();
        }
        m_inCodingCompanion = false;
        sendShimejiCmd("BEHAVIOR BreakPlay");
        if (m_effectsEnabled && m_phaseEffect) {
            pulseBorder("#a8e6b8ff", 4, 1000);
        }
        emit toastRequested(
            m_primaryMascotId,
            QStringLiteral("☕ 休息时间到！出来撒欢啦，你也活动一下吧~"),
            ToastKind::Celebration, 4200, false, false, false,
            scr ? scr->name() : m_primaryOutput, sg.x(), sg.y(),
            sg.width() - 220, sg.height() - 160, sg.width(), sg.height());
    } else {
        if (m_inDistraction) {
            dismissDistractionAlert();
        }
        m_inCodingCompanion = false;
        sendShimejiCmd("BEHAVIOR Wander");
        restoreUmbrielDefaults();
    }
}

void UmbrielController::onMediaPlayingChanged(bool playing) {
    if (!m_mediaDance || m_inDistraction || m_inCodingCompanion) return;
    if (playing) {
        sendShimejiCmd("BEHAVIOR Dance");
        if (m_lastNoteApp.isEmpty() && m_media) {
            QScreen *scr = NoctaliaTheme::resolveScreen(m_primaryOutput, m_primaryOutX, m_primaryOutY);
            const QRect sg = scr ? scr->geometry() : QRect(0, 0, 1920, 1080);
            const QString song = m_media->summary();
            if (!song.isEmpty()) {
                emit toastRequested(
                    m_primaryMascotId,
                    QStringLiteral("🎵 跟着节拍摇摆：%1").arg(song.left(30)),
                    ToastKind::Info, 2600, false, false, false,
                    scr ? scr->name() : m_primaryOutput, sg.x(), sg.y(),
                    sg.width() - 200, sg.height() - 160, sg.width(), sg.height());
            }
        }
    } else {
        sendShimejiCmd("BEHAVIOR Wander");
    }
}

void UmbrielController::onMascotImpact(uint32_t mascotId, const QString &surface, double speed,
                                       const QString &outputName, int outX, int outY,
                                       int x, int topY, int screenW, int screenH) {
    noteMascotSeen(mascotId, outputName, outX, outY);
    if (m_effectsEnabled && m_impactEffect) {
        const QString color = (speed > 26.0) ? QStringLiteral("#f28b9fff") : QStringLiteral("#d6b4fcff");
        const int width = (speed > 24.0) ? 5 : 4;
        pulseBorder(color, width, 280);
    }

    if ((!m_inDistraction || mascotId != m_primaryMascotId) && speed > 16.0) {
        QString msg = QStringLiteral("💫 咚！撞到边缘好晕~");
        if (surface == "floor") msg = QStringLiteral("💫 哎哟！摔了一跤~");
        else if (surface == "shelf") msg = QStringLiteral("🐾 咚！弹到下层窗口顶啦~");
        emit toastRequested(mascotId, msg, ToastKind::Impact, 1500, false, false, false,
                            outputName, outX, outY, x, topY, screenW, screenH);
    }
}

void UmbrielController::onMascotDodged(uint32_t mascotId, const QString &outputName, int outX, int outY,
                                       int x, int topY, int screenW, int screenH) {
    noteMascotSeen(mascotId, outputName, outX, outY);
    if (!m_inDistraction) {
        emit toastRequested(
            mascotId,
            QStringLiteral("🐾 让让~ 不挡你点按钮！"),
            ToastKind::Info, 1500, false, false, false,
            outputName, outX, outY, x, topY, screenW, screenH);
    }
}

void UmbrielController::pollHardwareStatus() {
    auto readTrimmed = [](const QString &path) -> QString {
        QFile f(path);
        if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) return {};
        return QString::fromUtf8(f.readAll()).trimmed();
    };

    if (m_cpuThermalPath.isEmpty()) {
        QDir dir(QStringLiteral("/sys/class/thermal"));
        const QStringList zones = dir.entryList({QStringLiteral("thermal_zone*")}, QDir::Dirs);
        for (const QString &z : zones) {
            const QString type = readTrimmed(dir.filePath(z + QStringLiteral("/type")));
            if (type == QLatin1String("x86_pkg_temp") || type == QLatin1String("TCPU")) {
                m_cpuThermalPath = dir.filePath(z + QStringLiteral("/temp"));
                if (type == QLatin1String("x86_pkg_temp")) break;
            }
        }
    }

    bool okAc = false;
    const int acOnline = readTrimmed(QStringLiteral("/sys/class/power_supply/AC/online")).toInt(&okAc);
    bool okBat = false;
    const int batCap = readTrimmed(QStringLiteral("/sys/class/power_supply/BAT0/capacity")).toInt(&okBat);
    bool okTemp = false;
    const int tempMilliC = m_cpuThermalPath.isEmpty() ? 0 : readTrimmed(m_cpuThermalPath).toInt(&okTemp);
    const int tempC = okTemp ? (tempMilliC / 1000) : 0;

    if (!m_hasPrimaryMascot || m_inDistraction) {
        if (okAc) m_lastAcOnline = acOnline;
        return;
    }

    QScreen *scr = NoctaliaTheme::resolveScreen(m_primaryOutput, m_primaryOutX, m_primaryOutY);
    const QRect sg = scr ? scr->geometry() : QRect(0, 0, 1920, 1080);
    const QString outName = scr ? scr->name() : m_primaryOutput;

    if (okAc && m_lastAcOnline == 0 && acOnline == 1) {
        if (m_effectsEnabled && m_phaseEffect) {
            pulseBorder("#a8e6b8ff", 3, 600);
        }
        emit toastRequested(
            m_primaryMascotId,
            QStringLiteral("⚡ 接上电源啦，满血复活！"),
            ToastKind::Celebration, 3200, false, false, false,
            outName, sg.x(), sg.y(),
            sg.width() - 210, sg.height() - 160, sg.width(), sg.height());
    }
    if (okAc) m_lastAcOnline = acOnline;

    if (okAc && acOnline == 0 && okBat && batCap > 0 && batCap <= 20) {
        if (!m_lowBatCooldown.isValid() || m_lowBatCooldown.elapsed() > 15 * 60 * 1000) {
            m_lowBatCooldown.start();
            emit toastRequested(
                m_primaryMascotId,
                QStringLiteral("🪫 电量只剩 %1% 啦，快插电吧~").arg(batCap),
                ToastKind::Warning, 4500, false, false, false,
                outName, sg.x(), sg.y(),
                sg.width() - 210, sg.height() - 160, sg.width(), sg.height());
            return;
        }
    }

    if (okTemp && tempC >= 82) {
        if (!m_hotTempCooldown.isValid() || m_hotTempCooldown.elapsed() > 5 * 60 * 1000) {
            m_hotTempCooldown.start();
            emit toastRequested(
                m_primaryMascotId,
                QStringLiteral("🔥 CPU 有点烫 (%1°C)，歇会儿降降温~").arg(tempC),
                ToastKind::Warning, 4000, false, false, false,
                outName, sg.x(), sg.y(),
                sg.width() - 210, sg.height() - 160, sg.width(), sg.height());
        }
    }
}

void UmbrielController::showPrimaryToast(const QString &text, ToastKind kind, int durationMs) {
    if (!m_hasPrimaryMascot || m_inDistraction) return;
    QScreen *scr = NoctaliaTheme::resolveScreen(m_primaryOutput, m_primaryOutX, m_primaryOutY);
    const QRect sg = scr ? scr->geometry() : QRect(0, 0, 1920, 1080);
    const QString outName = scr ? scr->name() : m_primaryOutput;
    emit toastRequested(
        m_primaryMascotId, text, kind, durationMs, false, false, false,
        outName, sg.x(), sg.y(),
        sg.width() - 210, sg.height() - 160, sg.width(), sg.height());
}

void UmbrielController::nudgeAtGlobalPoint(int globalX, int globalY, const QString &toastText,
                                           const QString &outputName, int outX, int outY,
                                           int localX, int localY, int screenW, int screenH) {
    if (m_inDistraction) return;
    if (m_hasPrimaryMascot) {
        sendShimejiCmd(QStringLiteral("PERCH_GLOBAL %1 %2 %3 PushSplit")
                           .arg(m_primaryMascotId)
                           .arg(globalX)
                           .arg(globalY)
                           .toUtf8());
    } else {
        sendShimejiCmd("BEHAVIOR PushSplit");
    }

    if (!toastText.isEmpty()) {
        emit toastRequested(
            m_primaryMascotId, toastText, ToastKind::Prank, 3000, false, false, false,
            outputName, outX, outY, localX, localY, screenW, screenH);
    }

    QTimer::singleShot(1800, this, [this]() {
        if (!m_inDistraction && !m_inCodingCompanion) {
            sendShimejiCmd("BEHAVIOR Wander");
        }
    });
}
