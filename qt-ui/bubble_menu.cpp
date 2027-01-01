#include "bubble_menu.h"
#include "focus_manager.h"
#include "media_controller.h"
#include "theme.h"

#include <LayerShellQt/Window>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QPainter>
#include <QPainterPath>
#include <QVBoxLayout>
#include <QWindow>

BubbleMenuWidget::BubbleMenuWidget(FocusManager *focus, MediaController *media, QWidget *parent)
    : QWidget(parent), m_focus(focus), m_media(media) {
    setWindowFlags(Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::Tool);
    setAttribute(Qt::WA_TranslucentBackground, true);
    setFocusPolicy(Qt::StrongFocus);
    setFixedWidth(316);

    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(14, 12, 14, 18);
    outer->setSpacing(7);

    // Header row
    auto *headerRow = new QHBoxLayout();
    headerRow->setSpacing(6);
    m_titleLabel = new QLabel(QStringLiteral("🐾 PixelCat"), this);
    m_titleLabel->setStyleSheet(
        QStringLiteral("color: %1; font-size: 13px; font-weight: 700;").arg(NoctaliaTheme::TextPrimary));
    m_focusBadge = new QLabel(this);
    m_focusBadge->setStyleSheet(
        QStringLiteral("background: %1; color: %2; border-radius: 8px; padding: 2px 9px; font-size: 11px; font-weight: 600;")
            .arg(NoctaliaTheme::PrimaryContainer, NoctaliaTheme::Primary));
    headerRow->addWidget(m_titleLabel);
    headerRow->addStretch();
    headerRow->addWidget(m_focusBadge);
    outer->addLayout(headerRow);

    // Focus card
    auto *focusBox = new QWidget(this);
    focusBox->setObjectName("focusBox");
    auto *focusLayout = new QVBoxLayout(focusBox);
    focusLayout->setContentsMargins(12, 9, 12, 9);
    focusLayout->setSpacing(7);

    m_focusDetail = new QLabel(this);
    m_focusDetail->setWordWrap(true);
    m_focusDetail->setStyleSheet(
        QStringLiteral("color: %1; font-size: 12px;").arg(NoctaliaTheme::TextSecondary));
    focusLayout->addWidget(m_focusDetail);

    m_focusPrimaryBtn = new QPushButton(this);
    m_focusPrimaryBtn->setCursor(Qt::PointingHandCursor);
    m_focusPrimaryBtn->setObjectName("primaryBtn");
    connect(m_focusPrimaryBtn, &QPushButton::clicked, this, [this]() {
        if (!m_focus->isActive()) {
            m_focus->startStudy();
            hide();
        } else {
            m_focus->togglePause();
        }
    });
    focusLayout->addWidget(m_focusPrimaryBtn);

    m_focusSubRow = new QWidget(focusBox);
    auto *subLayout = new QHBoxLayout(m_focusSubRow);
    subLayout->setContentsMargins(0, 0, 0, 0);
    subLayout->setSpacing(6);
    m_focusSkipBtn = new QPushButton(QStringLiteral("⏭ 切阶段"), m_focusSubRow);
    m_focusStopBtn = new QPushButton(QStringLiteral("⏹ 结束专注"), m_focusSubRow);
    m_focusSkipBtn->setCursor(Qt::PointingHandCursor);
    m_focusStopBtn->setCursor(Qt::PointingHandCursor);
    m_focusSkipBtn->setObjectName("smallBtn");
    m_focusStopBtn->setObjectName("dangerSmallBtn");
    connect(m_focusSkipBtn, &QPushButton::clicked, m_focus, &FocusManager::skipPhase);
    connect(m_focusStopBtn, &QPushButton::clicked, m_focus, &FocusManager::stop);
    subLayout->addWidget(m_focusSkipBtn);
    subLayout->addWidget(m_focusStopBtn);
    focusLayout->addWidget(m_focusSubRow);
    outer->addWidget(focusBox);

    // MPRIS Media bar (auto-hidden when no player active)
    m_mediaBox = new QWidget(this);
    m_mediaBox->setObjectName("focusBox");
    auto *mediaLay = new QVBoxLayout(m_mediaBox);
    mediaLay->setContentsMargins(10, 7, 10, 7);
    mediaLay->setSpacing(5);

    m_mediaLabel = new QLabel(m_mediaBox);
    m_mediaLabel->setStyleSheet(
        QStringLiteral("color: %1; font-size: 11px; font-weight: 600;").arg(NoctaliaTheme::Primary));
    mediaLay->addWidget(m_mediaLabel);

    auto *mediaBtns = new QHBoxLayout();
    mediaBtns->setSpacing(6);
    auto *prevBtn = new QPushButton(QStringLiteral("⏮"), m_mediaBox);
    m_mediaPlayBtn = new QPushButton(QStringLiteral("⏯"), m_mediaBox);
    auto *nextBtn = new QPushButton(QStringLiteral("⏭"), m_mediaBox);
    for (auto *b : {prevBtn, m_mediaPlayBtn, nextBtn}) {
        b->setCursor(Qt::PointingHandCursor);
        b->setObjectName("smallBtn");
        mediaBtns->addWidget(b);
    }
    if (m_media) {
        connect(prevBtn, &QPushButton::clicked, m_media, &MediaController::prevTrack);
        connect(m_mediaPlayBtn, &QPushButton::clicked, m_media, &MediaController::playPause);
        connect(nextBtn, &QPushButton::clicked, m_media, &MediaController::nextTrack);
    }
    mediaLay->addLayout(mediaBtns);
    m_mediaBox->setVisible(false);
    outer->addWidget(m_mediaBox);

    auto makeBtn = [this](const QString &text, const QString &objName = "smallBtn") {
        auto *btn = new QPushButton(text, this);
        btn->setCursor(Qt::PointingHandCursor);
        btn->setObjectName(objName);
        return btn;
    };

    // Quick tiling / utility grid (3 columns x 2 rows -> compact vertical height)
    auto *grid = new QGridLayout();
    grid->setSpacing(5);

    auto *shotWinBtn = makeBtn(QStringLiteral("📷 截当前窗"));
    auto *shotRegBtn = makeBtn(QStringLiteral("✂ 区域截图"));
    auto *noteBtn    = makeBtn(QStringLiteral("📌 便签"));
    auto *kickBtn    = makeBtn(QStringLiteral("🥾 踢暂存"));
    auto *seamBtn    = makeBtn(QStringLiteral("🧱 爬缝"));
    auto *splitBtn   = makeBtn(QStringLiteral("👐 推分屏"));

    connect(shotWinBtn, &QPushButton::clicked, this, [this]() { hide(); emit screenshotWindowRequested(); });
    connect(shotRegBtn, &QPushButton::clicked, this, [this]() { hide(); emit screenshotRegionRequested(); });
    connect(noteBtn,    &QPushButton::clicked, this, [this]() { hide(); emit editStickyNoteRequested(); });
    connect(kickBtn,    &QPushButton::clicked, this, [this]() { hide(); emit kickScratchpadRequested(); });
    connect(seamBtn,    &QPushButton::clicked, this, [this]() { hide(); emit climbSeamRequested(); });
    connect(splitBtn,   &QPushButton::clicked, this, [this]() { hide(); emit pushSplitRequested(); });

    grid->addWidget(shotWinBtn, 0, 0);
    grid->addWidget(shotRegBtn, 0, 1);
    grid->addWidget(noteBtn,    0, 2);
    grid->addWidget(kickBtn,    1, 0);
    grid->addWidget(seamBtn,    1, 1);
    grid->addWidget(splitBtn,   1, 2);
    outer->addLayout(grid);

    // Core actions
    auto *settingsBtn = makeBtn(QStringLiteral("⚙   配置窗口"), "menuBtn");
    connect(settingsBtn, &QPushButton::clicked, this, [this]() {
        hide();
        emit openSettingsRequested();
    });
    outer->addWidget(settingsBtn);

    auto *bottomRow = new QHBoxLayout();
    bottomRow->setSpacing(6);
    auto *summonBtn = makeBtn(QStringLiteral("➕ 召唤"), "smallBtn");
    auto *stopBtn = makeBtn(QStringLiteral("关闭桌宠"), "dangerSmallBtn");
    auto *closeBtn = makeBtn(QStringLiteral("收起"), "smallBtn");
    connect(summonBtn, &QPushButton::clicked, this, [this]() {
        hide();
        emit summonRequested(m_currentProto);
    });
    connect(stopBtn, &QPushButton::clicked, this, [this]() {
        hide();
        emit stopAllRequested();
    });
    connect(closeBtn, &QPushButton::clicked, this, &QWidget::hide);
    bottomRow->addWidget(summonBtn);
    bottomRow->addWidget(stopBtn);
    bottomRow->addWidget(closeBtn);
    outer->addLayout(bottomRow);

    applyTheme();

    connect(NoctaliaTheme::watcher(), &NoctaliaTheme::ThemeWatcher::themeChanged,
            this, &BubbleMenuWidget::applyTheme);
    connect(m_focus, &FocusManager::stateChanged, this, &BubbleMenuWidget::refreshFocusUi);
    connect(m_focus, &FocusManager::settingsChanged, this, &BubbleMenuWidget::refreshFocusUi);
    if (m_media) {
        connect(m_media, &MediaController::mediaChanged, this, &BubbleMenuWidget::refreshMediaUi);
    }
    refreshFocusUi();
    refreshMediaUi();
}

void BubbleMenuWidget::applyTheme() {
    m_titleLabel->setStyleSheet(
        QStringLiteral("color: %1; font-size: 13px; font-weight: 700;").arg(NoctaliaTheme::TextPrimary));
    m_focusBadge->setStyleSheet(
        QStringLiteral("background: %1; color: %2; border-radius: 8px; padding: 2px 9px; font-size: 11px; font-weight: 600;")
            .arg(NoctaliaTheme::PrimaryContainer, NoctaliaTheme::Primary));
    m_focusDetail->setStyleSheet(
        QStringLiteral("color: %1; font-size: 12px;").arg(NoctaliaTheme::TextSecondary));
    m_mediaLabel->setStyleSheet(
        QStringLiteral("color: %1; font-size: 11px; font-weight: 600;").arg(NoctaliaTheme::Primary));

    const QColor d = NoctaliaTheme::dangerColor();
    const QString dangerBg = QStringLiteral("rgba(%1, %2, %3, 0.14)").arg(d.red()).arg(d.green()).arg(d.blue());
    const QString dangerBd = QStringLiteral("rgba(%1, %2, %3, 0.35)").arg(d.red()).arg(d.green()).arg(d.blue());

    setStyleSheet(QStringLiteral(R"(
        QWidget#focusBox {
            background: %1;
            border: 1px solid %2;
            border-radius: 12px;
        }
        QPushButton#primaryBtn {
            background: %3;
            color: %4;
            border: none;
            border-radius: 10px;
            padding: 8px 12px;
            font-size: 12px;
            font-weight: 700;
        }
        QPushButton#primaryBtn:hover {
            background: %5;
        }
        QPushButton#menuBtn {
            background: %1;
            color: %6;
            border: 1px solid %2;
            border-radius: 10px;
            padding: 7px 12px;
            text-align: left;
            font-size: 12px;
            font-weight: 500;
        }
        QPushButton#menuBtn:hover {
            background: %7;
            border-color: %3;
        }
        QPushButton#smallBtn {
            background: %1;
            color: %6;
            border: 1px solid %2;
            border-radius: 9px;
            padding: 6px 8px;
            font-size: 11px;
        }
        QPushButton#smallBtn:hover {
            background: %7;
            border-color: %3;
        }
        QPushButton#dangerSmallBtn {
            background: %9;
            color: %8;
            border: 1px solid %10;
            border-radius: 9px;
            padding: 6px 8px;
            font-size: 11px;
        }
        QPushButton#dangerSmallBtn:hover {
            background: %8;
            color: %4;
        }
    )").arg(
        NoctaliaTheme::SurfaceContainer,
        NoctaliaTheme::Border,
        NoctaliaTheme::Primary,
        NoctaliaTheme::OnPrimary,
        NoctaliaTheme::PrimaryHover,
        NoctaliaTheme::TextPrimary,
        NoctaliaTheme::SurfaceHover,
        NoctaliaTheme::Danger,
        dangerBg,
        dangerBd));

    update();
}

void BubbleMenuWidget::refreshMediaUi() {
    if (!m_media || !m_media->hasPlayer()) {
        m_mediaBox->setVisible(false);
        adjustSize();
        return;
    }
    m_mediaBox->setVisible(true);
    QString summary = m_media->summary();
    if (summary.size() > 28) summary = summary.left(27) + QStringLiteral("…");
    m_mediaLabel->setText(
        QStringLiteral("%1 %2")
            .arg(m_media->isPlaying() ? QStringLiteral("🎵") : QStringLiteral("⏸"))
            .arg(summary));
    m_mediaPlayBtn->setText(m_media->isPlaying() ? QStringLiteral("⏸ 暂停") : QStringLiteral("▶ 播放"));
    adjustSize();
}

void BubbleMenuWidget::refreshFocusUi() {
    if (!m_focus->isActive()) {
        m_focusBadge->setText(QStringLiteral("待机"));
        m_focusDetail->setText(
            QStringLiteral("🎯 专注模式：%1 分钟学习 / %2 分钟休息")
                .arg(m_focus->studyMinutes())
                .arg(m_focus->breakMinutes()));
        m_focusPrimaryBtn->setText(
            QStringLiteral("▶  开始专注 (%1m / %2m)")
                .arg(m_focus->studyMinutes())
                .arg(m_focus->breakMinutes()));
        m_focusSubRow->setVisible(false);
    } else {
        const bool isStudy = (m_focus->phase() == FocusManager::Phase::Study);
        m_focusBadge->setText(QStringLiteral("%1 %2")
                                  .arg(isStudy ? QStringLiteral("📖") : QStringLiteral("☕"))
                                  .arg(m_focus->formattedTime()));
        m_focusDetail->setText(
            QStringLiteral("%1 · 第 %2 轮")
                .arg(m_focus->phaseTitle())
                .arg(m_focus->completedCycles() + 1));
        m_focusPrimaryBtn->setText(m_focus->isRunning()
                                       ? QStringLiteral("⏸  暂停专注")
                                       : QStringLiteral("▶  继续专注"));
        m_focusSubRow->setVisible(true);
    }
    adjustSize();
}

void BubbleMenuWidget::positionLayer(const QString &outputName, int outX, int outY,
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
    int top = topY - h - 10;
    if (top < 12) {
        top = topY + 146;
        arrowBottom = false;
    }
    // Always clamp inside the actual target monitor height so menu is never clipped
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
        if (auto *layerWin = LayerShellQt::Window::get(win)) {
            if (initialShow) {
                layerWin->setWantsToBeOnActiveScreen(false);
                if (targetScreen) {
                    layerWin->setScreen(targetScreen);
                }
                layerWin->setLayer(LayerShellQt::Window::LayerOverlay);
                layerWin->setAnchors(
                    LayerShellQt::Window::Anchors(LayerShellQt::Window::AnchorTop) |
                    LayerShellQt::Window::AnchorLeft);
                layerWin->setExclusiveZone(-1);
                layerWin->setKeyboardInteractivity(
                    LayerShellQt::Window::KeyboardInteractivityNone);
                layerWin->setActivateOnShow(false);
                layerWin->setScope(QStringLiteral("wl-shimeji-menu"));
            }
            layerWin->setMargins(QMargins(left, top, 0, 0));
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

void BubbleMenuWidget::toggleOrShowAt(uint32_t mascotId, const QString &prototypeName,
                                      const QString &outputName, int outX, int outY,
                                      int anchorX, int topY, int screenW, int screenH) {
    if (isVisible() && m_mascotId == mascotId) {
        hide();
        return;
    }

    m_mascotId = mascotId;
    if (!prototypeName.isEmpty()) {
        m_currentProto = prototypeName;
        m_titleLabel->setText(QStringLiteral("🐾 %1").arg(m_currentProto));
    }
    refreshFocusUi();
    refreshMediaUi();
    adjustSize();

    if (isVisible()) {
        hide();
    }

    m_lastLeft = -1;
    m_lastTop = -1;
    positionLayer(outputName, outX, outY, anchorX, topY, screenW, screenH, true);
    show();
    update();
}

void BubbleMenuWidget::followMascot(uint32_t mascotId, const QString &outputName, int outX, int outY,
                                    int anchorX, int topY, int screenW, int screenH) {
    if (!isVisible() || m_mascotId != mascotId) {
        return;
    }
    positionLayer(outputName, outX, outY, anchorX, topY, screenW, screenH, false);
}

void BubbleMenuWidget::paintEvent(QPaintEvent *) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);

    const int tailH = 9;
    const QRectF bubbleRect = m_arrowAtBottom
                                  ? QRectF(1.5, 1.5, width() - 3.0, height() - tailH - 3.0)
                                  : QRectF(1.5, tailH + 1.5, width() - 3.0, height() - tailH - 3.0);

    QPainterPath path;
    path.addRoundedRect(bubbleRect, 15, 15);

    const qreal cx = width() / 2.0;
    QPainterPath tail;
    if (m_arrowAtBottom) {
        const qreal by = bubbleRect.bottom();
        tail.moveTo(cx - 8, by - 1);
        tail.lineTo(cx, by + tailH);
        tail.lineTo(cx + 8, by - 1);
        tail.closeSubpath();
    } else {
        const qreal ty = bubbleRect.top();
        tail.moveTo(cx - 8, ty + 1);
        tail.lineTo(cx, ty - tailH);
        tail.lineTo(cx + 8, ty + 1);
        tail.closeSubpath();
    }
    path = path.united(tail);

    p.setBrush(NoctaliaTheme::bgColor(242));
    p.setPen(QPen(NoctaliaTheme::borderColor(210), 1.4));
    p.drawPath(path);
}

void BubbleMenuWidget::keyPressEvent(QKeyEvent *event) {
    if (event->key() == Qt::Key_Escape) {
        hide();
        return;
    }
    QWidget::keyPressEvent(event);
}
