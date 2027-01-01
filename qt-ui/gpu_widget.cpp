#include "gpu_widget.h"
#include "focus_manager.h"
#include "gpu_monitor.h"
#include "theme.h"

#include <LayerShellQt/Window>
#include <QtGui/qguiapplication_platform.h>
#include <QContextMenuEvent>
#include <QGuiApplication>
#include <QLinearGradient>
#include <QMenu>
#include <QMetaObject>
#include <QMouseEvent>
#include <QMutexLocker>
#include <QPainter>
#include <QPainterPath>
#include <QRandomGenerator>
#include <QScreen>
#include <QSettings>
#include <QWindow>
#include <climits>
#include <cmath>
#include <cstring>
#include <wayland-client-core.h>
#include <wayland-client-protocol.h>

#include "relative-pointer-unstable-v1-client-protocol.h"

namespace {
// Outer widget includes a 10px transparent margin so spring-tilted corners never clip
constexpr int kCanvasW = 258;
constexpr int kCanvasH = 168;
constexpr int kPad = 10;
constexpr int kCardW = kCanvasW - 2 * kPad;
constexpr int kCardH = kCanvasH - 2 * kPad;
} // namespace

GpuWidget::GpuWidget(GpuMonitor *gpu, FocusManager *focus, BlockKind kind, QWidget *parent)
    : QWidget(parent), m_gpu(gpu), m_focus(focus), m_kind(kind) {
    setWindowFlags(Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::Tool);
    setAttribute(Qt::WA_TranslucentBackground, true);
    setCursor(Qt::OpenHandCursor);
    setToolTip(m_kind == BlockKind::Gpu
                   ? QStringLiteral("工作站 GPU 监控方块 · 单击切换折线/柱状图 · 拖动可甩飞 · 右键菜单")
                   : QStringLiteral("工作站 CPU/内存 监控方块 · 单击切换折线/柱状图 · 拖动可甩飞 · 右键菜单"));
    setFixedSize(kCanvasW, kCanvasH);

    loadPos();
    ensureRelativePointer();

    m_physicsTimer.setInterval(16); // ~60 FPS
    connect(&m_physicsTimer, &QTimer::timeout, this, &GpuWidget::stepPhysics);

    // Only the GPU block runs the periodic auto-nudge scheduler (randomly nudging GPU or CPU block)
    if (m_kind == BlockKind::Gpu) {
        m_autoNudgeTimer.setSingleShot(true);
        connect(&m_autoNudgeTimer, &QTimer::timeout, this, &GpuWidget::onAutoNudgeTimeout);
        scheduleNextAutoNudge();
    }

    connect(NoctaliaTheme::watcher(), &NoctaliaTheme::ThemeWatcher::themeChanged,
            this, &GpuWidget::onThemeChanged);
    if (m_gpu) {
        connect(m_gpu, &GpuMonitor::statsChanged, this, &GpuWidget::onStatsOrConfigChanged);
        connect(m_gpu, &GpuMonitor::configChanged, this, &GpuWidget::onStatsOrConfigChanged);
    }

    onStatsOrConfigChanged();
}

GpuWidget::~GpuWidget() {
    destroyRelativePointer();
}

QString GpuWidget::settingsPrefix() const {
    return (m_kind == BlockKind::Gpu) ? QStringLiteral("gpu_widget") : QStringLiteral("cpu_widget");
}

QRectF GpuWidget::cardScreenRect() const {
    return QRectF(m_posX + kPad, m_posY + kPad, kCardW, kCardH);
}

QScreen *GpuWidget::currentTargetScreen() const {
    if (!m_screenName.isEmpty()) {
        for (QScreen *s : QGuiApplication::screens()) {
            if (s && s->name() == m_screenName) return s;
        }
    }
    if (windowHandle() && windowHandle()->screen()) {
        return windowHandle()->screen();
    }
    return QGuiApplication::primaryScreen();
}

void GpuWidget::loadPos() {
    QSettings s("wl_shimeji", "wl_shimeji_qt");
    const QString pfx = settingsPrefix();
    m_screenName = s.value(pfx + "/screen_name", QString()).toString();
    m_hasCustomPos = s.value(pfx + "/has_custom_pos", false).toBool();
    m_chartMode = (s.value(pfx + "/chart_mode", 0).toInt() == 1)
                      ? ChartMode::BarChart
                      : ChartMode::Sparkline;
    if (m_hasCustomPos) {
        m_posX = s.value(pfx + "/pos_x", 24.0).toDouble();
        m_posY = s.value(pfx + "/pos_y", 120.0).toDouble();
    }
}

void GpuWidget::savePos() {
    QSettings s("wl_shimeji", "wl_shimeji_qt");
    const QString pfx = settingsPrefix();
    s.setValue(pfx + "/screen_name", m_screenName);
    s.setValue(pfx + "/has_custom_pos", m_hasCustomPos);
    s.setValue(pfx + "/pos_x", qRound(m_posX));
    s.setValue(pfx + "/pos_y", qRound(m_posY));
    s.setValue(pfx + "/chart_mode", static_cast<int>(m_chartMode));
}

void GpuWidget::applyDefaultCorner() {
    // If this is the CPU block and GPU block already has a saved screen/position,
    // spawn neatly side-by-side next to the GPU block on the same monitor!
    if (m_kind == BlockKind::Cpu) {
        QSettings s("wl_shimeji", "wl_shimeji_qt");
        if (s.value("gpu_widget/has_custom_pos", false).toBool()) {
            const QString gpuScrName = s.value("gpu_widget/screen_name", QString()).toString();
            const double gx = s.value("gpu_widget/pos_x", 0.0).toDouble();
            const double gy = s.value("gpu_widget/pos_y", 0.0).toDouble();
            if (!gpuScrName.isEmpty()) m_screenName = gpuScrName;
            QScreen *scr = currentTargetScreen();
            const QSize sg = scr ? scr->geometry().size() : QSize(1920, 1080);
            m_posX = (gx > kCanvasW + 24) ? (gx - kCanvasW - 10)
                                          : qMin(static_cast<double>(sg.width() - kCanvasW - 12), gx + kCanvasW + 10);
            m_posY = gy;
            return;
        }
    }

    QScreen *scr = currentTargetScreen();
    if (scr && m_screenName.isEmpty()) {
        m_screenName = scr->name();
    }
    const QSize sg = scr ? scr->geometry().size() : QSize(1920, 1080);
    if (m_kind == BlockKind::Gpu) {
        m_posX = qMax(16, sg.width() - kCanvasW - 32);
        m_posY = qMax(64, sg.height() - kCanvasH - 28);
    } else {
        m_posX = qMax(16, sg.width() - kCanvasW * 2 - 44);
        m_posY = qMax(64, sg.height() - kCanvasH - 28);
    }
}

void GpuWidget::resetPosition() {
    m_hasCustomPos = false;
    m_velX = 0.0;
    m_velY = 0.0;
    m_tiltDeg = 0.0;
    m_tiltVel = 0.0;
    applyDefaultCorner();
    savePos();
    if (isVisible()) {
        applyLayerPosition(false);
    }
}

void GpuWidget::applyLayerPosition(bool initialSetup) {
    QScreen *scr = currentTargetScreen();
    const QSize sg = scr ? scr->geometry().size() : QSize(1920, 1080);

    const int maxX = qMax(4, sg.width() - kCanvasW - 4);
    const int maxY = qMax(4, sg.height() - kCanvasH - 4);
    m_posX = qBound(4.0, m_posX, static_cast<double>(maxX));
    m_posY = qBound(4.0, m_posY, static_cast<double>(maxY));

    winId();
    if (QWindow *win = windowHandle()) {
        if (scr) win->setScreen(scr);
        if (auto *lw = LayerShellQt::Window::get(win)) {
            if (initialSetup) {
                lw->setWantsToBeOnActiveScreen(false);
                if (scr) lw->setScreen(scr);
                lw->setLayer(LayerShellQt::Window::LayerOverlay);
                lw->setExclusiveZone(-1);
                lw->setKeyboardInteractivity(LayerShellQt::Window::KeyboardInteractivityNone);
                lw->setActivateOnShow(false);
                lw->setScope(m_kind == BlockKind::Gpu
                                 ? QStringLiteral("wl-shimeji-gpu-widget")
                                 : QStringLiteral("wl-shimeji-cpu-widget"));
                lw->setAnchors(
                    LayerShellQt::Window::Anchors(LayerShellQt::Window::AnchorTop) |
                    LayerShellQt::Window::AnchorLeft);
            }
            lw->setMargins(QMargins(qRound(m_posX), qRound(m_posY), 0, 0));
        }
        if (!initialSetup) {
            win->requestUpdate();
            update();
        }
    }
}

void GpuWidget::onStatsOrConfigChanged() {
    const bool visibleFlag = m_gpu && ((m_kind == BlockKind::Gpu) ? m_gpu->widgetVisible() : m_gpu->cpuWidgetVisible());
    const bool shouldShow = (m_gpu && m_gpu->enabled() && visibleFlag);
    if (!shouldShow) {
        if (isVisible()) hide();
        return;
    }

    if (!isVisible()) {
        if (!m_hasCustomPos) {
            applyDefaultCorner();
        }
        applyLayerPosition(true);
        show();
    }
    update();
}

void GpuWidget::onThemeChanged() {
    update();
}

void GpuWidget::applyImpulse(double vx, double vy, double angularVel) {
    m_velX += vx;
    m_velY += vy;
    m_tiltVel += angularVel;
    m_glowFlash = 1.0;
    if (!m_physicsTimer.isActive()) {
        m_physicsTimer.start();
    }
}

void GpuWidget::receivePeerImpulse(double vx, double vy, double angularVel) {
    if (m_dragging) return;
    applyImpulse(vx, vy, angularVel);
}

void GpuWidget::resolvePeerCollision() {
    if (!m_peer || !m_peer->isVisible() || !isVisible()) return;
    if (m_peer->targetScreen() != currentTargetScreen()) return;

    const QRectF rA = cardScreenRect();
    const QRectF rB = m_peer->cardScreenRect();
    if (!rA.intersects(rB)) return;

    if (m_peerBumpCooldown.isValid() && m_peerBumpCooldown.elapsed() < 120) return;
    m_peerBumpCooldown.start();

    const QPointF cA = rA.center();
    const QPointF cB = rB.center();
    double nx = cB.x() - cA.x();
    double ny = cB.y() - cA.y();
    const double len = std::hypot(nx, ny);
    if (len < 1.0) {
        nx = (m_kind == BlockKind::Gpu) ? -1.0 : 1.0;
        ny = 0.0;
    } else {
        nx /= len;
        ny /= len;
    }

    const double speed = m_dragging ? std::hypot(m_lastDragDx, m_lastDragDy)
                                    : std::hypot(m_velX, m_velY);
    const double transfer = qBound(4.5, speed * 0.85 + 3.0, 18.0);
    m_peer->receivePeerImpulse(nx * transfer, ny * transfer, nx * 2.4);

    if (!m_dragging) {
        m_velX = -nx * qMax(2.0, speed * 0.35);
        m_velY = -ny * qMax(1.0, speed * 0.35);
        m_tiltVel += -nx * 1.6;
        m_glowFlash = 0.85;
    }
}

void GpuWidget::stepPhysics() {
    if (m_dragging) {
        m_velX = 0.0;
        m_velY = 0.0;
        m_tiltDeg *= 0.80;
        m_tiltVel = 0.0;
        m_glowFlash = qMax(0.0, m_glowFlash - 0.08);
        if (qAbs(m_tiltDeg) < 0.05 && m_glowFlash <= 0.0) {
            m_tiltDeg = 0.0;
            m_physicsTimer.stop();
        }
        update();
        return;
    }

    QScreen *scr = currentTargetScreen();
    const QSize sg = scr ? scr->geometry().size() : QSize(1920, 1080);
    const double minX = 4.0;
    const double minY = 4.0;
    const double maxX = qMax(4.0, static_cast<double>(sg.width() - kCanvasW - 4));
    const double maxY = qMax(4.0, static_cast<double>(sg.height() - kCanvasH - 4));

    const double prevX = m_posX;
    const double prevY = m_posY;

    m_posX += m_velX;
    m_posY += m_velY;
    m_velX *= 0.90;
    m_velY *= 0.90;

    // Gentle elastic bounce off screen edges
    if (m_posX <= minX) {
        m_posX = minX;
        if (m_velX < -1.0) {
            m_velX = -m_velX * 0.52;
            m_tiltVel += 1.8;
        } else {
            m_velX = 0.0;
        }
    } else if (m_posX >= maxX) {
        m_posX = maxX;
        if (m_velX > 1.0) {
            m_velX = -m_velX * 0.52;
            m_tiltVel -= 1.8;
        } else {
            m_velX = 0.0;
        }
    }

    if (m_posY <= minY) {
        m_posY = minY;
        if (m_velY < -1.0) {
            m_velY = -m_velY * 0.52;
        } else {
            m_velY = 0.0;
        }
    } else if (m_posY >= maxY) {
        m_posY = maxY;
        if (m_velY > 1.0) {
            m_velY = -m_velY * 0.52;
        } else {
            m_velY = 0.0;
        }
    }

    // Bounce off peer block if they collide
    resolvePeerCollision();

    // Damped spring tilt wobble
    m_tiltVel += -0.18 * m_tiltDeg;
    m_tiltVel *= 0.82;
    m_tiltDeg = qBound(-11.0, m_tiltDeg + m_tiltVel, 11.0);

    m_glowFlash = qMax(0.0, m_glowFlash - 0.045);

    const bool moved = (qRound(m_posX) != qRound(prevX) || qRound(m_posY) != qRound(prevY));
    if (moved) {
        m_hasCustomPos = true;
        applyLayerPosition(false);
    } else {
        update();
    }

    const bool settled = (qAbs(m_velX) < 0.15 && qAbs(m_velY) < 0.15 &&
                          qAbs(m_tiltDeg) < 0.08 && qAbs(m_tiltVel) < 0.08 &&
                          m_glowFlash <= 0.0);
    if (settled) {
        m_velX = 0.0;
        m_velY = 0.0;
        m_tiltDeg = 0.0;
        m_tiltVel = 0.0;
        m_physicsTimer.stop();
        savePos();
        update();
    }
}

void GpuWidget::onMascotMove(uint32_t mascotId, const QString &outputName, int outX, int outY,
                             int x, int topY, int screenW, int screenH, bool dragging) {
    if (!isVisible() || m_dragging || !m_gpu || !m_gpu->bumpEnabled()) return;

    QScreen *myScr = currentTargetScreen();
    QScreen *catScr = NoctaliaTheme::resolveScreen(outputName, outX, outY, x, topY);
    if (myScr && catScr && myScr != catScr) return;

    const QRectF catRect(x - 42.0, topY + 12.0, 84.0, 116.0);
    const QRectF cardRect = cardScreenRect();
    if (!catRect.intersects(cardRect)) return;

    if (m_bumpCooldown.isValid() && m_bumpCooldown.elapsed() < 950) return;
    m_bumpCooldown.start();

    const QPointF catCenter = catRect.center();
    const QPointF cardCenter = cardRect.center();
    double dx = cardCenter.x() - catCenter.x();
    double dy = cardCenter.y() - catCenter.y();
    const double len = std::hypot(dx, dy);
    if (len < 1.0) {
        dx = 1.0;
        dy = -0.25;
    } else {
        dx /= len;
        dy /= len;
    }

    const double strength = dragging ? 16.0 : 10.5;
    const double spin = (dx >= 0.0 ? 2.6 : -2.6) * (dragging ? 1.3 : 1.0);
    applyImpulse(dx * strength, dy * strength * 0.45 - 1.5, spin);

    if (!m_toastCooldown.isValid() || m_toastCooldown.elapsed() > 14000) {
        m_toastCooldown.start();
        QString line;
        if (m_kind == BlockKind::Gpu) {
            if (m_gpu->online() && m_gpu->tempC() >= 75) {
                line = QStringLiteral("🔥 哎呀好烫！%1 都 %2°C 啦，猫爪快熟了！")
                           .arg(m_gpu->gpuName().isEmpty() ? QStringLiteral("显卡") : m_gpu->gpuName())
                           .arg(m_gpu->tempC());
            } else if (m_gpu->online() && m_gpu->utilPct() >= 70) {
                line = QStringLiteral("⚡ 咚！%1 正在满血炼丹 (%2% · %3W)！")
                           .arg(m_gpu->gpuName().isEmpty() ? QStringLiteral("工作站") : m_gpu->gpuName())
                           .arg(m_gpu->utilPct())
                           .arg(qRound(m_gpu->powerW()));
            } else {
                line = QStringLiteral("🐾 咚！撞到工作站显卡方块啦~");
            }
        } else {
            if (m_gpu->online() && m_gpu->cpuTempC() >= 78) {
                line = QStringLiteral("🔥 CPU 都 %1°C 了，给它扇扇风喵~").arg(m_gpu->cpuTempC());
            } else if (m_gpu->online() && m_gpu->cpuPct() >= 70) {
                line = QStringLiteral("🧠 工作站 CPU 飙到 %1% 啦，辛苦了！").arg(m_gpu->cpuPct());
            } else {
                line = QStringLiteral("🐾 咚！推一下工作站 CPU 方块~");
            }
        }
        emit mascotBumpToastRequested(mascotId, line, outputName, outX, outY, x, topY, screenW, screenH);
    }
}

void GpuWidget::scheduleNextAutoNudge() {
    const int ms = QRandomGenerator::global()->bounded(210000, 390000);
    m_autoNudgeTimer.start(ms);
}

void GpuWidget::onAutoNudgeTimeout() {
    scheduleNextAutoNudge();
    if (!m_gpu || !m_gpu->bumpEnabled()) return;
    if (m_focus && m_focus->isActive() && m_focus->phase() == FocusManager::Phase::Study) {
        return;
    }
    // Randomly pick between GPU block and CPU block (whichever is visible)
    QList<GpuWidget *> candidates;
    if (isVisible() && !m_dragging) candidates.append(this);
    if (m_peer && m_peer->isVisible() && !m_peer->m_dragging) candidates.append(m_peer);
    if (candidates.isEmpty()) return;
    GpuWidget *target = candidates.at(QRandomGenerator::global()->bounded(candidates.size()));
    target->triggerPlayfulMascotNudge();
}

void GpuWidget::triggerPlayfulMascotNudge() {
    if (!isVisible()) return;
    QScreen *scr = currentTargetScreen();
    const QRect sg = scr ? scr->geometry() : QRect(0, 0, 1920, 1080);
    const QString outName = scr ? scr->name() : m_screenName;

    const bool fromLeft = (m_posX > 110.0) &&
                          (m_posX < sg.width() - kCanvasW - 110.0
                               ? (QRandomGenerator::global()->bounded(2) == 0)
                               : true);
    const int localCatX = fromLeft ? qMax(48, qRound(m_posX) - 24)
                                   : qMin(sg.width() - 48, qRound(m_posX) + kCanvasW + 24);
    const int localCatY = qBound(80, qRound(m_posY + kCanvasH * 0.72), sg.height() - 16);
    const int gx = sg.x() + localCatX;
    const int gy = sg.y() + localCatY;

    QString line;
    if (m_kind == BlockKind::Gpu) {
        if (m_gpu && m_gpu->online() && m_gpu->tempC() >= 75) {
            line = QStringLiteral("🔥 工作站显卡 %1°C 了，我来推推它散散热~").arg(m_gpu->tempC());
        } else if (m_gpu && m_gpu->online()) {
            line = QStringLiteral("🐾 嘿咻！推一下 %1 (%2% · %3W)~")
                       .arg(m_gpu->gpuName().isEmpty() ? QStringLiteral("GPU") : m_gpu->gpuName())
                       .arg(m_gpu->utilPct())
                       .arg(qRound(m_gpu->powerW()));
        } else {
            line = QStringLiteral("🐾 嘿咻！推一下显卡监控方块~");
        }
    } else {
        if (m_gpu && m_gpu->online()) {
            line = QStringLiteral("🐾 嘿咻！推一下 CPU 方块 (%1% · 内存 %2%)~")
                       .arg(m_gpu->cpuPct())
                       .arg(qRound(m_gpu->memPct()));
        } else {
            line = QStringLiteral("🐾 嘿咻！推一下 CPU 监控方块~");
        }
    }

    m_bumpCooldown.start();
    m_toastCooldown.start();
    emit mascotNudgeRequested(gx, gy, line, outName, sg.x(), sg.y(),
                              localCatX, qMax(60, localCatY - 96), sg.width(), sg.height());

    const double pushDir = fromLeft ? 1.0 : -1.0;
    QTimer::singleShot(260, this, [this, pushDir]() {
        if (!isVisible() || m_dragging) return;
        applyImpulse(pushDir * 13.5, -2.8, pushDir * 3.4);
    });
}

void GpuWidget::handleRegistryGlobal(void *data, wl_registry *reg, uint32_t name,
                                     const char *interface, uint32_t version) {
    auto *self = static_cast<GpuWidget *>(data);
    if (!self || !interface) return;
    if (std::strcmp(interface, zwp_relative_pointer_manager_v1_interface.name) == 0 && !self->m_relMgr) {
        const uint32_t bindVer = version < 1 ? version : 1;
        self->m_relMgr = static_cast<zwp_relative_pointer_manager_v1 *>(
            wl_registry_bind(reg, name, &zwp_relative_pointer_manager_v1_interface, bindVer));
        QMetaObject::invokeMethod(self, [self]() { self->ensureRelativePointer(); }, Qt::QueuedConnection);
    }
}

void GpuWidget::handleRegistryGlobalRemove(void *, wl_registry *, uint32_t) {}

void GpuWidget::handleRelativeMotion(void *data, zwp_relative_pointer_v1 *,
                                     uint32_t, uint32_t,
                                     int32_t dx, int32_t dy,
                                     int32_t, int32_t) {
    auto *self = static_cast<GpuWidget *>(data);
    if (!self) return;
    {
        QMutexLocker lock(&self->m_dragMutex);
        if (!self->m_dragging) return;
        const double ddx = wl_fixed_to_double(dx);
        const double ddy = wl_fixed_to_double(dy);
        self->m_dragAccumX += ddx;
        self->m_dragAccumY += ddy;
        self->m_dragDistance += std::hypot(ddx, ddy);
        self->m_lastDragDx = self->m_lastDragDx * 0.5 + ddx * 0.5;
        self->m_lastDragDy = self->m_lastDragDy * 0.5 + ddy * 0.5;
    }
    if (!self->m_dragUpdateQueued.exchange(true)) {
        QMetaObject::invokeMethod(self, &GpuWidget::applyPendingRelativeDrag, Qt::QueuedConnection);
    }
}

void GpuWidget::ensureRelativePointer() {
    if (!qGuiApp) return;
    auto *wlApp = qGuiApp->nativeInterface<QNativeInterface::QWaylandApplication>();
    if (!wlApp) return;
    wl_display *disp = wlApp->display();
    if (!disp) return;

    if (!m_registry && !m_relInitAttempted) {
        m_relInitAttempted = true;
        static const wl_registry_listener kRegListener = {
            &GpuWidget::handleRegistryGlobal,
            &GpuWidget::handleRegistryGlobalRemove
        };
        m_registry = wl_display_get_registry(disp);
        if (m_registry) {
            wl_registry_add_listener(m_registry, &kRegListener, this);
            wl_display_flush(disp);
        }
    }

    if (m_relMgr && !m_relPointer) {
        if (wl_pointer *ptr = wlApp->pointer()) {
            static const zwp_relative_pointer_v1_listener kRelListener = {
                &GpuWidget::handleRelativeMotion
            };
            m_relPointer = zwp_relative_pointer_manager_v1_get_relative_pointer(m_relMgr, ptr);
            if (m_relPointer) {
                zwp_relative_pointer_v1_add_listener(m_relPointer, &kRelListener, this);
                wl_display_flush(disp);
            }
        }
    }
}

void GpuWidget::destroyRelativePointer() {
    if (m_relPointer) {
        zwp_relative_pointer_v1_destroy(m_relPointer);
        m_relPointer = nullptr;
    }
    if (m_relMgr) {
        zwp_relative_pointer_manager_v1_destroy(m_relMgr);
        m_relMgr = nullptr;
    }
    if (m_registry) {
        wl_registry_destroy(m_registry);
        m_registry = nullptr;
    }
}

bool GpuWidget::tryCrossMonitor(int rawX, int rawY) {
    QScreen *curScr = currentTargetScreen();
    const auto screens = QGuiApplication::screens();
    if (!curScr || screens.size() <= 1) return false;

    const QRect curG = curScr->geometry();
    int probeGX = curG.x() + rawX + qRound(m_dragStartLocal.x());
    int probeGY = curG.y() + rawY + qRound(m_dragStartLocal.y());
    enum class CrossDir { None, Down, Up, Right, Left };
    CrossDir dir = CrossDir::None;
    if (rawY + kCanvasH > curG.height() + 2) {
        probeGY = curG.bottom() + 24;
        dir = CrossDir::Down;
    } else if (rawY < -2) {
        probeGY = curG.top() - 24;
        dir = CrossDir::Up;
    } else if (rawX + kCanvasW > curG.width() + 2) {
        probeGX = curG.right() + 24;
        dir = CrossDir::Right;
    } else if (rawX < -2) {
        probeGX = curG.left() - 24;
        dir = CrossDir::Left;
    }
    if (dir == CrossDir::None) return false;

    QScreen *target = nullptr;
    for (QScreen *cand : screens) {
        if (!cand || cand == curScr) continue;
        if (cand->geometry().contains(QPoint(probeGX, probeGY))) {
            target = cand;
            break;
        }
    }
    if (!target) {
        int bestDist = INT_MAX;
        for (QScreen *cand : screens) {
            if (!cand || cand == curScr) continue;
            const QRect ng = cand->geometry();
            bool matchDir = false;
            int dist = 0;
            if (dir == CrossDir::Down && ng.top() >= curG.bottom() - 8) {
                matchDir = true;
                dist = qAbs(ng.center().x() - probeGX);
            } else if (dir == CrossDir::Up && ng.bottom() <= curG.top() + 8) {
                matchDir = true;
                dist = qAbs(ng.center().x() - probeGX);
            } else if (dir == CrossDir::Right && ng.left() >= curG.right() - 8) {
                matchDir = true;
                dist = qAbs(ng.center().y() - probeGY);
            } else if (dir == CrossDir::Left && ng.right() <= curG.left() + 8) {
                matchDir = true;
                dist = qAbs(ng.center().y() - probeGY);
            }
            if (matchDir && dist < bestDist) {
                bestDist = dist;
                target = cand;
            }
        }
    }
    if (!target) return false;

    const QRect ng = target->geometry();
    int nx = (curG.x() + rawX) - ng.x();
    int ny = (curG.y() + rawY) - ng.y();
    if (dir == CrossDir::Down) ny = 48;
    else if (dir == CrossDir::Up) ny = ng.height() - kCanvasH - 24;
    else if (dir == CrossDir::Right) nx = 20;
    else if (dir == CrossDir::Left) nx = ng.width() - kCanvasW - 20;

    migrateToScreen(target, nx, ny);
    return true;
}

void GpuWidget::applyPendingRelativeDrag() {
    m_dragUpdateQueued.store(false);

    int rawX = 0;
    int rawY = 0;
    {
        QMutexLocker lock(&m_dragMutex);
        if (!m_dragging) return;
        rawX = qRound(m_dragOriginX + m_dragAccumX);
        rawY = qRound(m_dragOriginY + m_dragAccumY);
    }

    if (tryCrossMonitor(rawX, rawY)) return;

    QScreen *scr = currentTargetScreen();
    const QSize sg = scr ? scr->geometry().size() : QSize(1920, 1080);
    const int maxX = qMax(4, sg.width() - kCanvasW - 4);
    const int maxY = qMax(4, sg.height() - kCanvasH - 4);
    const int clampedX = qBound(4, rawX, maxX);
    const int clampedY = qBound(4, rawY, maxY);

    if (clampedX != rawX || clampedY != rawY) {
        QMutexLocker lock(&m_dragMutex);
        if (clampedX != rawX) m_dragAccumX = clampedX - m_dragOriginX;
        if (clampedY != rawY) m_dragAccumY = clampedY - m_dragOriginY;
    }

    if (clampedX != qRound(m_posX) || clampedY != qRound(m_posY)) {
        m_posX = clampedX;
        m_posY = clampedY;
        m_hasCustomPos = true;
        applyLayerPosition(false);
        resolvePeerCollision();
    }
}

void GpuWidget::migrateToScreen(QScreen *nextScr, int newLocalX, int newLocalY) {
    if (!nextScr) return;
    {
        QMutexLocker lock(&m_dragMutex);
        m_dragging = false;
        m_dragAccumX = 0.0;
        m_dragAccumY = 0.0;
    }
    setCursor(Qt::OpenHandCursor);

    m_screenName = nextScr->name();
    m_hasCustomPos = true;
    m_posX = newLocalX;
    m_posY = newLocalY;
    savePos();

    QTimer::singleShot(0, this, [this]() {
        const bool wasVisible = isVisible();
        if (wasVisible) hide();
        applyLayerPosition(true);
        if (wasVisible) {
            show();
            update();
        }
    });
}

void GpuWidget::mousePressEvent(QMouseEvent *event) {
    if (event->button() == Qt::LeftButton) {
        ensureRelativePointer();
        m_clickTimer.start();
        {
            QMutexLocker lock(&m_dragMutex);
            m_dragging = true;
            m_dragStartLocal = event->position();
            m_dragOriginX = qRound(m_posX);
            m_dragOriginY = qRound(m_posY);
            m_dragAccumX = 0.0;
            m_dragAccumY = 0.0;
            m_dragDistance = 0.0;
            m_lastDragDx = 0.0;
            m_lastDragDy = 0.0;
        }
        m_velX = 0.0;
        m_velY = 0.0;
        setCursor(Qt::ClosedHandCursor);
        event->accept();
        return;
    }
    QWidget::mousePressEvent(event);
}

void GpuWidget::mouseMoveEvent(QMouseEvent *event) {
    if (m_dragging && (event->buttons() & Qt::LeftButton)) {
        if (m_relPointer) {
            event->accept();
            return;
        }
        const QPointF delta = event->position() - m_dragStartLocal;
        m_dragDistance += std::hypot(delta.x(), delta.y());
        m_lastDragDx = delta.x();
        m_lastDragDy = delta.y();
        const int rawX = qRound(m_posX + delta.x());
        const int rawY = qRound(m_posY + delta.y());
        if (rawX != qRound(m_posX) || rawY != qRound(m_posY)) {
            if (tryCrossMonitor(rawX, rawY)) {
                event->accept();
                return;
            }
            m_posX = rawX;
            m_posY = rawY;
            m_hasCustomPos = true;
            applyLayerPosition(false);
            resolvePeerCollision();
        }
        event->accept();
        return;
    }
    QWidget::mouseMoveEvent(event);
}

void GpuWidget::mouseReleaseEvent(QMouseEvent *event) {
    if (event->button() == Qt::LeftButton) {
        bool wasDragging = false;
        double dist = 0.0;
        double throwX = 0.0;
        double throwY = 0.0;
        {
            QMutexLocker lock(&m_dragMutex);
            wasDragging = m_dragging;
            m_dragging = false;
            dist = m_dragDistance;
            throwX = m_lastDragDx;
            throwY = m_lastDragDy;
        }
        if (wasDragging) {
            setCursor(Qt::OpenHandCursor);
            if (dist < 6.0 && m_clickTimer.elapsed() < 280) {
                m_chartMode = (m_chartMode == ChartMode::Sparkline)
                                  ? ChartMode::BarChart
                                  : ChartMode::Sparkline;
                m_glowFlash = 0.7;
                if (!m_physicsTimer.isActive()) m_physicsTimer.start();
                savePos();
                update();
            } else {
                savePos();
                const double speed = std::hypot(throwX, throwY);
                if (speed > 2.5) {
                    applyImpulse(qBound(-22.0, throwX * 0.85, 22.0),
                                 qBound(-22.0, throwY * 0.85, 22.0),
                                 qBound(-4.0, throwX * 0.18, 4.0));
                }
            }
            event->accept();
            return;
        }
    }
    QWidget::mouseReleaseEvent(event);
}

void GpuWidget::mouseDoubleClickEvent(QMouseEvent *event) {
    if (event->button() == Qt::LeftButton) {
        const auto screens = QGuiApplication::screens();
        if (screens.size() > 1) {
            QScreen *curScr = currentTargetScreen();
            int idx = screens.indexOf(curScr);
            QScreen *nextScr = screens[(idx + 1) % screens.size()];
            const QSize ng = nextScr->geometry().size();
            const int offset = (m_kind == BlockKind::Gpu) ? 32 : (kCanvasW + 44);
            migrateToScreen(nextScr, qMax(20, ng.width() - kCanvasW - offset),
                            qMax(64, ng.height() - kCanvasH - 28));
            event->accept();
            return;
        }
        if (m_gpu) m_gpu->pollNow();
        event->accept();
        return;
    }
    QWidget::mouseDoubleClickEvent(event);
}

void GpuWidget::contextMenuEvent(QContextMenuEvent *event) {
    QMenu menu(this);
    menu.setStyleSheet(QStringLiteral(
        "QMenu { background: %1; color: %2; border: 1px solid %3; border-radius: 10px; padding: 4px; }"
        "QMenu::item { padding: 6px 14px; border-radius: 6px; font-size: 12px; }"
        "QMenu::item:selected { background: %4; color: %5; }")
                           .arg(NoctaliaTheme::Surface,
                                NoctaliaTheme::TextPrimary,
                                NoctaliaTheme::Border,
                                NoctaliaTheme::Primary,
                                NoctaliaTheme::OnPrimary));

    auto *actToggleChart = menu.addAction(
        m_chartMode == ChartMode::Sparkline
            ? QStringLiteral("📊 切换为柱状图")
            : QStringLiteral("📈 切换为折线图"));
    auto *actNudge = menu.addAction(QStringLiteral("🐾 让桌宠推一下这个方块"));
    auto *actRefresh = menu.addAction(QStringLiteral("🔄 立即刷新 Beszel"));
    menu.addSeparator();
    auto *actSettings = menu.addAction(QStringLiteral("⚙ 打开 Beszel 配置"));
    auto *actHide = menu.addAction(m_kind == BlockKind::Gpu
                                       ? QStringLiteral("隐藏 GPU 方块")
                                       : QStringLiteral("隐藏 CPU 方块"));

    QAction *picked = menu.exec(event->globalPos());
    if (picked == actToggleChart) {
        m_chartMode = (m_chartMode == ChartMode::Sparkline)
                          ? ChartMode::BarChart
                          : ChartMode::Sparkline;
        savePos();
        update();
    } else if (picked == actNudge) {
        triggerPlayfulMascotNudge();
    } else if (picked == actRefresh) {
        if (m_gpu) m_gpu->pollNow();
    } else if (picked == actSettings) {
        emit openSettingsRequested();
    } else if (picked == actHide) {
        if (m_gpu) {
            if (m_kind == BlockKind::Gpu) m_gpu->setWidgetVisible(false);
            else m_gpu->setCpuWidgetVisible(false);
        }
    }
}

void GpuWidget::paintEvent(QPaintEvent *) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setRenderHint(QPainter::TextAntialiasing, true);

    p.save();
    p.translate(width() / 2.0, height() / 2.0);
    if (qAbs(m_tiltDeg) > 0.01) {
        p.rotate(m_tiltDeg);
    }
    p.translate(-kCardW / 2.0, -kCardH / 2.0);

    const QRectF cardRect(0.5, 0.5, kCardW - 1.0, kCardH - 1.0);
    const QColor prim = NoctaliaTheme::primaryColor();
    const QColor danger = NoctaliaTheme::dangerColor();
    const QColor success = NoctaliaTheme::successColor();
    const QColor textPrim(NoctaliaTheme::TextPrimary);
    const QColor textSec(NoctaliaTheme::TextSecondary);
    const QColor surfCont(NoctaliaTheme::SurfaceContainer);

    const bool isGpu = (m_kind == BlockKind::Gpu);
    const bool online = (m_gpu && m_gpu->online());
    const int tempC = online ? (isGpu ? m_gpu->tempC() : m_gpu->cpuTempC()) : 0;
    const int loadPct = online ? (isGpu ? m_gpu->utilPct() : m_gpu->cpuPct()) : 0;
    const double powerW = online ? m_gpu->powerW() : 0.0;
    const int usedMiB = online ? m_gpu->vramUsedMiB() : 0;
    const int totalMiB = online ? m_gpu->vramTotalMiB() : 0;
    const double vramRatio = (totalMiB > 0) ? qBound(0.0, static_cast<double>(usedMiB) / totalMiB, 1.0) : 0.0;
    const double memPct = online ? m_gpu->memPct() : 0.0;
    const double memRatio = qBound(0.0, memPct / 100.0, 1.0);

    const QColor themeCol = isGpu ? prim : success;
    QColor accent = themeCol;
    if (tempC >= 82) accent = danger;
    else if (tempC >= 72) accent = QColor("#f7c873");

    if (m_glowFlash > 0.01) {
        QColor glow = accent;
        glow.setAlphaF(0.28 * m_glowFlash);
        p.setPen(QPen(glow, 5.0));
        p.setBrush(Qt::NoBrush);
        p.drawRoundedRect(cardRect.adjusted(-1, -1, 1, 1), 16, 16);
    }

    p.setBrush(NoctaliaTheme::bgColor(226));
    QColor bd = (m_glowFlash > 0.05) ? accent : NoctaliaTheme::borderColor(185);
    if (m_glowFlash > 0.05) bd.setAlpha(235);
    p.setPen(QPen(bd, m_glowFlash > 0.05 ? 1.8 : 1.3));
    p.drawRoundedRect(cardRect, 15, 15);

    // ---- Header row ----
    const qreal padX = 12.0;
    const qreal headerY = 9.5;

    QColor dotCol = online ? themeCol : (m_gpu && m_gpu->hasError() ? danger : QColor("#f7c873"));
    p.setPen(Qt::NoPen);
    p.setBrush(dotCol);
    p.drawEllipse(QPointF(padX + 4.0, headerY + 8.0), 3.6, 3.6);

    QFont titleFont = font();
    titleFont.setPointSizeF(9.0);
    titleFont.setBold(true);
    p.setFont(titleFont);
    p.setPen(textPrim);
    QString title;
    if (isGpu) {
        title = (online && !m_gpu->gpuName().isEmpty())
                    ? m_gpu->gpuName()
                    : QStringLiteral("工作站 GPU");
    } else {
        title = (online && !m_gpu->hostLabel().isEmpty())
                    ? QStringLiteral("CPU · %1").arg(m_gpu->hostLabel())
                    : QStringLiteral("工作站 CPU");
    }
    if (title.size() > 15) title = title.left(14) + QStringLiteral("…");
    p.drawText(QRectF(padX + 13.0, headerY, 134.0, 17.0), Qt::AlignVCenter | Qt::AlignLeft, title);

    QFont monoFont(QStringLiteral("monospace"));
    monoFont.setPointSizeF(9.0);
    monoFont.setBold(true);
    p.setFont(monoFont);
    p.setPen(accent);
    const QString tempStr = (online && tempC > 0)
                                ? QStringLiteral("🔥%1°C").arg(tempC)
                                : (online ? QStringLiteral("%1%").arg(loadPct)
                                          : QStringLiteral("Beszel"));
    p.drawText(QRectF(kCardW - padX - 80.0, headerY, 80.0, 17.0),
               Qt::AlignVCenter | Qt::AlignRight, tempStr);

    // ---- Center chart box ----
    const QRectF chartBox(padX, 31.0, kCardW - 2.0 * padX, 64.0);
    QColor chartBg = surfCont;
    chartBg.setAlpha(155);
    p.setPen(QPen(NoctaliaTheme::borderColor(90), 1.0));
    p.setBrush(chartBg);
    p.drawRoundedRect(chartBox, 10, 10);

    p.setPen(QPen(NoctaliaTheme::borderColor(65), 1.0, Qt::DashLine));
    const qreal midY = chartBox.top() + chartBox.height() * 0.5;
    p.drawLine(QPointF(chartBox.left() + 6, midY), QPointF(chartBox.right() - 6, midY));

    const auto &hist = m_gpu ? m_gpu->history() : QVector<GpuSample>();
    if (!online || hist.isEmpty()) {
        QFont hintFont = font();
        hintFont.setPointSizeF(7.8);
        p.setFont(hintFont);
        p.setPen(textSec);
        QString msg;
        if (!m_gpu || !m_gpu->configured()) {
            msg = QStringLiteral("右键 → 配置填写 Beszel 账号");
        } else if (m_gpu->hasError()) {
            msg = m_gpu->errorMsg();
        } else {
            msg = isGpu ? QStringLiteral("正在拉取 GPU 曲线...")
                        : QStringLiteral("正在拉取 CPU 曲线...");
        }
        p.drawText(chartBox.adjusted(8, 0, -8, 0), Qt::AlignCenter | Qt::TextWordWrap, msg);
    } else if (m_chartMode == ChartMode::Sparkline) {
        const QRectF inner = chartBox.adjusted(6, 7, -6, -6);
        const int n = hist.size();
        const int pts = qMax(n, 2);

        auto sampleAt = [&](int idx) -> const GpuSample & {
            return (n == 1) ? hist[0] : hist[idx];
        };

        QPainterPath tempPath;
        bool hasAnyTemp = false;
        for (int i = 0; i < pts; ++i) {
            const int t = isGpu ? sampleAt(i).tempC : sampleAt(i).cpuTempC;
            if (t > 0) hasAnyTemp = true;
            const double norm = qBound(0.0, (t - 25.0) / 70.0, 1.0);
            const qreal px = inner.left() + inner.width() * (static_cast<double>(i) / (pts - 1));
            const qreal py = inner.bottom() - norm * inner.height();
            if (i == 0) tempPath.moveTo(px, py);
            else tempPath.lineTo(px, py);
        }
        if (hasAnyTemp) {
            QColor tempCol("#f7c873");
            tempCol.setAlpha(125);
            p.setPen(QPen(tempCol, 1.2, Qt::DashLine));
            p.setBrush(Qt::NoBrush);
            p.drawPath(tempPath);
        }

        QPainterPath linePath;
        QPainterPath fillPath;
        QPointF lastPt;
        for (int i = 0; i < pts; ++i) {
            const int val = isGpu ? sampleAt(i).utilPct : sampleAt(i).cpuPct;
            const double norm = qBound(0.0, val / 100.0, 1.0);
            const qreal px = inner.left() + inner.width() * (static_cast<double>(i) / (pts - 1));
            const qreal py = inner.bottom() - norm * inner.height();
            if (i == 0) {
                linePath.moveTo(px, py);
                fillPath.moveTo(px, inner.bottom());
                fillPath.lineTo(px, py);
            } else {
                linePath.lineTo(px, py);
                fillPath.lineTo(px, py);
            }
            lastPt = QPointF(px, py);
        }
        fillPath.lineTo(lastPt.x(), inner.bottom());
        fillPath.closeSubpath();

        QLinearGradient grad(inner.topLeft(), inner.bottomLeft());
        QColor gTop = themeCol;
        gTop.setAlpha(115);
        QColor gBot = themeCol;
        gBot.setAlpha(8);
        grad.setColorAt(0.0, gTop);
        grad.setColorAt(1.0, gBot);
        p.setPen(Qt::NoPen);
        p.setBrush(grad);
        p.drawPath(fillPath);

        p.setPen(QPen(themeCol, 2.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.setBrush(Qt::NoBrush);
        p.drawPath(linePath);

        p.setPen(Qt::NoPen);
        QColor halo = themeCol;
        halo.setAlpha(95);
        p.setBrush(halo);
        p.drawEllipse(lastPt, 5.0, 5.0);
        p.setBrush(QColor("#ffffff"));
        p.drawEllipse(lastPt, 2.1, 2.1);
    } else {
        const QRectF inner = chartBox.adjusted(7, 8, -7, -6);
        constexpr int kBars = 22;
        const int count = hist.size();
        const qreal gap = 2.4;
        const qreal barW = (inner.width() - gap * (kBars - 1)) / kBars;

        for (int i = 0; i < kBars; ++i) {
            const qreal bx = inner.left() + i * (barW + gap);
            p.setPen(Qt::NoPen);
            p.setBrush(NoctaliaTheme::borderColor(45));
            p.drawRoundedRect(QRectF(bx, inner.top(), barW, inner.height()), 2.0, 2.0);

            const int histIdx = count - (kBars - i);
            if (histIdx < 0) continue;
            const auto &s = hist[histIdx];
            const int val = isGpu ? s.utilPct : s.cpuPct;
            const int t = isGpu ? s.tempC : s.cpuTempC;
            const double norm = qBound(0.04, val / 100.0, 1.0);
            const qreal bh = inner.height() * norm;
            const QRectF barRect(bx, inner.bottom() - bh, barW, bh);

            QColor barCol = (t >= 82 || val >= 90) ? danger : themeCol;
            QLinearGradient bGrad(barRect.topLeft(), barRect.bottomLeft());
            QColor c1 = barCol;
            c1.setAlpha(235);
            QColor c2 = barCol;
            c2.setAlpha(95);
            bGrad.setColorAt(0.0, c1);
            bGrad.setColorAt(1.0, c2);
            p.setBrush(bGrad);
            p.drawRoundedRect(barRect, 2.0, 2.0);
        }
    }

    QFont tagFont = font();
    tagFont.setPointSizeF(7.0);
    p.setFont(tagFont);
    QColor tagCol = textSec;
    tagCol.setAlpha(175);
    p.setPen(tagCol);
    const QString tag = isGpu
                            ? (m_chartMode == ChartMode::Sparkline ? QStringLiteral("GPU 负载 / 温度")
                                                                   : QStringLiteral("GPU 负载柱状"))
                            : (m_chartMode == ChartMode::Sparkline ? QStringLiteral("CPU 负载 / 温度")
                                                                   : QStringLiteral("CPU 负载柱状"));
    p.drawText(chartBox.adjusted(6, 3, -6, 0), Qt::AlignTop | Qt::AlignLeft, tag);

    // ---- Bottom 3-column metrics strip ----
    const qreal metricTop = 100.0;
    const qreal colW = (kCardW - 2.0 * padX) / 3.0;

    auto drawMetric = [&](int colIdx, const QString &label, const QString &val, const QColor &valCol) {
        const QRectF box(padX + colIdx * colW, metricTop, colW, 30.0);
        QFont lf = font();
        lf.setPointSizeF(7.2);
        p.setFont(lf);
        p.setPen(textSec);
        p.drawText(QRectF(box.left(), box.top(), box.width(), 12.0), Qt::AlignCenter, label);

        QFont vf(QStringLiteral("monospace"));
        vf.setPointSizeF(9.0);
        vf.setBold(true);
        p.setFont(vf);
        p.setPen(valCol);
        p.drawText(QRectF(box.left(), box.top() + 12.0, box.width(), 17.0), Qt::AlignCenter, val);
    };

    if (isGpu) {
        drawMetric(0, QStringLiteral("GPU 负载"),
                   online ? QStringLiteral("%1%").arg(loadPct) : QStringLiteral("--"),
                   loadPct >= 90 ? danger : textPrim);
        drawMetric(1, QStringLiteral("功耗"),
                   online ? QStringLiteral("%1W").arg(qRound(powerW)) : QStringLiteral("--"),
                   textPrim);
        const QString vramStr = (online && totalMiB > 0)
                                    ? QStringLiteral("%1/%2G")
                                          .arg(usedMiB / 1024.0, 0, 'f', 1)
                                          .arg(qRound(totalMiB / 1024.0))
                                    : QStringLiteral("--");
        drawMetric(2, QStringLiteral("显存"), vramStr, vramRatio >= 0.90 ? danger : textPrim);
    } else {
        drawMetric(0, QStringLiteral("CPU 负载"),
                   online ? QStringLiteral("%1%").arg(loadPct) : QStringLiteral("--"),
                   loadPct >= 85 ? danger : textPrim);
        drawMetric(1, QStringLiteral("温度"),
                   (online && tempC > 0) ? QStringLiteral("%1°C").arg(tempC) : QStringLiteral("--"),
                   tempC >= 82 ? danger : (tempC >= 72 ? QColor("#f7c873") : textPrim));
        const QString memStr = (online && m_gpu->memTotalGiB() > 0.5)
                                   ? QStringLiteral("%1/%2G")
                                         .arg(m_gpu->memUsedGiB(), 0, 'f', 0)
                                         .arg(qRound(m_gpu->memTotalGiB()))
                                   : (online ? QStringLiteral("%1%").arg(qRound(memPct))
                                             : QStringLiteral("--"));
        drawMetric(2, QStringLiteral("内存"), memStr, memRatio >= 0.90 ? danger : textPrim);
    }

    // ---- Slim bottom progress bar (VRAM for GPU block, RAM for CPU block) ----
    const double barRatio = isGpu ? vramRatio : memRatio;
    const QRectF barTrack(padX, kCardH - 12.0, kCardW - 2.0 * padX, 4.5);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(NoctaliaTheme::SwitchTrackOff));
    p.drawRoundedRect(barTrack, 2.2, 2.2);

    if (online && barRatio > 0.0) {
        const QRectF barFill(barTrack.left(), barTrack.top(),
                             qMax(4.5, barTrack.width() * barRatio), barTrack.height());
        p.setBrush(barRatio >= 0.90 ? danger : themeCol);
        p.drawRoundedRect(barFill, 2.2, 2.2);
    }

    p.restore();
}
