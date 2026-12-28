#include "focus_pill.h"
#include "focus_manager.h"
#include "theme.h"

#include <LayerShellQt/Window>
#include <QHBoxLayout>
#include <QPainter>
#include <QVBoxLayout>
#include <QWindow>

FocusPillWidget::FocusPillWidget(FocusManager *focus, QWidget *parent)
    : QWidget(parent), m_focus(focus) {
    setWindowFlags(Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::Tool);
    setAttribute(Qt::WA_TranslucentBackground, true);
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

    connect(m_focus, &FocusManager::stateChanged, this, &FocusPillWidget::refresh);
    connect(m_focus, &FocusManager::settingsChanged, this, &FocusPillWidget::updateAnchor);
    refresh();
}

void FocusPillWidget::updateAnchor() {
    const bool wasVisible = isVisible();
    if (wasVisible) hide();

    winId();
    if (QWindow *win = windowHandle()) {
        if (auto *lw = LayerShellQt::Window::get(win)) {
            lw->setLayer(LayerShellQt::Window::LayerOverlay);
            lw->setExclusiveZone(-1);
            lw->setKeyboardInteractivity(LayerShellQt::Window::KeyboardInteractivityNone);
            lw->setActivateOnShow(false);
            lw->setScope(QStringLiteral("wl-shimeji-focus-pill"));

            LayerShellQt::Window::Anchors anchors;
            switch (m_focus->pillCorner()) {
            case FocusManager::PillCorner::TopLeft:
                anchors = LayerShellQt::Window::Anchors(LayerShellQt::Window::AnchorTop) | LayerShellQt::Window::AnchorLeft;
                break;
            case FocusManager::PillCorner::BottomRight:
                anchors = LayerShellQt::Window::Anchors(LayerShellQt::Window::AnchorBottom) | LayerShellQt::Window::AnchorRight;
                break;
            case FocusManager::PillCorner::BottomLeft:
                anchors = LayerShellQt::Window::Anchors(LayerShellQt::Window::AnchorBottom) | LayerShellQt::Window::AnchorLeft;
                break;
            case FocusManager::PillCorner::TopRight:
            default:
                anchors = LayerShellQt::Window::Anchors(LayerShellQt::Window::AnchorTop) | LayerShellQt::Window::AnchorRight;
                break;
            }
            lw->setAnchors(anchors);
            lw->setMargins(QMargins(20, 20, 20, 20));
        }
    }

    if (wasVisible && m_focus->isActive()) {
        show();
    }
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
        updateAnchor();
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
