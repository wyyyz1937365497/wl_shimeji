#pragma once

#include <QObject>
#include <QString>
#include <QTimer>

class FocusManager : public QObject {
    Q_OBJECT
public:
    enum class Phase {
        Idle,
        Study,
        Break
    };
    Q_ENUM(Phase)

    enum class PillCorner {
        TopRight = 0,
        TopLeft = 1,
        BottomRight = 2,
        BottomLeft = 3
    };
    Q_ENUM(PillCorner)

    explicit FocusManager(QObject *parent = nullptr);

    Phase phase() const { return m_phase; }
    bool isRunning() const { return m_running; }
    bool isActive() const { return m_phase != Phase::Idle; }
    int remainingSeconds() const { return m_remainingSec; }
    int totalPhaseSeconds() const { return m_totalPhaseSec; }
    int completedCycles() const { return m_completedCycles; }

    int studyMinutes() const { return m_studyMinutes; }
    int breakMinutes() const { return m_breakMinutes; }
    bool autoLoop() const { return m_autoLoop; }
    bool notifyEnabled() const { return m_notifyEnabled; }
    PillCorner pillCorner() const { return m_pillCorner; }

    void setStudyMinutes(int minutes);
    void setBreakMinutes(int minutes);
    void setAutoLoop(bool enabled);
    void setNotifyEnabled(bool enabled);
    void setPillCorner(PillCorner corner);

    QString formattedTime() const;
    QString phaseTitle() const;
    double progress() const;

public slots:
    void startStudy();
    void startBreak();
    void togglePause();
    void skipPhase();
    void stop();

signals:
    void stateChanged();
    void settingsChanged();

private slots:
    void onTick();

private:
    void loadSettings();
    void saveSettings();
    void saveRuntimeState();
    void restoreRuntimeState();
    void sendNotification(const QString &title, const QString &body);

    QTimer m_timer;
    Phase m_phase = Phase::Idle;
    bool m_running = false;
    int m_remainingSec = 50 * 60;
    int m_totalPhaseSec = 50 * 60;
    int m_completedCycles = 0;
    int m_ticksSinceSave = 0;

    int m_studyMinutes = 50;
    int m_breakMinutes = 10;
    bool m_autoLoop = true;
    bool m_notifyEnabled = true;
    PillCorner m_pillCorner = PillCorner::TopRight;
};
