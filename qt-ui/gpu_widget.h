#pragma once

#include <QElapsedTimer>
#include <QMutex>
#include <QPointF>
#include <QRectF>
#include <QScreen>
#include <QTimer>
#include <QWidget>
#include <atomic>
#include <cstdint>

class FocusManager;
class GpuMonitor;
struct wl_registry;
struct zwp_relative_pointer_manager_v1;
struct zwp_relative_pointer_v1;

// Floating desktop telemetry companion block (can be instantiated as GPU or CPU block):
// - Displays live Beszel metrics with switchable sparkline area chart / dynamic bar chart.
// - Draggable & throwable across monitors via Wayland LayerShell + relative pointer.
// - Physically collides with PixelCat AND with its peer block (bounces/slides with spring tilt),
//   and occasionally invites PixelCat over to playfully shove it!
class GpuWidget : public QWidget {
    Q_OBJECT
public:
    enum class BlockKind {
        Gpu = 0,
        Cpu = 1
    };

    enum class ChartMode {
        Sparkline = 0,
        BarChart = 1
    };

    explicit GpuWidget(GpuMonitor *gpu, FocusManager *focus,
                       BlockKind kind = BlockKind::Gpu, QWidget *parent = nullptr);
    ~GpuWidget() override;

    BlockKind kind() const { return m_kind; }
    void setPeerBlock(GpuWidget *peer) { m_peer = peer; }
    QRectF cardScreenRect() const;
    QScreen *targetScreen() const { return currentTargetScreen(); }
    void receivePeerImpulse(double vx, double vy, double angularVel);
    void resetPosition();

public slots:
    void onMascotMove(uint32_t mascotId, const QString &outputName, int outX, int outY,
                      int x, int topY, int screenW, int screenH, bool dragging);
    void triggerPlayfulMascotNudge();

signals:
    void openSettingsRequested();
    void mascotBumpToastRequested(uint32_t mascotId, const QString &text,
                                  const QString &outputName, int outX, int outY,
                                  int anchorX, int topY, int screenW, int screenH);
    void mascotNudgeRequested(int globalX, int globalY, const QString &toastText,
                              const QString &outputName, int outX, int outY,
                              int localX, int localY, int screenW, int screenH);

protected:
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void contextMenuEvent(QContextMenuEvent *event) override;

private slots:
    void onStatsOrConfigChanged();
    void onThemeChanged();
    void stepPhysics();
    void onAutoNudgeTimeout();

private:
    QString settingsPrefix() const;
    QScreen *currentTargetScreen() const;
    void migrateToScreen(QScreen *nextScr, int newLocalX, int newLocalY);
    void applyDefaultCorner();
    void applyLayerPosition(bool initialSetup);
    void ensureRelativePointer();
    void destroyRelativePointer();
    void applyPendingRelativeDrag();
    bool tryCrossMonitor(int rawX, int rawY);
    void loadPos();
    void savePos();
    void applyImpulse(double vx, double vy, double angularVel);
    void resolvePeerCollision();
    void scheduleNextAutoNudge();

    static void handleRegistryGlobal(void *data, wl_registry *reg, uint32_t name,
                                     const char *interface, uint32_t version);
    static void handleRegistryGlobalRemove(void *data, wl_registry *reg, uint32_t name);
    static void handleRelativeMotion(void *data, zwp_relative_pointer_v1 *rp,
                                     uint32_t utimeHi, uint32_t utimeLo,
                                     int32_t dx, int32_t dy,
                                     int32_t dxUnaccel, int32_t dyUnaccel);

    GpuMonitor *m_gpu = nullptr;
    FocusManager *m_focus = nullptr;
    BlockKind m_kind = BlockKind::Gpu;
    GpuWidget *m_peer = nullptr;

    ChartMode m_chartMode = ChartMode::Sparkline;
    QString m_screenName;
    bool m_hasCustomPos = false;
    double m_posX = 24.0;
    double m_posY = 120.0;

    // 2D sliding + spring-tilt physics
    double m_velX = 0.0;
    double m_velY = 0.0;
    double m_tiltDeg = 0.0;
    double m_tiltVel = 0.0;
    double m_glowFlash = 0.0;
    QTimer m_physicsTimer;
    QTimer m_autoNudgeTimer;

    // Collision cooldowns
    QElapsedTimer m_bumpCooldown;
    QElapsedTimer m_peerBumpCooldown;
    QElapsedTimer m_toastCooldown;
    QElapsedTimer m_clickTimer;
    double m_dragDistance = 0.0;
    double m_lastDragDx = 0.0;
    double m_lastDragDy = 0.0;

    // Wayland relative pointer dragging
    bool m_dragging = false;
    QPointF m_dragStartLocal;
    int m_dragOriginX = 24;
    int m_dragOriginY = 120;
    QMutex m_dragMutex;
    double m_dragAccumX = 0.0;
    double m_dragAccumY = 0.0;
    std::atomic<bool> m_dragUpdateQueued{false};

    wl_registry *m_registry = nullptr;
    zwp_relative_pointer_manager_v1 *m_relMgr = nullptr;
    zwp_relative_pointer_v1 *m_relPointer = nullptr;
    bool m_relInitAttempted = false;
};
