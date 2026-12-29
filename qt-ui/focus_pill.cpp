#include "focus_pill.h"
#include "focus_manager.h"
#include "theme.h"

#include <LayerShellQt/Window>
#include <QtGui/qguiapplication_platform.h>
#include <QtGui/qpa/qplatformwindow_p.h>
#include <climits>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QMouseEvent>
#include <QPainter>
#include <QScreen>
#include <QSettings>
#include <QTimer>
#include <QVBoxLayout>
#include <QWindow>
#include <wayland-client-core.h>
#include <wayland-client-protocol.h>

FocusPillWidget::~FocusPillWidget() {
    cancelSyncCallback();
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

    loadCustomPos();
    connect(m_focus, &FocusManager::stateChanged, this, &FocusPillWidget::refresh);
    connect(m_focus, &FocusManager::settingsChanged, this, &FocusPillWidget::onSettingsChanged);
    refresh();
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
    m_appliedPos = QPoint(m_posX, m_posY);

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
        }
    }
}

void FocusPillWidget::cancelSyncCallback() {
    ++m_syncGeneration;
    if (m_syncCallback) {
        wl_callback_destroy(m_syncCallback);
        m_syncCallback = nullptr;
    }
    m_waitingSync = false;
}

void FocusPillWidget::handleWaylandSyncDone(void *data, wl_callback *cb, uint32_t) {
    if (auto *self = static_cast<FocusPillWidget *>(data)) {
        self->onWaylandSyncDone(cb);
    } else if (cb) {
        wl_callback_destroy(cb);
    }
}

void FocusPillWidget::onWaylandSyncDone(wl_callback *cb) {
    if (cb) {
        wl_callback_destroy(cb);
    }
    if (cb != m_syncCallback) {
        return;
    }
    m_syncCallback = nullptr;
    const QPoint committed = m_pendingPos;
    const uint64_t gen = m_syncGeneration;
    // Defer unlocking until after Qt drains any QMouseEvents already queued
    // before this compositor sync, ensuring strictly 1:1 pointer tracking.
    QTimer::singleShot(0, this, [this, committed, gen]() {
        if (gen != m_syncGeneration) {
            return;
        }
        m_appliedPos = committed;
        m_waitingSync = false;
    });
}

void FocusPillWidget::commitDragPosition(int targetX, int targetY) {
    QScreen *scr = currentTargetScreen();
    const QSize sg = scr ? scr->geometry().size() : QSize(1920, 1080);
    const int w = width() > 0 ? width() : 244;
    const int h = height() > 0 ? height() : 96;

    const int clampedX = qBound(8, targetX, qMax(8, sg.width() - w - 8));
    const int clampedY = qBound(8, targetY, qMax(8, sg.height() - h - 8));
    if (clampedX == m_appliedPos.x() && clampedY == m_appliedPos.y()) {
        return;
    }

    m_posX = clampedX;
    m_posY = clampedY;
    m_hasCustomPos = true;

    winId();
    QWindow *win = windowHandle();
    if (!win) {
        m_appliedPos = QPoint(m_posX, m_posY);
        return;
    }

    if (auto *lw = LayerShellQt::Window::get(win)) {
        lw->setMargins(QMargins(m_posX, m_posY, 0, 0));
    }

    wl_display *wlDisp = nullptr;
    if (qGuiApp) {
        if (auto *wlApp = qGuiApp->nativeInterface<QNativeInterface::QWaylandApplication>()) {
            wlDisp = wlApp->display();
        }
    }
    wl_surface *wlSurf = nullptr;
    if (auto *wlWin = win->nativeInterface<QNativeInterface::Private::QWaylandWindow>()) {
        wlSurf = wlWin->surface();
    }

    if (wlDisp && wlSurf) {
        static const wl_callback_listener kSyncListener = {
            &FocusPillWidget::handleWaylandSyncDone
        };
        // Commit margin immediately and wait for compositor sync before accepting
        // the next relative pointer delta so uncommitted moves never compound.
        wl_surface_commit(wlSurf);
        m_pendingPos = QPoint(m_posX, m_posY);
        m_waitingSync = true;
        m_syncCallback = wl_display_sync(wlDisp);
        if (m_syncCallback) {
            wl_callback_add_listener(m_syncCallback, &kSyncListener, this);
            wl_display_flush(wlDisp);
        } else {
            m_waitingSync = false;
            m_appliedPos = m_pendingPos;
        }
    } else {
        m_appliedPos = QPoint(m_posX, m_posY);
        win->requestUpdate();
    }
}

void FocusPillWidget::migrateToScreen(QScreen *nextScr, int newLocalX, int newLocalY) {
    if (!nextScr) return;
    cancelSyncCallback();
    m_dragging = false;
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
    cancelSyncCallback();
    m_hasCustomPos = false;
    saveCustomPos();
    applyCornerDefault();
    if (isVisible()) {
        applyLayerPosition(false);
    }
}

void FocusPillWidget::mousePressEvent(QMouseEvent *event) {
    if (event->button() == Qt::LeftButton) {
        cancelSyncCallback();
        m_dragging = true;
        m_dragStartLocal = event->position();
        m_appliedPos = QPoint(m_posX, m_posY);
        setCursor(Qt::ClosedHandCursor);
        event->accept();
        return;
    }
    QWidget::mousePressEvent(event);
}

void FocusPillWidget::mouseMoveEvent(QMouseEvent *event) {
    if (m_dragging && (event->buttons() & Qt::LeftButton)) {
        if (m_waitingSync) {
            event->accept();
            return;
        }

        const QPointF cur = event->position();
        const QPointF delta = cur - m_dragStartLocal;
        const int rawX = qRound(m_appliedPos.x() + delta.x());
        const int rawY = qRound(m_appliedPos.y() + delta.y());
        if (rawX != m_appliedPos.x() || rawY != m_appliedPos.y()) {
            // Check if dragging crosses onto a neighboring monitor
            QScreen *curScr = currentTargetScreen();
            const auto screens = QGuiApplication::screens();
            if (curScr && screens.size() > 1) {
                const QRect curG = curScr->geometry();
                const int w = width() > 0 ? width() : 244;
                const int h = height() > 0 ? height() : 96;

                // Probe global position slightly past the crossed edge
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

                if (dir != CrossDir::None) {
                    QScreen *target = nullptr;
                    for (QScreen *cand : screens) {
                        if (!cand || cand == curScr) continue;
                        if (cand->geometry().contains(QPoint(probeGX, probeGY))) {
                            target = cand;
                            break;
                        }
                    }
                    // Fallback when screens have mismatched widths/heights (e.g. wider bottom screen -> narrower top screen)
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

                    if (target) {
                        const QRect ng = target->geometry();
                        int nx = (curG.x() + rawX) - ng.x();
                        int ny = (curG.y() + rawY) - ng.y();
                        if (dir == CrossDir::Down) ny = 56;
                        else if (dir == CrossDir::Up) ny = ng.height() - h - 24;
                        else if (dir == CrossDir::Right) nx = 20;
                        else if (dir == CrossDir::Left) nx = ng.width() - w - 20;

                        migrateToScreen(target, nx, ny);
                        event->accept();
                        return;
                    }
                }
            }

            commitDragPosition(rawX, rawY);
        }
        event->accept();
        return;
    }
    QWidget::mouseMoveEvent(event);
}

void FocusPillWidget::mouseReleaseEvent(QMouseEvent *event) {
    if (event->button() == Qt::LeftButton && m_dragging) {
        cancelSyncCallback();
        m_dragging = false;
        setCursor(Qt::OpenHandCursor);
        saveCustomPos();
        event->accept();
        return;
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
    const QString accent = isStudy ? QString::fromLatin1(NoctaliaTheme::Primary)
                                   : QString::fromLatin1(NoctaliaTheme::Success);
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
