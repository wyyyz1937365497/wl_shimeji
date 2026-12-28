#pragma once

#include <QElapsedTimer>
#include <QObject>
#include <QProcess>
#include <QRect>
#include <QString>
#include <QTimer>

class FocusManager;

struct ActiveWindowInfo {
    bool valid = false;
    QString appId;
    QString title;
    bool floating = false;
    QRect rect;
};

class UmbrielController : public QObject {
    Q_OBJECT
public:
    enum class ToastKind {
        Info,
        Warning,
        Celebration,
        Impact
    };
    Q_ENUM(ToastKind)

    explicit UmbrielController(FocusManager *focus, QObject *parent = nullptr);
    ~UmbrielController() override;

    bool antiDistractionEnabled() const { return m_antiDistraction; }
    QString blacklistText() const { return m_blacklistText; }
    bool appAwareEnabled() const { return m_appAware; }
    QString codingAppsText() const { return m_codingAppsText; }
    bool effectsEnabled() const { return m_effectsEnabled; }
    bool impactEffectEnabled() const { return m_impactEffect; }
    bool phaseEffectEnabled() const { return m_phaseEffect; }

    void setAntiDistractionEnabled(bool on);
    void setBlacklistText(const QString &csv);
    void setAppAwareEnabled(bool on);
    void setCodingAppsText(const QString &csv);
    void setEffectsEnabled(bool on);
    void setImpactEffectEnabled(bool on);
    void setPhaseEffectEnabled(bool on);

    const ActiveWindowInfo &currentWindow() const { return m_currentWin; }

public slots:
    void noteMascotSeen(uint32_t mascotId);
    void onMascotImpact(uint32_t mascotId, const QString &surface, double speed,
                        int x, int topY, int screenW, int screenH);
    void testEffectPulse();
    void dismissDistractionAlert();
    void restoreUmbrielDefaults();

signals:
    void toastRequested(uint32_t mascotId, const QString &text, ToastKind kind, int durationMs,
                        bool showPauseBtn, int anchorX, int topY, int screenW, int screenH);
    void hideToastRequested(uint32_t mascotId);
    void hideAllToastsRequested();
    void activeWindowChanged(const ActiveWindowInfo &win);

private slots:
    void pollFocusedWindow();
    void onFocusStateChanged();
    void onPulseTimerExpired();

private:
    void loadSettings();
    void saveSettings();
    void evaluateWindowRules(bool windowChanged);
    bool matchesKeywords(const ActiveWindowInfo &win, const QString &csv) const;
    void sendShimejiCmd(const QByteArray &cmd);
    void applyUmbrielBorder(const QString &hexColor, int width);
    void pulseBorder(const QString &hexColor, int width, int durationMs);

    FocusManager *m_focus;
    QTimer m_pollTimer;
    QTimer m_pulseRestoreTimer;
    QProcess *m_pollProc = nullptr;

    ActiveWindowInfo m_currentWin;
    bool m_hasPrimaryMascot = false;
    uint32_t m_primaryMascotId = 0;
    bool m_inDistraction = false;
    bool m_inCodingCompanion = false;
    bool m_borderOverridden = false;
    QString m_lastAlertApp;
    int m_lastPhaseInt = 0;

    QElapsedTimer m_codingCompanionCooldown;
    QElapsedTimer m_codingToastCooldown;

    // Persisted user settings
    bool m_antiDistraction = true;
    QString m_blacklistText;
    bool m_appAware = true;
    QString m_codingAppsText;
    bool m_effectsEnabled = true;
    bool m_impactEffect = true;
    bool m_phaseEffect = true;
};
