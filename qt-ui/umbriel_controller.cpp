#include "umbriel_controller.h"
#include "focus_manager.h"

#include <QGuiApplication>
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

UmbrielController::UmbrielController(FocusManager *focus, QObject *parent)
    : QObject(parent), m_focus(focus) {
    loadSettings();
    m_lastPhaseInt = static_cast<int>(m_focus->phase());

    m_pollTimer.setInterval(900);
    connect(&m_pollTimer, &QTimer::timeout, this, &UmbrielController::pollFocusedWindow);
    m_pollTimer.start();

    m_pulseRestoreTimer.setSingleShot(true);
    connect(&m_pulseRestoreTimer, &QTimer::timeout, this, &UmbrielController::onPulseTimerExpired);

    connect(m_focus, &FocusManager::stateChanged, this, &UmbrielController::onFocusStateChanged);
    pollFocusedWindow();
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
}

void UmbrielController::setAntiDistractionEnabled(bool on) {
    m_antiDistraction = on;
    saveSettings();
    if (!on && m_inDistraction) {
        dismissDistractionAlert();
    } else {
        evaluateWindowRules(false);
    }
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
    if (!on) {
        restoreUmbrielDefaults();
    }
}

void UmbrielController::setImpactEffectEnabled(bool on) {
    m_impactEffect = on;
    saveSettings();
}

void UmbrielController::setPhaseEffectEnabled(bool on) {
    m_phaseEffect = on;
    saveSettings();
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

void UmbrielController::restoreUmbrielDefaults() {
    m_pulseRestoreTimer.stop();
    if (!m_borderOverridden) return;
    m_borderOverridden = false;
    QProcess::startDetached("umbriel", {"config", "unset", "colors.border.focused"});
    QProcess::startDetached("umbriel", {"config", "unset", "appearance.border_width"});
}

void UmbrielController::pulseBorder(const QString &hexColor, int width, int durationMs) {
    if (!m_effectsEnabled) return;
    applyUmbrielBorder(hexColor, width);
    m_pulseRestoreTimer.start(durationMs);
}

void UmbrielController::onPulseTimerExpired() {
    if (m_inDistraction && m_effectsEnabled && m_phaseEffect) {
        applyUmbrielBorder("#f28b9fff", 4);
    } else {
        restoreUmbrielDefaults();
    }
}

void UmbrielController::testEffectPulse() {
    const bool prev = m_effectsEnabled;
    m_effectsEnabled = true;
    pulseBorder("#d6b4fcff", 5, 700);
    m_effectsEnabled = prev;
    if (!prev) {
        QTimer::singleShot(750, this, &UmbrielController::restoreUmbrielDefaults);
    }
}

void UmbrielController::noteMascotSeen(uint32_t mascotId) {
    if (!m_hasPrimaryMascot) {
        m_hasPrimaryMascot = true;
        m_primaryMascotId = mascotId;
    }
}

void UmbrielController::dismissDistractionAlert() {
    m_inDistraction = false;
    m_lastAlertApp.clear();
    emit hideToastRequested(m_primaryMascotId);
    if (!m_pulseRestoreTimer.isActive()) {
        restoreUmbrielDefaults();
    }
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

        // Example: *antigravity-app	Antigravity	[tile 1900x1026+259+44]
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
    // Ignore our own Qt settings/menu window
    if (m_currentWin.appId.contains("wl-shimeji-qt", Qt::CaseInsensitive)) {
        return;
    }

    const QSize screen = primaryScreenSize();
    const bool inStudy = (m_focus->phase() == FocusManager::Phase::Study && m_focus->isRunning());
    const bool inBreak = (m_focus->phase() == FocusManager::Phase::Break && m_focus->isRunning());

    // 1. Focus-mode anti-distraction watch
    if (inStudy && m_antiDistraction && matchesKeywords(m_currentWin, m_blacklistText)) {
        const QString key = m_currentWin.appId + "|" + m_currentWin.title.left(24);
        if (!m_inDistraction || m_lastAlertApp != key) {
            m_inDistraction = true;
            m_inCodingCompanion = false;
            m_lastAlertApp = key;

            // Perch right at the top edge of the distraction window to stare at the user
            const int perchX = qBound(130, m_currentWin.rect.center().x(), screen.width() - 130);
            const int perchY = qBound(165, m_currentWin.rect.top() + 132, screen.height() - 90);
            sendShimejiCmd(QStringLiteral("PERCH_ID %1 %2 %3 Watch")
                               .arg(m_primaryMascotId)
                               .arg(perchX)
                               .arg(perchY)
                               .toUtf8());

            if (m_effectsEnabled && m_phaseEffect) {
                applyUmbrielBorder("#f28b9fff", 4);
            }

            const QString displayApp = m_currentWin.appId.isEmpty() ? m_currentWin.title : m_currentWin.appId;
            emit toastRequested(
                m_primaryMascotId,
                QStringLiteral("👀 抓到摸鱼啦！当前「%1」\n距休息还有 %2，快回去专注学习~")
                    .arg(displayApp, m_focus->formattedTime()),
                ToastKind::Warning,
                0, // persistent until user switches back or dismisses
                true,
                perchX,
                perchY - 130,
                screen.width(),
                screen.height());
        }
        return;
    }

    // Left distraction window -> celebrate return to focus!
    if (m_inDistraction) {
        m_inDistraction = false;
        m_lastAlertApp.clear();
        if (!m_pulseRestoreTimer.isActive()) {
            restoreUmbrielDefaults();
        }
        if (inStudy) {
            const int cx = qBound(160, m_currentWin.rect.right() - 110, screen.width() - 160);
            const int cy = qBound(160, m_currentWin.rect.bottom() - 8, screen.height() - 12);
            sendShimejiCmd(QStringLiteral("PERCH_ID %1 %2 %3 Companion")
                               .arg(m_primaryMascotId)
                               .arg(cx)
                               .arg(cy)
                               .toUtf8());
            emit toastRequested(
                m_primaryMascotId,
                QStringLiteral("✨ 欢迎回到学习！继续保持专注~"),
                ToastKind::Celebration, 2800, false,
                cx, cy - 130, screen.width(), screen.height());
            if (m_effectsEnabled && m_phaseEffect) {
                pulseBorder("#a8e6b8ff", 3, 550);
            }
        } else {
            emit hideToastRequested(m_primaryMascotId);
        }
        return;
    }

    // 2. App-aware companion mode: quiet corner companion when coding/terminal
    if (m_appAware && !inBreak && windowChanged) {
        const bool isCoding = matchesKeywords(m_currentWin, m_codingAppsText);
        if (isCoding) {
            if (!m_inCodingCompanion &&
                (!m_codingCompanionCooldown.isValid() || m_codingCompanionCooldown.elapsed() > 12000)) {
                m_inCodingCompanion = true;
                m_codingCompanionCooldown.start();

                const int cornerX = qBound(120, m_currentWin.rect.right() - 95, screen.width() - 100);
                const int cornerY = qBound(180, m_currentWin.rect.bottom() - 6, screen.height() - 10);
                sendShimejiCmd(QStringLiteral("PERCH_ID %1 %2 %3 Companion")
                                   .arg(m_primaryMascotId)
                                   .arg(cornerX)
                                   .arg(cornerY)
                                   .toUtf8());

                if (!m_codingToastCooldown.isValid() || m_codingToastCooldown.elapsed() > 90000) {
                    m_codingToastCooldown.start();
                    emit toastRequested(
                        m_primaryMascotId,
                        QStringLiteral("💻 写代码辛苦啦，我在角落安静陪你~"),
                        ToastKind::Info, 2800, false,
                        cornerX, cornerY - 130, screen.width(), screen.height());
                }
            }
        } else if (m_inCodingCompanion) {
            m_inCodingCompanion = false;
            sendShimejiCmd("BEHAVIOR Wander");
        }
    }
}

void UmbrielController::onFocusStateChanged() {
    const int curPhase = static_cast<int>(m_focus->phase());
    if (curPhase == m_lastPhaseInt) return;
    m_lastPhaseInt = curPhase;

    const QSize screen = primaryScreenSize();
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
            ToastKind::Celebration, 4200, false,
            screen.width() - 220, screen.height() - 160, screen.width(), screen.height());
    } else {
        if (m_inDistraction) {
            dismissDistractionAlert();
        }
        m_inCodingCompanion = false;
        sendShimejiCmd("BEHAVIOR Wander");
        restoreUmbrielDefaults();
    }
}

void UmbrielController::onMascotImpact(uint32_t mascotId, const QString &surface, double speed,
                                       int x, int topY, int screenW, int screenH) {
    noteMascotSeen(mascotId);
    if (m_effectsEnabled && m_impactEffect) {
        const QString color = (speed > 26.0) ? QStringLiteral("#f28b9fff") : QStringLiteral("#d6b4fcff");
        const int width = (speed > 24.0) ? 5 : 4;
        pulseBorder(color, width, 280);
    }

    if ((!m_inDistraction || mascotId != m_primaryMascotId) && speed > 17.0) {
        const QString msg = (surface == "floor")
                                ? QStringLiteral("💫 哎哟！摔了一跤~")
                                : QStringLiteral("💫 咚！撞到边缘好晕~");
        emit toastRequested(mascotId, msg, ToastKind::Impact, 1500, false, x, topY, screenW, screenH);
    }
}
