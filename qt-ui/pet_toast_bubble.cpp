#include "pet_toast_bubble.h"
#include "theme.h"

#include <LayerShellQt/Window>
#include <QHBoxLayout>
#include <QPainter>
#include <QPainterPath>
#include <QVBoxLayout>
#include <QWindow>

PetToastBubble::PetToastBubble(uint32_t mascotId, QWidget *parent)
    : QWidget(parent), m_mascotId(mascotId) {
    setWindowFlags(Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::Tool);
    setAttribute(Qt::WA_TranslucentBackground, true);
    setMaximumWidth(330);

    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(14, 10, 14, 18);
    outer->setSpacing(8);

    m_label = new QLabel(this);
    m_label->setWordWrap(true);
    m_label->setStyleSheet(
        QStringLiteral("color: %1; font-size: 12px; font-weight: 600;").arg(NoctaliaTheme::TextPrimary));
    outer->addWidget(m_label);

    m_btnRow = new QWidget(this);
    auto *row = new QHBoxLayout(m_btnRow);
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(6);

    m_kickBtn = new QPushButton(QStringLiteral("🥾 踢进暂存区"), m_btnRow);
    m_kickBtn->setCursor(Qt::PointingHandCursor);
    m_kickBtn->setObjectName("toastDangerBtn");
    connect(m_kickBtn, &QPushButton::clicked, this, [this]() {
        hide();
        emit kickScratchpadRequested();
    });

    m_restoreSplitBtn = new QPushButton(QStringLiteral("↩ 还原 50/50"), m_btnRow);
    m_restoreSplitBtn->setCursor(Qt::PointingHandCursor);
    m_restoreSplitBtn->setObjectName("toastPrimaryBtn");
    connect(m_restoreSplitBtn, &QPushButton::clicked, this, [this]() {
        hide();
        emit restoreSplitRequested();
    });

    m_okBtn = new QPushButton(QStringLiteral("知道了"), m_btnRow);
    m_okBtn->setCursor(Qt::PointingHandCursor);
    m_okBtn->setObjectName("toastPrimaryBtn");
    connect(m_okBtn, &QPushButton::clicked, this, [this]() {
        hide();
        emit dismissedByUser();
    });

    m_pauseBtn = new QPushButton(QStringLiteral("暂停"), m_btnRow);
    m_pauseBtn->setCursor(Qt::PointingHandCursor);
    m_pauseBtn->setObjectName("toastGhostBtn");
    connect(m_pauseBtn, &QPushButton::clicked, this, [this]() {
        hide();
        emit pauseFocusRequested();
    });

    row->addWidget(m_kickBtn);
    row->addWidget(m_restoreSplitBtn);
    row->addWidget(m_okBtn);
    row->addWidget(m_pauseBtn);
    m_btnRow->setVisible(false);
    outer->addWidget(m_btnRow);

    applyTheme();
    connect(NoctaliaTheme::watcher(), &NoctaliaTheme::ThemeWatcher::themeChanged,
            this, &PetToastBubble::applyTheme);

    m_autoHideTimer.setSingleShot(true);
    connect(&m_autoHideTimer, &QTimer::timeout, this, &QWidget::hide);
}

void PetToastBubble::applyTheme() {
    m_label->setStyleSheet(
        QStringLiteral("color: %1; font-size: 12px; font-weight: 600;").arg(NoctaliaTheme::TextPrimary));

    const QColor d = NoctaliaTheme::dangerColor();
    const QString dangerBg = QStringLiteral("rgba(%1, %2, %3, 0.22)").arg(d.red()).arg(d.green()).arg(d.blue());
    const QString dangerBd = QStringLiteral("rgba(%1, %2, %3, 0.45)").arg(d.red()).arg(d.green()).arg(d.blue());

    setStyleSheet(QStringLiteral(R"(
        QPushButton#toastPrimaryBtn {
            background: %1;
            color: %2;
            border: none;
            border-radius: 8px;
            padding: 5px 10px;
            font-size: 11px;
            font-weight: 700;
        }
        QPushButton#toastPrimaryBtn:hover {
            background: %3;
        }
        QPushButton#toastDangerBtn {
            background: %9;
            color: %8;
            border: 1px solid %10;
            border-radius: 8px;
            padding: 5px 10px;
            font-size: 11px;
            font-weight: 700;
        }
        QPushButton#toastDangerBtn:hover {
            background: %8;
            color: %2;
        }
        QPushButton#toastGhostBtn {
            background: %4;
            color: %5;
            border: 1px solid %6;
            border-radius: 8px;
            padding: 5px 9px;
            font-size: 11px;
        }
        QPushButton#toastGhostBtn:hover {
            background: %7;
        }
    )").arg(
        NoctaliaTheme::Primary,
        NoctaliaTheme::OnPrimary,
        NoctaliaTheme::PrimaryHover,
        NoctaliaTheme::SurfaceContainer,
        NoctaliaTheme::TextPrimary,
        NoctaliaTheme::Border,
        NoctaliaTheme::SurfaceHover,
        NoctaliaTheme::Danger,
        dangerBg,
        dangerBd));

    update();
}

void PetToastBubble::positionLayer(const QString &outputName, int outX, int outY,
                                   int anchorX, int topY, int screenW, int screenH, bool initialShow) {
    QScreen *targetScreen = NoctaliaTheme::resolveScreen(outputName, outX, outY, anchorX, topY);
    if (targetScreen) {
        const QSize sg = targetScreen->geometry().size();
        if (sg.width() > 0) screenW = sg.width();
        if (sg.height() > 0) screenH = sg.height();
    }
    if (screenW <= 0) screenW = 1920;
    if (screenH <= 0) screenH = 1080;

    const bool screenChanged = (!initialShow && targetScreen != m_currentScreen);
    if (screenChanged && isVisible()) {
        hide();
        initialShow = true;
    }

    adjustSize();
    const int w = width();
    const int h = height();

    int left = anchorX - w / 2;
    left = qBound(12, left, qMax(12, screenW - w - 12));

    bool arrowBottom = true;
    int top = topY - h - 8;
    if (top < 12) {
        top = topY + 146;
        arrowBottom = false;
    }
    top = qBound(12, top, qMax(12, screenH - h - 16));

    if (!initialShow && left == m_lastLeft && top == m_lastTop && arrowBottom == m_arrowAtBottom) {
        return;
    }

    const bool arrowChanged = (arrowBottom != m_arrowAtBottom);
    m_arrowAtBottom = arrowBottom;
    m_lastLeft = left;
    m_lastTop = top;
    m_currentScreen = targetScreen;

    winId();
    if (QWindow *win = windowHandle()) {
        if (targetScreen) {
            win->setScreen(targetScreen);
        }
        if (auto *lw = LayerShellQt::Window::get(win)) {
            if (initialShow) {
                lw->setWantsToBeOnActiveScreen(false);
                if (targetScreen) {
                    lw->setScreen(targetScreen);
                }
                lw->setLayer(LayerShellQt::Window::LayerOverlay);
                lw->setAnchors(
                    LayerShellQt::Window::Anchors(LayerShellQt::Window::AnchorTop) |
                    LayerShellQt::Window::AnchorLeft);
                lw->setExclusiveZone(-1);
                lw->setKeyboardInteractivity(LayerShellQt::Window::KeyboardInteractivityNone);
                lw->setActivateOnShow(false);
                lw->setScope(QStringLiteral("wl-shimeji-toast"));
            }
            lw->setMargins(QMargins(left, top, 0, 0));
        }
        if (!initialShow) {
            win->requestUpdate();
        }
    }

    if (screenChanged) {
        show();
    }
    if (arrowChanged || screenChanged) {
        update();
    }
}

void PetToastBubble::showToast(const QString &text, UmbrielController::ToastKind kind,
                               int durationMs, bool showPauseBtn, bool showKickBtn, bool showRestoreSplitBtn,
                               const QString &outputName, int outX, int outY,
                               int anchorX, int topY, int screenW, int screenH) {
    m_autoHideTimer.stop();
    m_kind = kind;
    m_label->setText(text);

    const bool isSticky = (kind == UmbrielController::ToastKind::StickyNote);
    m_kickBtn->setVisible(showKickBtn);
    m_pauseBtn->setVisible(showPauseBtn);
    m_restoreSplitBtn->setVisible(showRestoreSplitBtn);
    m_okBtn->setVisible(showPauseBtn || isSticky);
    m_okBtn->setText(isSticky ? QStringLiteral("收起便签") : QStringLiteral("回去学习"));

    m_btnRow->setVisible(showKickBtn || showPauseBtn || showRestoreSplitBtn || isSticky);
    adjustSize();

    const bool alreadyVisible = isVisible();
    if (!alreadyVisible) {
        m_lastLeft = -1;
        m_lastTop = -1;
        positionLayer(outputName, outX, outY, anchorX, topY, screenW, screenH, true);
        show();
    } else {
        positionLayer(outputName, outX, outY, anchorX, topY, screenW, screenH, false);
    }
    update();

    if (durationMs > 0) {
        m_autoHideTimer.start(durationMs);
    }
}

void PetToastBubble::followMascot(uint32_t mascotId, const QString &outputName, int outX, int outY,
                                  int anchorX, int topY, int screenW, int screenH) {
    if (!isVisible() || mascotId != m_mascotId) return;
    positionLayer(outputName, outX, outY, anchorX, topY, screenW, screenH, false);
}

void PetToastBubble::hideToast() {
    m_autoHideTimer.stop();
    hide();
}

void PetToastBubble::paintEvent(QPaintEvent *) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);

    const int tailH = 8;
    const QRectF rectBox = m_arrowAtBottom
                               ? QRectF(1.5, 1.5, width() - 3.0, height() - tailH - 3.0)
                               : QRectF(1.5, tailH + 1.5, width() - 3.0, height() - tailH - 3.0);

    QPainterPath path;
    path.addRoundedRect(rectBox, 13, 13);

    const qreal cx = width() / 2.0;
    QPainterPath tail;
    if (m_arrowAtBottom) {
        const qreal by = rectBox.bottom();
        tail.moveTo(cx - 7, by - 1);
        tail.lineTo(cx, by + tailH);
        tail.lineTo(cx + 7, by - 1);
        tail.closeSubpath();
    } else {
        const qreal ty = rectBox.top();
        tail.moveTo(cx - 7, ty + 1);
        tail.lineTo(cx, ty - tailH);
        tail.lineTo(cx + 7, ty + 1);
        tail.closeSubpath();
    }
    path = path.united(tail);

    QColor borderCol = NoctaliaTheme::borderColor(220);
    if (m_kind == UmbrielController::ToastKind::Warning) {
        borderCol = NoctaliaTheme::dangerColor(225);
    } else if (m_kind == UmbrielController::ToastKind::Celebration) {
        borderCol = NoctaliaTheme::successColor(215);
    } else if (m_kind == UmbrielController::ToastKind::Impact ||
               m_kind == UmbrielController::ToastKind::StickyNote ||
               m_kind == UmbrielController::ToastKind::Prank) {
        borderCol = NoctaliaTheme::primaryColor(220);
    }

    p.setBrush(NoctaliaTheme::bgColor(244));
    p.setPen(QPen(borderCol, 1.6));
    p.drawPath(path);
}
