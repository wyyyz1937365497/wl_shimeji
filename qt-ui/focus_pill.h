#pragma once

#include <QLabel>
#include <QMutex>
#include <QPoint>
#include <QPointF>
#include <QProgressBar>
#include <QPushButton>
#include <QScreen>
#include <QWidget>
#include <atomic>
#include <cstdint>

class FocusManager;
struct wl_registry;
struct zwp_relative_pointer_manager_v1;
struct zwp_relative_pointer_v1;

class FocusPillWidget : public QWidget {
    Q_OBJECT
public:
    explicit FocusPillWidget(FocusManager *focus, QWidget *parent = nullptr);
    ~FocusPillWidget() override;

signals:
    void openSettingsRequested();

protected:
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;

private slots:
    void refresh();
    void onSettingsChanged();
    void applyTheme();

private:
    QScreen *currentTargetScreen() const;
    void migrateToScreen(QScreen *nextScr, int newLocalX, int newLocalY);
    void applyCornerDefault();
    void applyLayerPosition(bool initialSetup);
    void ensureRelativePointer();
    void destroyRelativePointer();
    void applyPendingRelativeDrag();
    bool tryCrossMonitor(int rawX, int rawY);
    void loadCustomPos();
    void saveCustomPos();

    static void handleRegistryGlobal(void *data, wl_registry *reg, uint32_t name,
                                     const char *interface, uint32_t version);
    static void handleRegistryGlobalRemove(void *data, wl_registry *reg, uint32_t name);
    static void handleRelativeMotion(void *data, zwp_relative_pointer_v1 *rp,
                                     uint32_t utimeHi, uint32_t utimeLo,
                                     int32_t dx, int32_t dy,
                                     int32_t dxUnaccel, int32_t dyUnaccel);

    FocusManager *m_focus;
    QLabel *m_phaseLabel = nullptr;
    QLabel *m_timeLabel = nullptr;
    QProgressBar *m_bar = nullptr;
    QPushButton *m_pauseBtn = nullptr;

    QString m_screenName;
    bool m_hasCustomPos = false;
    int m_posX = 20;
    int m_posY = 56;

    bool m_dragging = false;
    QPointF m_dragStartLocal;
    int m_dragOriginX = 20;
    int m_dragOriginY = 56;
    QMutex m_dragMutex;
    double m_dragAccumX = 0.0;
    double m_dragAccumY = 0.0;
    std::atomic<bool> m_dragUpdateQueued{false};

    wl_registry *m_registry = nullptr;
    zwp_relative_pointer_manager_v1 *m_relMgr = nullptr;
    zwp_relative_pointer_v1 *m_relPointer = nullptr;
    bool m_relInitAttempted = false;
};
