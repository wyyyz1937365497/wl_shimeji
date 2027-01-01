#pragma once

#include <QElapsedTimer>
#include <QList>
#include <QMap>
#include <QObject>
#include <QProcess>
#include <QRect>
#include <QString>
#include <QTimer>

class FocusManager;
class MediaController;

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
        Impact,
        StickyNote,
        Prank
    };
    Q_ENUM(ToastKind)

    explicit UmbrielController(FocusManager *focus, MediaController *media, QObject *parent = nullptr);
    ~UmbrielController() override;

    bool antiDistractionEnabled() const { return m_antiDistraction; }
    QString blacklistText() const { return m_blacklistText; }
    bool appAwareEnabled() const { return m_appAware; }
    QString codingAppsText() const { return m_codingAppsText; }
    bool effectsEnabled() const { return m_effectsEnabled; }
    bool impactEffectEnabled() const { return m_impactEffect; }
    bool phaseEffectEnabled() const { return m_phaseEffect; }

    bool spotlightEnabled() const { return m_spotlightEnabled; }
    double spotlightDim() const { return m_spotlightDim; }
    bool smartDodgeEnabled() const { return m_smartDodge; }
    bool splitPrankEnabled() const { return m_splitPrank; }
    bool mediaDanceEnabled() const { return m_mediaDance; }

    void setAntiDistractionEnabled(bool on);
    void setBlacklistText(const QString &csv);
    void setAppAwareEnabled(bool on);
    void setCodingAppsText(const QString &csv);
    void setEffectsEnabled(bool on);
    void setImpactEffectEnabled(bool on);
    void setPhaseEffectEnabled(bool on);

    void setSpotlightEnabled(bool on);
    void setSpotlightDim(double dim);
    void setSmartDodgeEnabled(bool on);
    void setSplitPrankEnabled(bool on);
    void setMediaDanceEnabled(bool on);

    // Sticky notes keyed by app_id
    QMap<QString, QString> stickyNotes() const { return m_stickyNotes; }
    QString noteForApp(const QString &appId) const { return m_stickyNotes.value(appId.toLower()); }
    void setNoteForApp(const QString &appId, const QString &text);

    const ActiveWindowInfo &currentWindow() const { return m_currentWin; }
    bool hasVerticalSeam() const { return m_hasVerticalSeam; }

public slots:
    void noteMascotSeen(uint32_t mascotId, const QString &outputName = {}, int outX = 0, int outY = 0);
    void onMascotImpact(uint32_t mascotId, const QString &surface, double speed,
                        const QString &outputName, int outX, int outY,
                        int x, int topY, int screenW, int screenH);
    void onMascotDodged(uint32_t mascotId, const QString &outputName, int outX, int outY,
                        int x, int topY, int screenW, int screenH);
    void testEffectPulse();
    void dismissDistractionAlert();
    void kickFocusedToScratchpad();
    void pushSplitLine();
    void restoreSplitLine();
    void climbTilingSeam();
    void screenshotWindow();
    void screenshotRegion();
    void restoreUmbrielDefaults();
    void showPrimaryToast(const QString &text, ToastKind kind = ToastKind::Info, int durationMs = 4000);
    void nudgeAtGlobalPoint(int globalX, int globalY, const QString &toastText,
                            const QString &outputName, int outX, int outY,
                            int localX, int localY, int screenW, int screenH);

signals:
    void toastRequested(uint32_t mascotId, const QString &text, ToastKind kind, int durationMs,
                        bool showPauseBtn, bool showKickBtn, bool showRestoreSplitBtn,
                        const QString &outputName, int outX, int outY,
                        int anchorX, int topY, int screenW, int screenH);
    void hideToastRequested(uint32_t mascotId);
    void hideAllToastsRequested();
    void activeWindowChanged(const ActiveWindowInfo &win);
    void stickyNotesChanged();

private slots:
    void pollFocusedWindow();
    void pollTiledWindows();
    void onFocusStateChanged();
    void onMediaPlayingChanged(bool playing);
    void onPulseTimerExpired();
    void pollHardwareStatus();

private:
    void loadSettings();
    void saveSettings();
    void evaluateWindowRules(bool windowChanged);
    void updateSpotlightDim();
    bool matchesKeywords(const ActiveWindowInfo &win, const QString &csv) const;
    void sendShimejiCmd(const QByteArray &cmd);
    void applyUmbrielBorder(const QString &hexColor, int width);
    void pulseBorder(const QString &hexColor, int width, int durationMs);

    FocusManager *m_focus;
    MediaController *m_media;
    QTimer m_pollTimer;
    QTimer m_tilesTimer;
    QTimer m_pulseRestoreTimer;
    QTimer m_hwTimer;
    QProcess *m_pollProc = nullptr;
    QProcess *m_tilesProc = nullptr;

    ActiveWindowInfo m_currentWin;
    QList<QRect> m_tiledRects;
    bool m_hasVerticalSeam = false;
    int m_seamGlobalX = 0;
    int m_seamGlobalTop = 0;
    int m_seamGlobalBottom = 0;

    bool m_hasPrimaryMascot = false;
    uint32_t m_primaryMascotId = 0;
    QString m_primaryOutput;
    int m_primaryOutX = 0;
    int m_primaryOutY = 0;
    bool m_inDistraction = false;
    bool m_inCodingCompanion = false;
    bool m_borderOverridden = false;
    bool m_dimOverridden = false;
    bool m_splitPushed = false;
    QString m_lastAlertApp;
    QString m_lastNoteApp;
    int m_lastPhaseInt = 0;

    QElapsedTimer m_codingCompanionCooldown;
    QElapsedTimer m_codingToastCooldown;
    QElapsedTimer m_splitPrankCooldown;
    QElapsedTimer m_hotTempCooldown;
    QElapsedTimer m_lowBatCooldown;
    int m_lastAcOnline = -1;
    QString m_cpuThermalPath;

    // Persisted settings
    bool m_antiDistraction = true;
    QString m_blacklistText;
    bool m_appAware = true;
    QString m_codingAppsText;
    bool m_effectsEnabled = true;
    bool m_impactEffect = true;
    bool m_phaseEffect = true;

    bool m_spotlightEnabled = true;
    double m_spotlightDim = 0.28;
    bool m_smartDodge = true;
    bool m_splitPrank = true;
    bool m_mediaDance = true;

    QMap<QString, QString> m_stickyNotes;
};
