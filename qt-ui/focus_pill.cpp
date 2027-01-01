#include "focus_pill.h"
#include "focus_manager.h"
#include "theme.h"

#include <LayerShellQt/Window>
#include <QtGui/qguiapplication_platform.h>
#include <climits>
#include <cstring>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QMetaObject>
#include <QMouseEvent>
#include <QMutexLocker>
#include <QPainter>
#include <QScreen>
#include <QSettings>
#include <QTimer>
#include <QVBoxLayout>
#include <QWindow>
#include <wayland-client-core.h>
#include <wayland-client-protocol.h>

#include "relative-pointer-unstable-v1-client-protocol.h"

FocusPillWidget::~FocusPillWidget() {
    destroyRelativePointer();
}

FocusPillWidget::FocusPillWidget(FocusManager *focus, QWidget *parent)
    : QWidget(parent), m_focus(focus) {
    setWindowFlags(Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::Tool);
    setAttribute(Qt::WA_TranslucentBackground, true);
    setCursor(Qt::OpenHandCursor);
    setToolTip(QStringLiteral("按住拖动可自由移动（拖过屏幕边缘或双击可跨屏）"));
    setFixedWidth(244);

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(14, 10, 14, 10);
    root->setSpacing(7);

    auto *topRow = new QHBoxLayout();
    topRow->setSpacing(6);
    m_phaseLabel = new QLabel(this);
    m_phaseLabel->setStyleSheet(
        QStringLiteral("color: %1; font-size: 12px; font-weight: 700;").arg(NoctaliaTheme::TextPrimary));
    m_timeLabel = new QLabel(this);
    m_timeLabel->setStyleSheet(
        QStringLiteral("color: %1; font-size: 16px; font-weight: 800; font-family: monospace;").arg(NoctaliaTheme::Primary));
    topRow->addWidget(m_phaseLabel);
    topRow->addStretch();
    topRow->addWidget(m_timeLabel);
    root->addLayout(topRow);

    m_bar = new QProgressBar(this);
    m_bar->setRange(0, 1000);
    m_bar->setTextVisible(false);
    m_bar->setFixedHeight(5);
    root->addWidget(m_bar);

    auto *btnRow = new QHBoxLayout();
    btnRow->setSpacing(6);

    m_pauseBtn = new QPushButton(QStringLiteral("⏸ 暂停"), this);
    auto *skipBtn = new QPushButton(QStringLiteral("⏭ 跳过"), this);
    auto *stopBtn = new QPushButton(QStringLiteral("⏹"), this);
    auto *cfgBtn = new QPushButton(QStringLiteral("⚙"), this);

    for (auto *b : {m_pauseBtn, skipBtn, stopBtn, cfgBtn}) {
        b->setCursor(Qt::PointingHandCursor);
        b->setObjectName("pillBtn");
    }
    stopBtn->setToolTip(QStringLiteral("结束专注"));
    cfgBtn->setToolTip(QStringLiteral("打开配置窗口"));
    stopBtn->setFixedWidth(30);
    cfgBtn->setFixedWidth(30);

    connect(m_pauseBtn, &QPushButton::clicked, m_focus, &FocusManager::togglePause);
    connect(skipBtn, &QPushButton::clicked, m_focus, &FocusManager::skipPhase);
    connect(stopBtn, &QPushButton::clicked, m_focus, &FocusManager::stop);
    connect(cfgBtn, &QPushButton::clicked, this, &FocusPillWidget::openSettingsRequested);

    btnRow->addWidget(m_pauseBtn);
    btnRow->addWidget(skipBtn);
    btnRow->addWidget(stopBtn);
    btnRow->addWidget(cfgBtn);
    root->addLayout(btnRow);

    loadCustomPos();
    ensureRelativePointer();
    applyTheme();
    connect(NoctaliaTheme::watcher(), &NoctaliaTheme::ThemeWatcher::themeChanged,
            this, &FocusPillWidget::applyTheme);
    connect(m_focus, &FocusManager::stateChanged, this, &FocusPillWidget::refresh);
    connect(m_focus, &FocusManager::settingsChanged, this, &FocusPillWidget::onSettingsChanged);
}

void FocusPillWidget::applyTheme() {
    m_phaseLabel->setStyleSheet(
        QStringLiteral("color: %1; font-size: 12px; font-weight: 700;").arg(NoctaliaTheme::TextPrimary));
    setStyleSheet(QStringLiteral(R"(
        QPushButton#pillBtn {
            background: %1;
            color: %2;
            border: 1px solid %3;
            border-radius: 8px;
            padding: 4px 8px;
            font-size: 11px;
        }
        QPushButton#pillBtn:hover {
            background: %4;
            border-color: %5;
        }
    )").arg(
        NoctaliaTheme::SurfaceContainer,
        NoctaliaTheme::TextPrimary,
        NoctaliaTheme::Border,
        NoctaliaTheme::SurfaceHover,
        NoctaliaTheme::Primary));
    refresh();
    update();
}

QScreen *FocusPillWidget::currentTargetScreen() const {
    if (!m_screenName.isEmpty()) {
        for (QScreen *s : QGuiApplication::screens()) {
            if (s && s->name() == m_screenName) {
                return s;
            }
        }
    }
    if (windowHandle() && windowHandle()->screen()) {
        return windowHandle()->screen();
    }
    return QGuiApplication::primaryScreen();
}

void FocusPillWidget::loadCustomPos() {
    QSettings s("wl_shimeji", "wl_shimeji_qt");
    m_screenName = s.value("focus/pill_screen_name", QString()).toString();
    m_hasCustomPos = s.value("focus/pill_has_custom_pos", false).toBool();
    if (m_hasCustomPos) {
        m_posX = s.value("focus/pill_custom_x", 20).toInt();
        m_posY = s.value("focus/pill_custom_y", 56).toInt();
    }
}

void FocusPillWidget::saveCustomPos() {
    QSettings s("wl_shimeji", "wl_shimeji_qt");
    s.setValue("focus/pill_screen_name", m_screenName);
    s.setValue("focus/pill_has_custom_pos", m_hasCustomPos);
    s.setValue("focus/pill_custom_x", m_posX);
    s.setValue("focus/pill_custom_y", m_posY);
}

void FocusPillWidget::applyCornerDefault() {
    QScreen *scr = currentTargetScreen();
    if (scr && m_screenName.isEmpty()) {
        m_screenName = scr->name();
    }
    const QSize sg = scr ? scr->geometry().size() : QSize(1920, 1080);
    const int w = width() > 0 ? width() : 244;
    const int h = height() > 0 ? height() : 96;
    const int marginX = 20;
    const int topClearance = 56;
    const int bottomMargin = 24;

    switch (m_focus->pillCorner()) {
    case FocusManager::PillCorner::TopLeft:
        m_posX = marginX;
        m_posY = topClearance;
        break;
    case FocusManager::PillCorner::BottomRight:
        m_posX = qMax(marginX, sg.width() - w - marginX);
        m_posY = qMax(topClearance, sg.height() - h - bottomMargin);
        break;
    case FocusManager::PillCorner::BottomLeft:
        m_posX = marginX;
        m_posY = qMax(topClearance, sg.height() - h - bottomMargin);
        break;
    case FocusManager::PillCorner::TopRight:
    default:
        m_posX = qMax(marginX, sg.width() - w - marginX);
        m_posY = topClearance;
        break;
    }
}

void FocusPillWidget::applyLayerPosition(bool initialSetup) {
    QScreen *scr = currentTargetScreen();
    const QSize sg = scr ? scr->geometry().size() : QSize(1920, 1080);
    const int w = width() > 0 ? width() : 244;
    const int h = height() > 0 ? height() : 96;

    m_posX = qBound(8, m_posX, qMax(8, sg.width() - w - 8));
    m_posY = qBound(8, m_posY, qMax(8, sg.height() - h - 8));

    winId();
    if (QWindow *win = windowHandle()) {
        if (scr) {
            win->setScreen(scr);
        }
        if (auto *lw = LayerShellQt::Window::get(win)) {
            if (initialSetup) {
                lw->setWantsToBeOnActiveScreen(false);
                if (scr) {
                    lw->setScreen(scr);
                }
                lw->setLayer(LayerShellQt::Window::LayerOverlay);
                lw->setExclusiveZone(-1);
                lw->setKeyboardInteractivity(LayerShellQt::Window::KeyboardInteractivityNone);
                lw->setActivateOnShow(false);
                lw->setScope(QStringLiteral("wl-shimeji-focus-pill"));
                lw->setAnchors(
                    LayerShellQt::Window::Anchors(LayerShellQt::Window::AnchorTop) |
                    LayerShellQt::Window::AnchorLeft);
            }
            lw->setMargins(QMargins(m_posX, m_posY, 0, 0));
        }
        if (!initialSetup) {
            win->requestUpdate();
            update();
        }
    }
}

void FocusPillWidget::handleRegistryGlobal(void *data, wl_registry *reg, uint32_t name,
                                           const char *interface, uint32_t version) {
    auto *self = static_cast<FocusPillWidget *>(data);
    if (!self || !interface) return;
    if (std::strcmp(interface, zwp_relative_pointer_manager_v1_interface.name) == 0 && !self->m_relMgr) {
        const uint32_t bindVer = version < 1 ? version : 1;
        self->m_relMgr = static_cast<zwp_relative_pointer_manager_v1 *>(
            wl_registry_bind(reg, name, &zwp_relative_pointer_manager_v1_interface, bindVer));
        QMetaObject::invokeMethod(self, [self]() {
            self->ensureRelativePointer();
        }, Qt::QueuedConnection);
    }
}

void FocusPillWidget::handleRegistryGlobalRemove(void *, wl_registry *, uint32_t) {}

void FocusPillWidget::handleRelativeMotion(void *data, zwp_relative_pointer_v1 *,
                                           uint32_t, uint32_t,
                                           int32_t dx, int32_t dy,
                                           int32_t, int32_t) {
    auto *self = static_cast<FocusPillWidget *>(data);
    if (!self) return;
    {
        QMutexLocker lock(&self->m_dragMutex);
        if (!self->m_dragging) return;
        self->m_dragAccumX += wl_fixed_to_double(dx);
        self->m_dragAccumY += wl_fixed_to_double(dy);
    }
    if (!self->m_dragUpdateQueued.exchange(true)) {
        QMetaObject::invokeMethod(self, &FocusPillWidget::applyPendingRelativeDrag, Qt::QueuedConnection);
    }
}

void FocusPillWidget::ensureRelativePointer() {
    if (!qGuiApp) return;
    auto *wlApp = qGuiApp->nativeInterface<QNativeInterface::QWaylandApplication>();
    if (!wlApp) return;
    wl_display *disp = wlApp->display();
    if (!disp) return;

    if (!m_registry && !m_relInitAttempted) {
        m_relInitAttempted = true;
        static const wl_registry_listener kRegListener = {
            &FocusPillWidget::handleRegistryGlobal,
            &FocusPillWidget::handleRegistryGlobalRemove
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
                &FocusPillWidget::handleRelativeMotion
            };
            m_relPointer = zwp_relative_pointer_manager_v1_get_relative_pointer(m_relMgr, ptr);
            if (m_relPointer) {
                zwp_relative_pointer_v1_add_listener(m_relPointer, &kRelListener, this);
                wl_display_flush(disp);
            }
        }
    }
}

void FocusPillWidget::destroyRelativePointer() {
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

bool FocusPillWidget::tryCrossMonitor(int rawX, int rawY) {
    QScreen *curScr = currentTargetScreen();
    const auto screens = QGuiApplication::screens();
    if (!curScr || screens.size() <= 1) return false;

    const QRect curG = curScr->geometry();
    const int w = width() > 0 ? width() : 244;
    const int h = height() > 0 ? height() : 96;

    int probeGX = curG.x() + rawX + qRound(m_dragStartLocal.x());
    int probeGY = curG.y() + rawY + qRound(m_dragStartLocal.y());
    enum class CrossDir { None, Down, Up, Right, Left };
    CrossDir dir = CrossDir::None;
    if (rawY + h > curG.height() + 2) {
        probeGY = curG.bottom() + 24;
        dir = CrossDir::Down;
    } else if (rawY < -2) {
        probeGY = curG.top() - 24;
        dir = CrossDir::Up;
    } else if (rawX + w > curG.width() + 2) {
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
    if (dir == CrossDir::Down) ny = 56;
    else if (dir == CrossDir::Up) ny = ng.height() - h - 24;
    else if (dir == CrossDir::Right) nx = 20;
    else if (dir == CrossDir::Left) nx = ng.width() - w - 20;

    migrateToScreen(target, nx, ny);
    return true;
}

void FocusPillWidget::applyPendingRelativeDrag() {
    m_dragUpdateQueued.store(false);

    int rawX = 0;
    int rawY = 0;
    {
        QMutexLocker lock(&m_dragMutex);
        if (!m_dragging) return;
        rawX = qRound(m_dragOriginX + m_dragAccumX);
        rawY = qRound(m_dragOriginY + m_dragAccumY);
    }

    if (tryCrossMonitor(rawX, rawY)) {
        return;
    }

    QScreen *scr = currentTargetScreen();
    const QSize sg = scr ? scr->geometry().size() : QSize(1920, 1080);
    const int w = width() > 0 ? width() : 244;
    const int h = height() > 0 ? height() : 96;
    const int maxX = qMax(8, sg.width() - w - 8);
    const int maxY = qMax(8, sg.height() - h - 8);
    const int clampedX = qBound(8, rawX, maxX);
    const int clampedY = qBound(8, rawY, maxY);

    // Clamp accumulator against dead screen edges so reversing mouse immediately moves back
    if (clampedX != rawX || clampedY != rawY) {
        QMutexLocker lock(&m_dragMutex);
        if (clampedX != rawX) m_dragAccumX = clampedX - m_dragOriginX;
        if (clampedY != rawY) m_dragAccumY = clampedY - m_dragOriginY;
    }

    if (clampedX != m_posX || clampedY != m_posY) {
        m_posX = clampedX;
        m_posY = clampedY;
        m_hasCustomPos = true;
        applyLayerPosition(false);
    }
}

void FocusPillWidget::migrateToScreen(QScreen *nextScr, int newLocalX, int newLocalY) {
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
    saveCustomPos();

    // Defer hide/rebind/show out of pointer event dispatch to avoid Wayland unmap reentrancy
    QTimer::singleShot(0, this, [this]() {
        const bool wasVisible = isVisible();
        if (wasVisible) {
            hide();
        }
        applyLayerPosition(true);
        if (wasVisible) {
            show();
            update();
        }
    });
}

void FocusPillWidget::onSettingsChanged() {
    m_hasCustomPos = false;
    saveCustomPos();
    applyCornerDefault();
    if (isVisible()) {
        applyLayerPosition(false);
    }
}

void FocusPillWidget::mousePressEvent(QMouseEvent *event) {
    if (event->button() == Qt::LeftButton) {
        ensureRelativePointer();
        {
            QMutexLocker lock(&m_dragMutex);
            m_dragging = true;
            m_dragStartLocal = event->position();
            m_dragOriginX = m_posX;
            m_dragOriginY = m_posY;
            m_dragAccumX = 0.0;
            m_dragAccumY = 0.0;
        }
        setCursor(Qt::ClosedHandCursor);
        event->accept();
        return;
    }
    QWidget::mousePressEvent(event);
}

void FocusPillWidget::mouseMoveEvent(QMouseEvent *event) {
    if (m_dragging && (event->buttons() & Qt::LeftButton)) {
        // When zwp_relative_pointer_v1 is active, motion comes strictly from
        // compositor relative_motion deltas (immune to surface-move feedback).
        if (m_relPointer) {
            event->accept();
            return;
        }

        // Non-Wayland fallback
        const QPointF delta = event->position() - m_dragStartLocal;
        const int rawX = qRound(m_posX + delta.x());
        const int rawY = qRound(m_posY + delta.y());
        if (rawX != m_posX || rawY != m_posY) {
            if (tryCrossMonitor(rawX, rawY)) {
                event->accept();
                return;
            }
            m_posX = rawX;
            m_posY = rawY;
            m_hasCustomPos = true;
            applyLayerPosition(false);
        }
        event->accept();
        return;
    }
    QWidget::mouseMoveEvent(event);
}

void FocusPillWidget::mouseReleaseEvent(QMouseEvent *event) {
    if (event->button() == Qt::LeftButton) {
        bool wasDragging = false;
        {
            QMutexLocker lock(&m_dragMutex);
            wasDragging = m_dragging;
            m_dragging = false;
        }
        if (wasDragging) {
            setCursor(Qt::OpenHandCursor);
            saveCustomPos();
            event->accept();
            return;
        }
    }
    QWidget::mouseReleaseEvent(event);
}

void FocusPillWidget::mouseDoubleClickEvent(QMouseEvent *event) {
    if (event->button() == Qt::LeftButton) {
        const auto screens = QGuiApplication::screens();
        if (screens.size() > 1) {
            QScreen *curScr = currentTargetScreen();
            int idx = screens.indexOf(curScr);
            QScreen *nextScr = screens[(idx + 1) % screens.size()];
            const QSize ng = nextScr->geometry().size();
            migrateToScreen(nextScr, qMax(20, ng.width() - width() - 20), 56);
            event->accept();
            return;
        }
    }
    QWidget::mouseDoubleClickEvent(event);
}

void FocusPillWidget::refresh() {
    if (!m_focus->isActive()) {
        if (isVisible()) hide();
        return;
    }

    const bool isStudy = (m_focus->phase() == FocusManager::Phase::Study);
    const QString accent = isStudy ? NoctaliaTheme::Primary : NoctaliaTheme::Success;
    m_phaseLabel->setText(
        QStringLiteral("%1 %2 · #%3")
            .arg(isStudy ? QStringLiteral("📖") : QStringLiteral("☕"))
            .arg(m_focus->phaseTitle())
            .arg(m_focus->completedCycles() + 1));
    m_timeLabel->setText(m_focus->formattedTime());
    m_timeLabel->setStyleSheet(
        QStringLiteral("color: %1; font-size: 16px; font-weight: 800; font-family: monospace;").arg(accent));
    m_bar->setValue(static_cast<int>(m_focus->progress() * 1000.0));
    m_bar->setStyleSheet(
        QStringLiteral("QProgressBar { background: %1; border: none; border-radius: 2px; }"
                       "QProgressBar::chunk { background: %2; border-radius: 2px; }")
            .arg(NoctaliaTheme::SwitchTrackOff, accent));
    m_pauseBtn->setText(m_focus->isRunning() ? QStringLiteral("⏸ 暂停") : QStringLiteral("▶ 继续"));

    adjustSize();
    if (!isVisible()) {
        if (!m_hasCustomPos) {
            applyCornerDefault();
        }
        applyLayerPosition(true);
        show();
    }
    update();
}

void FocusPillWidget::paintEvent(QPaintEvent *) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    const bool isStudy = (m_focus->phase() == FocusManager::Phase::Study);
    QColor border = isStudy ? NoctaliaTheme::primaryColor() : NoctaliaTheme::successColor();
    border.setAlpha(135);
    p.setBrush(NoctaliaTheme::bgColor(240));
    p.setPen(QPen(border, 1.4));
    p.drawRoundedRect(rect().adjusted(1, 1, -1, -1), 14, 14);
}
