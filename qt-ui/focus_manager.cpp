#include "focus_manager.h"

#include <QApplication>
#include <QCoreApplication>
#include <QDateTime>
#include <QProcess>
#include <QSettings>

FocusManager::FocusManager(QObject *parent) : QObject(parent) {
    loadSettings();
    m_remainingSec = m_studyMinutes * 60;
    m_totalPhaseSec = m_studyMinutes * 60;

    m_timer.setInterval(1000);
    connect(&m_timer, &QTimer::timeout, this, &FocusManager::onTick);
    if (auto *app = QCoreApplication::instance()) {
        connect(app, &QCoreApplication::aboutToQuit, this, [this]() {
            saveRuntimeState();
        });
    }
    restoreRuntimeState();
}

void FocusManager::loadSettings() {
    QSettings s("wl_shimeji", "wl_shimeji_qt");
    m_studyMinutes = qBound(1, s.value("focus/study_minutes", 50).toInt(), 180);
    m_breakMinutes = qBound(1, s.value("focus/break_minutes", 10).toInt(), 60);
    m_autoLoop = s.value("focus/auto_loop", true).toBool();
    m_notifyEnabled = s.value("focus/notify", true).toBool();
    m_pillCorner = static_cast<PillCorner>(
        qBound(0, s.value("focus/pill_corner", 0).toInt(), 3));
}

void FocusManager::saveSettings() {
    QSettings s("wl_shimeji", "wl_shimeji_qt");
    s.setValue("focus/study_minutes", m_studyMinutes);
    s.setValue("focus/break_minutes", m_breakMinutes);
    s.setValue("focus/auto_loop", m_autoLoop);
    s.setValue("focus/notify", m_notifyEnabled);
    s.setValue("focus/pill_corner", static_cast<int>(m_pillCorner));
}

void FocusManager::saveRuntimeState() {
    QSettings s("wl_shimeji", "wl_shimeji_qt");
    s.setValue("focus/active_phase", static_cast<int>(m_phase));
    s.setValue("focus/active_running", m_running);
    s.setValue("focus/active_remaining_sec", m_remainingSec);
    s.setValue("focus/active_total_sec", m_totalPhaseSec);
    s.setValue("focus/active_cycles", m_completedCycles);
    s.setValue("focus/active_saved_epoch", QDateTime::currentSecsSinceEpoch());
    s.sync();
}

void FocusManager::restoreRuntimeState() {
    QSettings s("wl_shimeji", "wl_shimeji_qt");
    const int phaseInt = s.value("focus/active_phase", 0).toInt();
    if (phaseInt != static_cast<int>(Phase::Study) &&
        phaseInt != static_cast<int>(Phase::Break)) {
        return;
    }

    const bool wasRunning = s.value("focus/active_running", false).toBool();
    const int savedRem = s.value("focus/active_remaining_sec", 0).toInt();
    const int savedTotal = s.value("focus/active_total_sec", m_studyMinutes * 60).toInt();
    const int savedCycles = qMax(0, s.value("focus/active_cycles", 0).toInt());
    const qint64 savedEpoch = s.value("focus/active_saved_epoch", 0).toLongLong();
    const qint64 now = QDateTime::currentSecsSinceEpoch();
    const qint64 elapsed = (savedEpoch > 0 && now >= savedEpoch) ? (now - savedEpoch) : 0;

    if (wasRunning) {
        const qint64 rem = static_cast<qint64>(savedRem) - elapsed;
        if (rem <= 0) {
            m_phase = Phase::Idle;
            m_running = false;
            saveRuntimeState();
            return;
        }
        m_phase = static_cast<Phase>(phaseInt);
        m_totalPhaseSec = qMax(static_cast<int>(rem), savedTotal);
        m_remainingSec = static_cast<int>(rem);
        m_completedCycles = savedCycles;
        m_running = true;
        m_timer.start();
    } else {
        // Restore paused state if saved within the last 12 hours
        if (savedRem <= 0 || elapsed > 12 * 3600) {
            m_phase = Phase::Idle;
            m_running = false;
            saveRuntimeState();
            return;
        }
        m_phase = static_cast<Phase>(phaseInt);
        m_totalPhaseSec = qMax(savedRem, savedTotal);
        m_remainingSec = savedRem;
        m_completedCycles = savedCycles;
        m_running = false;
    }
}

void FocusManager::setStudyMinutes(int minutes) {
    m_studyMinutes = qBound(1, minutes, 180);
    if (m_phase == Phase::Idle) {
        m_remainingSec = m_studyMinutes * 60;
        m_totalPhaseSec = m_studyMinutes * 60;
    }
    saveSettings();
    emit settingsChanged();
    emit stateChanged();
}

void FocusManager::setBreakMinutes(int minutes) {
    m_breakMinutes = qBound(1, minutes, 60);
    saveSettings();
    emit settingsChanged();
    emit stateChanged();
}

void FocusManager::setAutoLoop(bool enabled) {
    m_autoLoop = enabled;
    saveSettings();
    emit settingsChanged();
}

void FocusManager::setNotifyEnabled(bool enabled) {
    m_notifyEnabled = enabled;
    saveSettings();
    emit settingsChanged();
}

void FocusManager::setPillCorner(PillCorner corner) {
    m_pillCorner = corner;
    saveSettings();
    emit settingsChanged();
}

QString FocusManager::formattedTime() const {
    const int mins = m_remainingSec / 60;
    const int secs = m_remainingSec % 60;
    return QStringLiteral("%1:%2")
        .arg(mins, 2, 10, QLatin1Char('0'))
        .arg(secs, 2, 10, QLatin1Char('0'));
}

QString FocusManager::phaseTitle() const {
    switch (m_phase) {
    case Phase::Study:
        return m_running ? QStringLiteral("专注学习") : QStringLiteral("学习已暂停");
    case Phase::Break:
        return m_running ? QStringLiteral("休息放松") : QStringLiteral("休息已暂停");
    case Phase::Idle:
    default:
        return QStringLiteral("未开启专注");
    }
}

double FocusManager::progress() const {
    if (m_totalPhaseSec <= 0) return 0.0;
    return 1.0 - (static_cast<double>(m_remainingSec) / static_cast<double>(m_totalPhaseSec));
}

void FocusManager::startStudy() {
    m_phase = Phase::Study;
    m_totalPhaseSec = m_studyMinutes * 60;
    m_remainingSec = m_totalPhaseSec;
    m_running = true;
    m_ticksSinceSave = 0;
    m_timer.start();
    saveRuntimeState();
    sendNotification(
        QStringLiteral("专注模式已开始"),
        QStringLiteral("开始 %1 分钟学习，加油！").arg(m_studyMinutes));
    emit stateChanged();
}

void FocusManager::startBreak() {
    m_phase = Phase::Break;
    m_totalPhaseSec = m_breakMinutes * 60;
    m_remainingSec = m_totalPhaseSec;
    m_running = true;
    m_ticksSinceSave = 0;
    m_timer.start();
    saveRuntimeState();
    sendNotification(
        QStringLiteral("进入休息时间"),
        QStringLiteral("已完成一轮学习！起来活动 %1 分钟吧~").arg(m_breakMinutes));
    emit stateChanged();
}

void FocusManager::togglePause() {
    if (m_phase == Phase::Idle) {
        startStudy();
        return;
    }
    m_running = !m_running;
    if (m_running) {
        m_timer.start();
    } else {
        m_timer.stop();
    }
    saveRuntimeState();
    emit stateChanged();
}

void FocusManager::skipPhase() {
    if (m_phase == Phase::Study) {
        m_completedCycles++;
        startBreak();
    } else if (m_phase == Phase::Break) {
        startStudy();
    } else {
        startStudy();
    }
}

void FocusManager::stop() {
    m_timer.stop();
    m_phase = Phase::Idle;
    m_running = false;
    m_totalPhaseSec = m_studyMinutes * 60;
    m_remainingSec = m_totalPhaseSec;
    saveRuntimeState();
    emit stateChanged();
}

void FocusManager::onTick() {
    if (!m_running || m_phase == Phase::Idle) return;

    if (m_remainingSec > 0) {
        m_remainingSec--;
        if (++m_ticksSinceSave >= 15) {
            m_ticksSinceSave = 0;
            saveRuntimeState();
        }
        emit stateChanged();
        return;
    }

    if (m_phase == Phase::Study) {
        m_completedCycles++;
        startBreak();
    } else if (m_phase == Phase::Break) {
        if (m_autoLoop) {
            startStudy();
        } else {
            sendNotification(
                QStringLiteral("休息结束"),
                QStringLiteral("本次 50/10 专注循环已完成！"));
            stop();
        }
    }
}

void FocusManager::sendNotification(const QString &title, const QString &body) {
    QApplication::beep();
    if (!m_notifyEnabled) return;
    QProcess::startDetached("notify-send", {"-a", "wl_shimeji", "-t", "5000", title, body});
}
