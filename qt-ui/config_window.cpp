#include "config_window.h"
#include "focus_manager.h"
#include "gpu_monitor.h"
#include "shimeji_bridge.h"
#include "theme.h"
#include "umbriel_controller.h"

#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QMessageBox>
#include <QScrollArea>
#include <QVBoxLayout>

ConfigWindow::ConfigWindow(FocusManager *focus, UmbrielController *umbriel,
                           GpuMonitor *gpu, QWidget *parent)
    : QDialog(parent), m_focus(focus), m_umbriel(umbriel), m_gpu(gpu) {
    setWindowTitle(QStringLiteral("设置 · wl_shimeji"));
    resize(860, 620);

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    // Top bar (matching Noctalia Settings header)
    auto *topBar = new QWidget(this);
    topBar->setObjectName("topBar");
    auto *topLayout = new QHBoxLayout(topBar);
    topLayout->setContentsMargins(20, 14, 18, 12);
    topLayout->setSpacing(14);

    auto *titleLbl = new QLabel(QStringLiteral("设置"), topBar);
    titleLbl->setStyleSheet(
        QStringLiteral("color: %1; font-size: 16px; font-weight: 700;").arg(NoctaliaTheme::TextPrimary));

    m_searchInput = new QLineEdit(topBar);
    m_searchInput->setObjectName("searchInput");
    m_searchInput->setPlaceholderText(QStringLiteral("搜索设置..."));
    m_searchInput->setFixedWidth(280);
    connect(m_searchInput, &QLineEdit::textChanged, this, &ConfigWindow::onSearchChanged);

    auto *applyAllBtn = new QPushButton(QStringLiteral("保存并应用"), topBar);
    applyAllBtn->setObjectName("primaryPillBtn");
    applyAllBtn->setCursor(Qt::PointingHandCursor);
    connect(applyAllBtn, &QPushButton::clicked, this, [this]() {
        onSaveShimejiConfig();
        onSaveFocusConfig();
        onSaveUmbrielConfig();
        onSaveBeszelConfig();
    });

    auto *stopBtn = new QPushButton(QStringLiteral("关闭桌宠"), topBar);
    stopBtn->setObjectName("outlinedBtn");
    stopBtn->setCursor(Qt::PointingHandCursor);
    connect(stopBtn, &QPushButton::clicked, this, [this]() {
        QString err;
        if (!ShimejiBridge::stopOverlay(&err)) {
            QMessageBox::warning(this, QStringLiteral("提示"), err);
        }
    });

    auto *closeX = new QPushButton(QStringLiteral("✕"), topBar);
    closeX->setObjectName("iconCloseBtn");
    closeX->setCursor(Qt::PointingHandCursor);
    closeX->setFixedSize(30, 30);
    connect(closeX, &QPushButton::clicked, this, &QWidget::hide);

    topLayout->addWidget(titleLbl);
    topLayout->addSpacing(8);
    topLayout->addWidget(m_searchInput);
    topLayout->addStretch();
    topLayout->addWidget(stopBtn);
    topLayout->addWidget(applyAllBtn);
    topLayout->addWidget(closeX);
    root->addWidget(topBar);

    // Body: Left sidebar + vertical divider + Right stacked content
    auto *body = new QWidget(this);
    auto *bodyLayout = new QHBoxLayout(body);
    bodyLayout->setContentsMargins(0, 0, 0, 0);
    bodyLayout->setSpacing(0);

    auto *sidebar = new QWidget(body);
    sidebar->setObjectName("sidebar");
    sidebar->setFixedWidth(204);
    auto *sideLayout = new QVBoxLayout(sidebar);
    sideLayout->setContentsMargins(14, 12, 14, 16);
    sideLayout->setSpacing(6);

    const QStringList navItems = {
        QStringLiteral("🐾   桌宠外观"),
        QStringLiteral("🧲   物理与交互"),
        QStringLiteral("🎯   专注模式"),
        QStringLiteral("🧩   窗口与联动"),
        QStringLiteral("🖼   形象与 PNG"),
    };

    for (int i = 0; i < navItems.size(); ++i) {
        auto *btn = new QPushButton(navItems[i], sidebar);
        btn->setCheckable(true);
        btn->setCursor(Qt::PointingHandCursor);
        btn->setProperty("navBtn", true);
        connect(btn, &QPushButton::clicked, this, [this, i]() { selectNav(i); });
        m_navButtons.append(btn);
        sideLayout->addWidget(btn);
    }
    sideLayout->addStretch();

    m_petStatusLabel = new QLabel(sidebar);
    m_petStatusLabel->setWordWrap(true);
    m_petStatusLabel->setStyleSheet(
        QStringLiteral("color: %1; font-size: 11px; padding: 6px;").arg(NoctaliaTheme::TextSecondary));
    sideLayout->addWidget(m_petStatusLabel);

    auto *divider = new QFrame(body);
    divider->setFrameShape(QFrame::VLine);
    divider->setStyleSheet(QStringLiteral("color: %1; background: %1;").arg(NoctaliaTheme::BorderSubtle));
    divider->setFixedWidth(1);

    m_stack = new QStackedWidget(body);
    m_stack->addWidget(buildAppearancePage());
    m_stack->addWidget(buildPhysicsPage());
    m_stack->addWidget(buildFocusPage());
    m_stack->addWidget(buildWindowIntegrationPage());
    m_stack->addWidget(buildMascotsPage());

    bodyLayout->addWidget(sidebar);
    bodyLayout->addWidget(divider);
    bodyLayout->addWidget(m_stack, 1);
    root->addWidget(body, 1);

    applyTheme();

    connect(NoctaliaTheme::watcher(), &NoctaliaTheme::ThemeWatcher::themeChanged,
            this, &ConfigWindow::applyTheme);
    connect(m_focus, &FocusManager::stateChanged, this, &ConfigWindow::refreshFocusSummary);
    connect(m_umbriel, &UmbrielController::activeWindowChanged, this, [this](const ActiveWindowInfo &win) {
        if (!m_activeWinLabel) return;
        m_activeWinLabel->setText(
            QStringLiteral("当前焦点窗口：%1  ·  %2  (%3×%4)")
                .arg(win.appId, win.title.left(34))
                .arg(win.rect.width())
                .arg(win.rect.height()));
    });
    connect(m_umbriel, &UmbrielController::stickyNotesChanged, this, &ConfigWindow::reloadStickyNotes);
    if (m_gpu) {
        connect(m_gpu, &GpuMonitor::statsChanged, this, &ConfigWindow::refreshBeszelStatus);
    }
    selectNav(0);
    reloadAll();
}

void ConfigWindow::applyTheme() {
    setStyleSheet(QStringLiteral(R"(
        QDialog {
            background-color: %1;
            color: %2;
        }
        QWidget#topBar, QWidget#sidebar {
            background-color: %1;
        }
        QScrollArea, QScrollArea > QWidget > QWidget {
            background-color: transparent;
            border: none;
        }
        QLineEdit#searchInput, QLineEdit#settingInput {
            background-color: %3;
            color: %2;
            border: 1px solid %4;
            border-radius: 9px;
            padding: 6px 12px;
            font-size: 12px;
        }
        QLineEdit#searchInput:focus, QLineEdit#settingInput:focus {
            border-color: %5;
        }
        QPushButton[navBtn="true"] {
            background: transparent;
            color: %2;
            border: none;
            border-radius: 10px;
            padding: 9px 14px;
            text-align: left;
            font-size: 13px;
            font-weight: 500;
        }
        QPushButton[navBtn="true"]:hover {
            background: %6;
        }
        QPushButton[navBtn="true"]:checked {
            background: %5;
            color: %7;
            font-weight: 700;
        }
        QFrame#noctaliaCard {
            background-color: %8;
            border: 1px solid %4;
            border-radius: 14px;
        }
        QFrame#noctaliaSegmentBox {
            background-color: %3;
            border: 1px solid %4;
            border-radius: 10px;
        }
        QPushButton[segmentBtn="true"] {
            background: transparent;
            color: %2;
            border: none;
            border-radius: 7px;
            padding: 5px 12px;
            font-size: 12px;
            font-weight: 500;
        }
        QPushButton[segmentBtn="true"]:hover {
            background: %6;
        }
        QPushButton[segmentBtn="true"]:checked {
            background: %5;
            color: %7;
            font-weight: 700;
        }
        QPushButton#primaryPillBtn {
            background: %5;
            color: %7;
            border: none;
            border-radius: 9px;
            padding: 7px 16px;
            font-size: 12px;
            font-weight: 700;
        }
        QPushButton#primaryPillBtn:hover {
            background: %9;
        }
        QPushButton#outlinedBtn {
            background: %3;
            color: %2;
            border: 1px solid %4;
            border-radius: 9px;
            padding: 7px 14px;
            font-size: 12px;
        }
        QPushButton#outlinedBtn:hover {
            background: %6;
            border-color: %5;
        }
        QPushButton#iconCloseBtn {
            background: %3;
            color: %10;
            border: 1px solid %4;
            border-radius: 8px;
            font-size: 13px;
        }
        QPushButton#iconCloseBtn:hover {
            background: %6;
            color: %2;
        }
        QSpinBox, QDoubleSpinBox {
            background: %3;
            color: %2;
            border: 1px solid %4;
            border-radius: 8px;
            padding: 5px 10px;
            min-width: 96px;
            font-size: 12px;
        }
        QSpinBox:focus, QDoubleSpinBox:focus {
            border-color: %5;
        }
        QListWidget {
            background: %3;
            color: %2;
            border: 1px solid %4;
            border-radius: 10px;
            padding: 6px;
            font-size: 13px;
        }
        QListWidget::item {
            padding: 8px 10px;
            border-radius: 8px;
        }
        QListWidget::item:selected {
            background: %5;
            color: %7;
            font-weight: 700;
        }
        QScrollBar:vertical {
            background: transparent;
            width: 6px;
            margin: 4px 2px;
        }
        QScrollBar::handle:vertical {
            background: %4;
            border-radius: 3px;
            min-height: 24px;
        }
        QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical {
            height: 0px;
        }
    )").arg(
        NoctaliaTheme::Bg,
        NoctaliaTheme::TextPrimary,
        NoctaliaTheme::SurfaceContainer,
        NoctaliaTheme::Border,
        NoctaliaTheme::Primary,
        NoctaliaTheme::SurfaceHover,
        NoctaliaTheme::OnPrimary,
        NoctaliaTheme::Surface,
        NoctaliaTheme::PrimaryHover,
        NoctaliaTheme::TextSecondary));
    update();
}

QWidget *ConfigWindow::wrapPage(const QString &title, const QList<NoctaliaCard *> &cards, QWidget *extraFooter) {
    auto *scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);

    auto *container = new QWidget(scroll);
    auto *layout = new QVBoxLayout(container);
    layout->setContentsMargins(24, 16, 24, 24);
    layout->setSpacing(14);

    auto *hdr = new QLabel(title, container);
    hdr->setStyleSheet(
        QStringLiteral("color: %1; font-size: 18px; font-weight: 700; padding-bottom: 4px;")
            .arg(NoctaliaTheme::TextPrimary));
    layout->addWidget(hdr);

    for (auto *card : cards) {
        m_allCards.append(card);
        layout->addWidget(card);
    }
    if (extraFooter) {
        layout->addWidget(extraFooter);
    }
    layout->addStretch();

    scroll->setWidget(container);
    return scroll;
}

QWidget *ConfigWindow::buildAppearancePage() {
    auto *card1 = new NoctaliaCard(QStringLiteral("渲染与显示"), this);

    m_scaleSpin = new QDoubleSpinBox(card1);
    m_scaleSpin->setRange(-1.0, 5.0);
    m_scaleSpin->setSingleStep(0.1);
    m_scaleSpin->setDecimals(2);
    card1->addRow(new NoctaliaSettingRow(
        QStringLiteral("缩放倍率"),
        QStringLiteral("设置桌宠显示倍率，-1.00 表示使用默认自动缩放"),
        m_scaleSpin, card1));

    m_opacitySpin = new QDoubleSpinBox(card1);
    m_opacitySpin->setRange(-1.0, 1.0);
    m_opacitySpin->setSingleStep(0.05);
    m_opacitySpin->setDecimals(2);
    card1->addRow(new NoctaliaSettingRow(
        QStringLiteral("不透明度"),
        QStringLiteral("-1.00 为默认完全不透明，0.10 ~ 1.00 自定义透明度"),
        m_opacitySpin, card1));

    m_layerSeg = new NoctaliaSegmentedControl(
        {"overlay", "top", "bottom", "background"}, card1);
    card1->addRow(new NoctaliaSettingRow(
        QStringLiteral("Wayland 图层"),
        QStringLiteral("控制 wlr-layer-shell 层级；overlay 置顶显示在所有窗口上方"),
        m_layerSeg, card1));

    auto *card2 = new NoctaliaCard(QStringLiteral("流畅度与上限"), this);

    auto *interpBox = new QWidget(card2);
    auto *interpLay = new QHBoxLayout(interpBox);
    interpLay->setContentsMargins(0, 0, 0, 0);
    interpLay->setSpacing(8);
    m_interpSeg = new NoctaliaSegmentedControl(
        {QStringLiteral("关闭"), QStringLiteral("跟随刷新率"), QStringLiteral("60 FPS"), QStringLiteral("120 FPS")},
        interpBox);
    m_interpSpin = new QSpinBox(interpBox);
    m_interpSpin->setRange(-1, 240);
    connect(m_interpSeg, &NoctaliaSegmentedControl::currentIndexChanged, this, [this](int idx) {
        static const int presets[] = {0, -1, 60, 120};
        if (idx >= 0 && idx < 4) m_interpSpin->setValue(presets[idx]);
    });
    interpLay->addWidget(m_interpSeg);
    interpLay->addWidget(m_interpSpin);
    card2->addRow(new NoctaliaSettingRow(
        QStringLiteral("移动插值帧率"),
        QStringLiteral("开启后抛掷与移动轨迹更丝滑（-1 自动匹配显示器刷新率）"),
        interpBox, card2));

    m_limitSpin = new QSpinBox(card2);
    m_limitSpin->setRange(1, 2048);
    card2->addRow(new NoctaliaSettingRow(
        QStringLiteral("最大桌宠数量"),
        QStringLiteral("限制同屏可同时存在的桌宠上限"),
        m_limitSpin, card2));

    return wrapPage(QStringLiteral("🐾  桌宠外观"), {card1, card2});
}

QWidget *ConfigWindow::buildPhysicsPage() {
    auto *card1 = new NoctaliaCard(QStringLiteral("拖拽与惯性交互"), this);

    m_draggingSwitch = new NoctaliaSwitch(card1);
    card1->addRow(new NoctaliaSettingRow(
        QStringLiteral("允许鼠标拎起与抛掷"),
        QStringLiteral("支持按点击点精准拎起，松手附带真实抛掷惯性、撞墙反弹与地面滑行"),
        m_draggingSwitch, card1));

    m_cursorSwitch = new NoctaliaSwitch(card1);
    card1->addRow(new NoctaliaSettingRow(
        QStringLiteral("跟踪鼠标位置"),
        QStringLiteral("允许桌宠感知光标位置以触发互动行为"),
        m_cursorSwitch, card1));

    m_breedingSwitch = new NoctaliaSwitch(card1);
    card1->addRow(new NoctaliaSettingRow(
        QStringLiteral("允许分裂繁殖"),
        QStringLiteral("允许桌宠按行为脚本自动繁殖新实例"),
        m_breedingSwitch, card1));

    m_affordancesSwitch = new NoctaliaSwitch(card1);
    card1->addRow(new NoctaliaSettingRow(
        QStringLiteral("启用多桌宠互动"),
        QStringLiteral("允许同屏多只桌宠之间互相发现并互动"),
        m_affordancesSwitch, card1));

    m_dismissAnimSwitch = new NoctaliaSwitch(card1);
    card1->addRow(new NoctaliaSettingRow(
        QStringLiteral("启用消失动画"),
        QStringLiteral("取消桌宠时播放淡出或退出动画"),
        m_dismissAnimSwitch, card1));

    auto *card2 = new NoctaliaCard(QStringLiteral("多屏与输入设备"), this);

    m_dragMultiSwitch = new NoctaliaSwitch(card2);
    card2->addRow(new NoctaliaSettingRow(
        QStringLiteral("跨屏拖拽"),
        QStringLiteral("允许将桌宠从一个显示器拖拽到另一个显示器"),
        m_dragMultiSwitch, card2));

    m_throwMultiSwitch = new NoctaliaSwitch(card2);
    card2->addRow(new NoctaliaSettingRow(
        QStringLiteral("跨屏抛掷"),
        QStringLiteral("允许抛掷桌宠飞越显示器边界"),
        m_throwMultiSwitch, card2));

    m_unifiedSwitch = new NoctaliaSwitch(card2);
    card2->addRow(new NoctaliaSettingRow(
        QStringLiteral("合并多屏空间"),
        QStringLiteral("将所有显示器视为统一的连续工作区域"),
        m_unifiedSwitch, card2));

    m_tabletsSwitch = new NoctaliaSwitch(card2);
    card2->addRow(new NoctaliaSettingRow(
        QStringLiteral("数位板支持 (tablet-v2)"),
        QStringLiteral("启用 Wayland 数位板压感笔输入事件"),
        m_tabletsSwitch, card2));

    return wrapPage(QStringLiteral("🧲  物理与交互"), {card1, card2});
}

QWidget *ConfigWindow::buildFocusPage() {
    auto *liveCard = new NoctaliaCard(QStringLiteral("当前专注状态"), this);

    m_focusLiveLabel = new QLabel(liveCard);
    m_focusLiveLabel->setStyleSheet(
        QStringLiteral("color: %1; font-size: 14px; font-weight: 700;").arg(NoctaliaTheme::Primary));
    liveCard->addWidget(m_focusLiveLabel);

    auto *ctrlWrap = new QWidget(liveCard);
    auto *ctrlRow = new QHBoxLayout(ctrlWrap);
    ctrlRow->setContentsMargins(0, 4, 0, 0);
    ctrlRow->setSpacing(8);

    auto *startBtn = new QPushButton(QStringLiteral("▶  开始学习"), ctrlWrap);
    startBtn->setObjectName("primaryPillBtn");
    startBtn->setCursor(Qt::PointingHandCursor);
    auto *pauseBtn = new QPushButton(QStringLiteral("⏸ 暂停 / 继续"), ctrlWrap);
    pauseBtn->setObjectName("outlinedBtn");
    pauseBtn->setCursor(Qt::PointingHandCursor);
    auto *skipBtn = new QPushButton(QStringLiteral("⏭ 切阶段"), ctrlWrap);
    skipBtn->setObjectName("outlinedBtn");
    skipBtn->setCursor(Qt::PointingHandCursor);
    auto *stopBtn = new QPushButton(QStringLiteral("⏹ 结束"), ctrlWrap);
    stopBtn->setObjectName("outlinedBtn");
    stopBtn->setCursor(Qt::PointingHandCursor);

    connect(startBtn, &QPushButton::clicked, m_focus, &FocusManager::startStudy);
    connect(pauseBtn, &QPushButton::clicked, m_focus, &FocusManager::togglePause);
    connect(skipBtn, &QPushButton::clicked, m_focus, &FocusManager::skipPhase);
    connect(stopBtn, &QPushButton::clicked, m_focus, &FocusManager::stop);

    ctrlRow->addWidget(startBtn);
    ctrlRow->addWidget(pauseBtn);
    ctrlRow->addWidget(skipBtn);
    ctrlRow->addWidget(stopBtn);
    ctrlRow->addStretch();
    liveCard->addWidget(ctrlWrap);

    auto *paramCard = new NoctaliaCard(QStringLiteral("专注节奏（默认 50 分钟学习 / 10 分钟休息）"), this);

    m_studySpin = new QSpinBox(paramCard);
    m_studySpin->setRange(1, 180);
    m_studySpin->setSuffix(QStringLiteral(" 分钟"));
    paramCard->addRow(new NoctaliaSettingRow(
        QStringLiteral("学习时长"),
        QStringLiteral("每轮专注学习的持续时间，默认 50 分钟"),
        m_studySpin, paramCard));

    m_breakSpin = new QSpinBox(paramCard);
    m_breakSpin->setRange(1, 60);
    m_breakSpin->setSuffix(QStringLiteral(" 分钟"));
    paramCard->addRow(new NoctaliaSettingRow(
        QStringLiteral("休息时长"),
        QStringLiteral("每轮学习结束后的放松时间，默认 10 分钟"),
        m_breakSpin, paramCard));

    m_cornerSeg = new NoctaliaSegmentedControl(
        {QStringLiteral("右上"), QStringLiteral("左上"), QStringLiteral("右下"), QStringLiteral("左下")},
        paramCard);
    paramCard->addRow(new NoctaliaSettingRow(
        QStringLiteral("倒计时胶囊位置"),
        QStringLiteral("专注模式开启后悬浮倒计时胶囊停靠的屏幕角落"),
        m_cornerSeg, paramCard));

    m_autoLoopSwitch = new NoctaliaSwitch(paramCard);
    paramCard->addRow(new NoctaliaSettingRow(
        QStringLiteral("自动循环下一轮"),
        QStringLiteral("10 分钟休息结束后自动开始新一轮 50 分钟学习"),
        m_autoLoopSwitch, paramCard));

    m_notifySwitch = new NoctaliaSwitch(paramCard);
    paramCard->addRow(new NoctaliaSettingRow(
        QStringLiteral("阶段切换系统通知"),
        QStringLiteral("学习与休息切换时通过 notify-send 推送桌面提醒"),
        m_notifySwitch, paramCard));

    auto *presetBtn = new QPushButton(QStringLiteral("恢复 50/10 默认"), paramCard);
    presetBtn->setObjectName("outlinedBtn");
    presetBtn->setCursor(Qt::PointingHandCursor);
    connect(presetBtn, &QPushButton::clicked, this, [this]() {
        m_studySpin->setValue(50);
        m_breakSpin->setValue(10);
        onSaveFocusConfig();
    });
    paramCard->addRow(new NoctaliaSettingRow(
        QStringLiteral("快速重置"),
        QStringLiteral("一键恢复经典的 50 分钟学习 / 10 分钟休息节奏"),
        presetBtn, paramCard));

    return wrapPage(QStringLiteral("🎯  专注模式"), {liveCard, paramCard});
}

QWidget *ConfigWindow::buildWindowIntegrationPage() {
    auto *beszelCard = new NoctaliaCard(QStringLiteral("🖥 Beszel 探针（工作站 GPU 温度 / 显存监控）"), this);

    m_beszelEnableSwitch = new NoctaliaSwitch(beszelCard);
    beszelCard->addRow(new NoctaliaSettingRow(
        QStringLiteral("启用 Beszel GPU 监控与高温提醒"),
        QStringLiteral("直接通过 Beszel Hub API 拉取工作站 GPU 负载、功耗、温度与显存曲线"),
        m_beszelEnableSwitch, beszelCard));

    m_gpuWidgetSwitch = new NoctaliaSwitch(beszelCard);
    beszelCard->addRow(new NoctaliaSettingRow(
        QStringLiteral("显示桌面独立 GPU 监控方块"),
        QStringLiteral("实时展示 GPU 负载、功耗、温度与显存（折线/柱状图切换 + 拖拽）"),
        m_gpuWidgetSwitch, beszelCard));

    m_cpuWidgetSwitch = new NoctaliaSwitch(beszelCard);
    beszelCard->addRow(new NoctaliaSettingRow(
        QStringLiteral("显示桌面独立 CPU / 内存监控方块"),
        QStringLiteral("实时展示工作站 CPU 负载、温度与内存（可与 GPU 方块互相弹性碰撞）"),
        m_cpuWidgetSwitch, beszelCard));

    m_gpuBumpSwitch = new NoctaliaSwitch(beszelCard);
    beszelCard->addRow(new NoctaliaSettingRow(
        QStringLiteral("允许桌宠推撞监控方块互动"),
        QStringLiteral("PixelCat 路过会撞飞方块并带物理弹跳，空闲时还会偶尔主动跑去推它一下"),
        m_gpuBumpSwitch, beszelCard));

    m_beszelUrlEdit = new QLineEdit(beszelCard);
    m_beszelUrlEdit->setObjectName("settingInput");
    m_beszelUrlEdit->setMinimumWidth(290);
    m_beszelUrlEdit->setPlaceholderText(QStringLiteral("https://beszel.example.com"));
    beszelCard->addRow(new NoctaliaSettingRow(
        QStringLiteral("Beszel Hub 地址"),
        QStringLiteral("你的 Beszel 面板访问地址（包含 https:// 或 http://）"),
        m_beszelUrlEdit, beszelCard));

    m_beszelEmailEdit = new QLineEdit(beszelCard);
    m_beszelEmailEdit->setObjectName("settingInput");
    m_beszelEmailEdit->setMinimumWidth(290);
    m_beszelEmailEdit->setPlaceholderText(QStringLiteral("name@example.com"));
    beszelCard->addRow(new NoctaliaSettingRow(
        QStringLiteral("登录邮箱 / 账号"),
        QStringLiteral("Beszel 登录使用的邮箱或用户名"),
        m_beszelEmailEdit, beszelCard));

    auto *passWrap = new QWidget(beszelCard);
    auto *passRow = new QHBoxLayout(passWrap);
    passRow->setContentsMargins(0, 0, 0, 0);
    passRow->setSpacing(6);
    m_beszelPassEdit = new QLineEdit(passWrap);
    m_beszelPassEdit->setObjectName("settingInput");
    m_beszelPassEdit->setMinimumWidth(246);
    m_beszelPassEdit->setEchoMode(QLineEdit::Password);
    m_beszelPassEdit->setPlaceholderText(QStringLiteral("输入 Beszel 登录密码"));
    auto *peekBtn = new QPushButton(QStringLiteral("👁"), passWrap);
    peekBtn->setObjectName("outlinedBtn");
    peekBtn->setCheckable(true);
    peekBtn->setFixedWidth(38);
    peekBtn->setCursor(Qt::PointingHandCursor);
    peekBtn->setToolTip(QStringLiteral("显示/隐藏密码"));
    connect(peekBtn, &QPushButton::toggled, this, [this](bool show) {
        m_beszelPassEdit->setEchoMode(show ? QLineEdit::Normal : QLineEdit::Password);
    });
    passRow->addWidget(m_beszelPassEdit);
    passRow->addWidget(peekBtn);
    beszelCard->addRow(new NoctaliaSettingRow(
        QStringLiteral("登录密码"),
        QStringLiteral("仅保存在本机 600 权限配置文件中（~/.config/wl_shimeji/wl_shimeji_qt.conf）"),
        passWrap, beszelCard));

    m_beszelSystemEdit = new QLineEdit(beszelCard);
    m_beszelSystemEdit->setObjectName("settingInput");
    m_beszelSystemEdit->setMinimumWidth(290);
    m_beszelSystemEdit->setPlaceholderText(QStringLiteral("留空自动匹配带 GPU 的在线主机"));
    beszelCard->addRow(new NoctaliaSettingRow(
        QStringLiteral("目标客户端名称"),
        QStringLiteral("Beszel 面板里显示的客户端名称，留空则自动选择在线的 GPU 主机"),
        m_beszelSystemEdit, beszelCard));

    auto *beszelBtnWrap = new QWidget(beszelCard);
    auto *beszelBtnRow = new QHBoxLayout(beszelBtnWrap);
    beszelBtnRow->setContentsMargins(0, 4, 0, 0);
    beszelBtnRow->setSpacing(10);
    auto *beszelSaveBtn = new QPushButton(QStringLiteral("🔗 保存并测试连接"), beszelBtnWrap);
    beszelSaveBtn->setObjectName("primaryPillBtn");
    beszelSaveBtn->setCursor(Qt::PointingHandCursor);
    connect(beszelSaveBtn, &QPushButton::clicked, this, &ConfigWindow::onSaveBeszelConfig);

    auto *nudgeBtn = new QPushButton(QStringLiteral("🐾 让桌宠推一下"), beszelBtnWrap);
    nudgeBtn->setObjectName("outlinedBtn");
    nudgeBtn->setCursor(Qt::PointingHandCursor);
    connect(nudgeBtn, &QPushButton::clicked, this, &ConfigWindow::triggerGpuNudgeRequested);

    auto *resetPosBtn = new QPushButton(QStringLiteral("↩ 重置方块位置"), beszelBtnWrap);
    resetPosBtn->setObjectName("outlinedBtn");
    resetPosBtn->setCursor(Qt::PointingHandCursor);
    connect(resetPosBtn, &QPushButton::clicked, this, &ConfigWindow::resetGpuWidgetPosRequested);

    beszelBtnRow->addWidget(beszelSaveBtn, 0);
    beszelBtnRow->addWidget(nudgeBtn, 0);
    beszelBtnRow->addWidget(resetPosBtn, 0);
    beszelBtnRow->addStretch();
    beszelCard->addWidget(beszelBtnWrap);

    m_beszelStatusLabel = new QLabel(beszelCard);
    m_beszelStatusLabel->setWordWrap(true);
    m_beszelStatusLabel->setStyleSheet(
        QStringLiteral("color: %1; font-size: 12px;").arg(NoctaliaTheme::TextSecondary));
    beszelCard->addWidget(m_beszelStatusLabel);

    auto *antiCard = new NoctaliaCard(QStringLiteral("防摸鱼监督（50 分钟专注学习期）"), this);

    m_activeWinLabel = new QLabel(QStringLiteral("正在连接 Umbriel 合成器监听当前窗口..."), antiCard);
    m_activeWinLabel->setStyleSheet(
        QStringLiteral("color: %1; font-size: 12px; padding-bottom: 4px;").arg(NoctaliaTheme::Primary));
    antiCard->addWidget(m_activeWinLabel);

    m_antiDistractionSwitch = new NoctaliaSwitch(antiCard);
    antiCard->addRow(new NoctaliaSettingRow(
        QStringLiteral("启用防摸鱼提醒与窗口顶盯梢"),
        QStringLiteral("学习期间切到黑名单窗口时，桌宠立刻跳到窗口顶部盯着你并弹警告气泡"),
        m_antiDistractionSwitch, antiCard));

    m_blacklistEdit = new QLineEdit(antiCard);
    m_blacklistEdit->setObjectName("settingInput");
    m_blacklistEdit->setMinimumWidth(290);
    m_blacklistEdit->setPlaceholderText(QStringLiteral("wechat, bilibili, steam, youtube..."));
    antiCard->addRow(new NoctaliaSettingRow(
        QStringLiteral("摸鱼黑名单关键词"),
        QStringLiteral("逗号分隔，同时匹配应用 ID 与窗口标题（不区分大小写）"),
        m_blacklistEdit, antiCard));

    auto *appCard = new NoctaliaCard(QStringLiteral("按应用自动切换陪伴状态"), this);

    m_appAwareSwitch = new NoctaliaSwitch(appCard);
    appCard->addRow(new NoctaliaSettingRow(
        QStringLiteral("写代码安静陪伴 / 休息主动撒欢"),
        QStringLiteral("在代码编辑器或终端工作时趴在角落安静陪伴；进入 10 分钟休息时段自动出来撒欢"),
        m_appAwareSwitch, appCard));

    m_codingAppsEdit = new QLineEdit(appCard);
    m_codingAppsEdit->setObjectName("settingInput");
    m_codingAppsEdit->setMinimumWidth(290);
    m_codingAppsEdit->setPlaceholderText(QStringLiteral("antigravity, kitty, code, neovim..."));
    appCard->addRow(new NoctaliaSettingRow(
        QStringLiteral("写代码 / 终端应用关键词"),
        QStringLiteral("匹配这些应用时，桌宠自动进入角落安静陪伴模式"),
        m_codingAppsEdit, appCard));

    auto *fxCard = new NoctaliaCard(QStringLiteral("Umbriel 视觉特效联动"), this);

    m_effectsSwitch = new NoctaliaSwitch(fxCard);
    fxCard->addRow(new NoctaliaSettingRow(
        QStringLiteral("启用 Umbriel 边框与视觉联动"),
        QStringLiteral("通过 umbriel config 实时驱动聚焦窗口边框闪烁与变色（结束后自动还原）"),
        m_effectsSwitch, fxCard));

    m_impactEffectSwitch = new NoctaliaSwitch(fxCard);
    fxCard->addRow(new NoctaliaSettingRow(
        QStringLiteral("重砸边缘触发边框闪烁"),
        QStringLiteral("用力甩飞桌宠撞到屏幕边缘或落地时，窗口边框高亮闪烁一下"),
        m_impactEffectSwitch, fxCard));

    m_phaseEffectSwitch = new NoctaliaSwitch(fxCard);
    fxCard->addRow(new NoctaliaSettingRow(
        QStringLiteral("专注阶段切换 & 摸鱼红框警示"),
        QStringLiteral("开始学习闪淡紫、进入休息闪薄荷绿、摸鱼期间亮玫瑰红警示边框"),
        m_phaseEffectSwitch, fxCard));

    auto *testBtn = new QPushButton(QStringLiteral("✨ 测试边框特效脉冲"), fxCard);
    testBtn->setObjectName("outlinedBtn");
    testBtn->setCursor(Qt::PointingHandCursor);
    connect(testBtn, &QPushButton::clicked, m_umbriel, &UmbrielController::testEffectPulse);
    fxCard->addRow(new NoctaliaSettingRow(
        QStringLiteral("即时预览"),
        QStringLiteral("点击立即向 Umbriel 发送一次淡紫边框脉冲并自动还原"),
        testBtn, fxCard));

    auto *tilingCard = new NoctaliaCard(QStringLiteral("平铺式窗口地形、避让与聚光灯"), this);

    m_spotlightSwitch = new NoctaliaSwitch(tilingCard);
    tilingCard->addRow(new NoctaliaSettingRow(
        QStringLiteral("专注模式“聚光灯”压暗其他窗口"),
        QStringLiteral("50 分钟学习期间自动轻微压暗非焦点平铺窗口，休息或结束自动恢复"),
        m_spotlightSwitch, tilingCard));

    m_spotlightDimSpin = new QDoubleSpinBox(tilingCard);
    m_spotlightDimSpin->setRange(0.05, 0.70);
    m_spotlightDimSpin->setSingleStep(0.05);
    m_spotlightDimSpin->setDecimals(2);
    tilingCard->addRow(new NoctaliaSettingRow(
        QStringLiteral("非焦点窗口压暗程度"),
        QStringLiteral("0.20 ~ 0.35 观感最柔和，对应 Umbriel 的 animation.dim_unfocused.dim"),
        m_spotlightDimSpin, tilingCard));

    m_smartDodgeSwitch = new NoctaliaSwitch(tilingCard);
    tilingCard->addRow(new NoctaliaSettingRow(
        QStringLiteral("智能避让鼠标（防遮挡按钮）"),
        QStringLiteral("桌宠在角落安静陪伴时，鼠标悬停超过 0.3 秒会自动跳开让出角落按钮"),
        m_smartDodgeSwitch, tilingCard));

    m_splitPrankSwitch = new NoctaliaSwitch(tilingCard);
    tilingCard->addRow(new NoctaliaSettingRow(
        QStringLiteral("平铺分屏线“推一下”整活"),
        QStringLiteral("非学习时段有左右分屏时，偶尔跑到分屏缝把比例推歪一点（可一键还原）"),
        m_splitPrankSwitch, tilingCard));

    m_mediaDanceSwitch = new NoctaliaSwitch(tilingCard);
    tilingCard->addRow(new NoctaliaSettingRow(
        QStringLiteral("听歌 / 媒体播放同步摇摆 (MPRIS)"),
        QStringLiteral("通过 playerctl 检测到音乐或视频播放时自动切到节拍摇摆动作"),
        m_mediaDanceSwitch, tilingCard));

    auto *tilingActionsWrap = new QWidget(tilingCard);
    auto *tilingActionsRow = new QHBoxLayout(tilingActionsWrap);
    tilingActionsRow->setContentsMargins(0, 4, 0, 0);
    tilingActionsRow->setSpacing(8);
    auto *seamBtn = new QPushButton(QStringLiteral("🧱 爬分屏缝"), tilingActionsWrap);
    auto *pushBtn = new QPushButton(QStringLiteral("👐 推分屏线"), tilingActionsWrap);
    auto *restBtn = new QPushButton(QStringLiteral("↩ 还原 50/50"), tilingActionsWrap);
    for (auto *b : {seamBtn, pushBtn, restBtn}) {
        b->setObjectName("outlinedBtn");
        b->setCursor(Qt::PointingHandCursor);
        tilingActionsRow->addWidget(b);
    }
    tilingActionsRow->addStretch();
    connect(seamBtn, &QPushButton::clicked, m_umbriel, &UmbrielController::climbTilingSeam);
    connect(pushBtn, &QPushButton::clicked, m_umbriel, &UmbrielController::pushSplitLine);
    connect(restBtn, &QPushButton::clicked, m_umbriel, &UmbrielController::restoreSplitLine);
    tilingCard->addWidget(tilingActionsWrap);

    auto *notesCard = new NoctaliaCard(QStringLiteral("绑定窗口的随身便利贴"), this);
    m_notesList = new QListWidget(notesCard);
    m_notesList->setMaximumHeight(130);
    notesCard->addWidget(m_notesList);

    auto *noteBtnsWrap = new QWidget(notesCard);
    auto *noteBtnsRow = new QHBoxLayout(noteBtnsWrap);
    noteBtnsRow->setContentsMargins(0, 4, 0, 0);
    noteBtnsRow->setSpacing(8);
    auto *addNoteBtn = new QPushButton(QStringLiteral("📌 添加 / 编辑便签"), noteBtnsWrap);
    addNoteBtn->setObjectName("primaryPillBtn");
    addNoteBtn->setCursor(Qt::PointingHandCursor);
    auto *delNoteBtn = new QPushButton(QStringLiteral("删除选中"), noteBtnsWrap);
    delNoteBtn->setObjectName("outlinedBtn");
    delNoteBtn->setCursor(Qt::PointingHandCursor);
    connect(addNoteBtn, &QPushButton::clicked, this, [this]() {
        const QString defApp = m_umbriel->currentWindow().valid
                                   ? m_umbriel->currentWindow().appId
                                   : QStringLiteral("kitty");
        bool ok1 = false;
        const QString app = QInputDialog::getText(
            this, QStringLiteral("绑定窗口便利贴"),
            QStringLiteral("应用 ID（如 kitty / microsoft-edge / wechat）："),
            QLineEdit::Normal, defApp, &ok1);
        if (!ok1 || app.trimmed().isEmpty()) return;
        bool ok2 = false;
        const QString txt = QInputDialog::getText(
            this, QStringLiteral("便利贴内容"),
            QStringLiteral("切到「%1」时桌宠举出的提示内容（留空删除）：").arg(app),
            QLineEdit::Normal, m_umbriel->noteForApp(app), &ok2);
        if (ok2) {
            m_umbriel->setNoteForApp(app, txt);
        }
    });
    connect(delNoteBtn, &QPushButton::clicked, this, [this]() {
        if (auto *it = m_notesList->currentItem()) {
            const QString app = it->data(Qt::UserRole).toString();
            m_umbriel->setNoteForApp(app, QString());
        }
    });
    noteBtnsRow->addWidget(addNoteBtn);
    noteBtnsRow->addWidget(delNoteBtn);
    noteBtnsRow->addStretch();
    notesCard->addWidget(noteBtnsWrap);

    return wrapPage(QStringLiteral("🧩  窗口与联动"), {beszelCard, antiCard, appCard, tilingCard, fxCard, notesCard});
}

QWidget *ConfigWindow::buildMascotsPage() {
    auto *card = new NoctaliaCard(QStringLiteral("已导入的桌宠原型"), this);

    m_protoList = new QListWidget(card);
    m_protoList->setMinimumHeight(180);
    connect(m_protoList, &QListWidget::itemDoubleClicked, this, &ConfigWindow::onSummonSelected);
    card->addWidget(m_protoList);

    auto *btnWrap = new QWidget(card);
    auto *btnRow = new QHBoxLayout(btnWrap);
    btnRow->setContentsMargins(0, 6, 0, 0);
    btnRow->setSpacing(8);

    auto *summonBtn = new QPushButton(QStringLiteral("✨ 召唤选中"), btnWrap);
    summonBtn->setObjectName("primaryPillBtn");
    summonBtn->setCursor(Qt::PointingHandCursor);
    auto *refreshBtn = new QPushButton(QStringLiteral("刷新列表"), btnWrap);
    refreshBtn->setObjectName("outlinedBtn");
    refreshBtn->setCursor(Qt::PointingHandCursor);
    connect(summonBtn, &QPushButton::clicked, this, &ConfigWindow::onSummonSelected);
    connect(refreshBtn, &QPushButton::clicked, this, &ConfigWindow::reloadPrototypes);
    btnRow->addWidget(summonBtn);
    btnRow->addWidget(refreshBtn);
    btnRow->addStretch();
    card->addWidget(btnWrap);

    auto *importCard = new NoctaliaCard(QStringLiteral("导入自定义 PNG / 图包"), this);

    auto *pngBtn = new QPushButton(QStringLiteral("选择 PNG 图片..."), importCard);
    pngBtn->setObjectName("outlinedBtn");
    pngBtn->setCursor(Qt::PointingHandCursor);
    connect(pngBtn, &QPushButton::clicked, this, &ConfigWindow::onImportPng);
    importCard->addRow(new NoctaliaSettingRow(
        QStringLiteral("单张 PNG 一键生成桌宠"),
        QStringLiteral("自动镜像左右帧并套用抛掷惯性物理模板，直接打包导入"),
        pngBtn, importCard));

    auto *zipBtn = new QPushButton(QStringLiteral("选择 ZIP / .wlshm..."), importCard);
    zipBtn->setObjectName("outlinedBtn");
    zipBtn->setCursor(Qt::PointingHandCursor);
    connect(zipBtn, &QPushButton::clicked, this, &ConfigWindow::onImportArchive);
    importCard->addRow(new NoctaliaSettingRow(
        QStringLiteral("导入 Shimeji-EE 图包"),
        QStringLiteral("支持标准 Shimeji .zip 压缩包或已转换的 .wlshm 原型文件"),
        zipBtn, importCard));

    m_mascotStatusLabel = new QLabel(importCard);
    m_mascotStatusLabel->setStyleSheet(
        QStringLiteral("color: %1; font-size: 12px;").arg(NoctaliaTheme::Success));
    importCard->addWidget(m_mascotStatusLabel);

    return wrapPage(QStringLiteral("🖼  形象与 PNG"), {card, importCard});
}

void ConfigWindow::selectNav(int index) {
    if (index < 0 || index >= m_navButtons.size()) return;
    for (int i = 0; i < m_navButtons.size(); ++i) {
        m_navButtons[i]->setChecked(i == index);
    }
    m_stack->setCurrentIndex(index);
}

void ConfigWindow::onSearchChanged(const QString &query) {
    const QString q = query.trimmed();
    for (auto *card : m_allCards) {
        card->applyFilter(q);
    }
}

void ConfigWindow::reloadAll() {
    QString err;
    const ShimejiConfig cfg = ShimejiBridge::loadConfig(&err);
    m_scaleSpin->setValue(cfg.mascotScale);
    m_opacitySpin->setValue(cfg.opacity);
    m_interpSpin->setValue(cfg.interpolationFramerate);
    if (cfg.interpolationFramerate == 0) m_interpSeg->setCurrentIndex(0);
    else if (cfg.interpolationFramerate == -1) m_interpSeg->setCurrentIndex(1);
    else if (cfg.interpolationFramerate == 60) m_interpSeg->setCurrentIndex(2);
    else if (cfg.interpolationFramerate == 120) m_interpSeg->setCurrentIndex(3);

    m_limitSpin->setValue(cfg.mascotLimit);
    const QStringList layers = {"overlay", "top", "bottom", "background"};
    int lidx = layers.indexOf(cfg.shellLayer);
    if (lidx >= 0) m_layerSeg->setCurrentIndex(lidx);

    m_draggingSwitch->setChecked(cfg.dragging);
    m_breedingSwitch->setChecked(cfg.breeding);
    m_cursorSwitch->setChecked(cfg.cursorPosition);
    m_dragMultiSwitch->setChecked(cfg.allowDraggingMultihead);
    m_throwMultiSwitch->setChecked(cfg.allowThrowingMultihead);
    m_unifiedSwitch->setChecked(cfg.unifiedOutputs);
    m_dismissAnimSwitch->setChecked(cfg.dismissAnimations);
    m_affordancesSwitch->setChecked(cfg.affordances);
    m_tabletsSwitch->setChecked(cfg.tabletsEnabled);

    if (!err.isEmpty()) {
        m_petStatusLabel->setText(QStringLiteral("提示: %1").arg(err));
    } else {
        m_petStatusLabel->setText(QStringLiteral("已同步 wl_shimeji 实时配置"));
    }

    m_studySpin->setValue(m_focus->studyMinutes());
    m_breakSpin->setValue(m_focus->breakMinutes());
    m_autoLoopSwitch->setChecked(m_focus->autoLoop());
    m_notifySwitch->setChecked(m_focus->notifyEnabled());
    m_cornerSeg->setCurrentIndex(static_cast<int>(m_focus->pillCorner()));
    refreshFocusSummary();

    m_antiDistractionSwitch->setChecked(m_umbriel->antiDistractionEnabled());
    m_blacklistEdit->setText(m_umbriel->blacklistText());
    m_appAwareSwitch->setChecked(m_umbriel->appAwareEnabled());
    m_codingAppsEdit->setText(m_umbriel->codingAppsText());
    m_effectsSwitch->setChecked(m_umbriel->effectsEnabled());
    m_impactEffectSwitch->setChecked(m_umbriel->impactEffectEnabled());
    m_phaseEffectSwitch->setChecked(m_umbriel->phaseEffectEnabled());
    m_spotlightSwitch->setChecked(m_umbriel->spotlightEnabled());
    m_spotlightDimSpin->setValue(m_umbriel->spotlightDim());
    m_smartDodgeSwitch->setChecked(m_umbriel->smartDodgeEnabled());
    m_splitPrankSwitch->setChecked(m_umbriel->splitPrankEnabled());
    m_mediaDanceSwitch->setChecked(m_umbriel->mediaDanceEnabled());
    reloadStickyNotes();
    if (m_umbriel->currentWindow().valid) {
        const auto &win = m_umbriel->currentWindow();
        m_activeWinLabel->setText(
            QStringLiteral("当前焦点窗口：%1  ·  %2  (%3×%4)")
                .arg(win.appId, win.title.left(34))
                .arg(win.rect.width())
                .arg(win.rect.height()));
    }

    if (m_gpu && m_beszelEnableSwitch) {
        m_beszelEnableSwitch->setChecked(m_gpu->enabled());
        m_gpuWidgetSwitch->setChecked(m_gpu->widgetVisible());
        m_cpuWidgetSwitch->setChecked(m_gpu->cpuWidgetVisible());
        m_gpuBumpSwitch->setChecked(m_gpu->bumpEnabled());
        m_beszelUrlEdit->setText(m_gpu->hubUrl());
        m_beszelEmailEdit->setText(m_gpu->email());
        m_beszelPassEdit->setText(m_gpu->password());
        m_beszelSystemEdit->setText(m_gpu->systemName());
        refreshBeszelStatus();
    }

    reloadPrototypes();
}

void ConfigWindow::reloadPrototypes() {
    m_protoList->clear();
    QString err;
    const QStringList list = ShimejiBridge::listPrototypes(&err);
    m_protoList->addItems(list);
    if (m_protoList->count() > 0) {
        m_protoList->setCurrentRow(0);
    }
    if (!err.isEmpty()) {
        m_mascotStatusLabel->setStyleSheet(
            QStringLiteral("color: %1; font-size: 12px;").arg(NoctaliaTheme::Danger));
        m_mascotStatusLabel->setText(err);
    } else {
        m_mascotStatusLabel->setStyleSheet(
            QStringLiteral("color: %1; font-size: 12px;").arg(NoctaliaTheme::Success));
        m_mascotStatusLabel->setText(QStringLiteral("共找到 %1 个桌宠原型").arg(list.size()));
    }
}

void ConfigWindow::onSaveShimejiConfig() {
    ShimejiConfig cfg;
    cfg.mascotScale = m_scaleSpin->value();
    cfg.opacity = m_opacitySpin->value();
    cfg.interpolationFramerate = m_interpSpin->value();
    cfg.mascotLimit = m_limitSpin->value();
    cfg.shellLayer = m_layerSeg->currentText();
    cfg.dragging = m_draggingSwitch->isChecked();
    cfg.breeding = m_breedingSwitch->isChecked();
    cfg.cursorPosition = m_cursorSwitch->isChecked();
    cfg.allowDraggingMultihead = m_dragMultiSwitch->isChecked();
    cfg.allowThrowingMultihead = m_throwMultiSwitch->isChecked();
    cfg.unifiedOutputs = m_unifiedSwitch->isChecked();
    cfg.dismissAnimations = m_dismissAnimSwitch->isChecked();
    cfg.affordances = m_affordancesSwitch->isChecked();
    cfg.tabletsEnabled = m_tabletsSwitch->isChecked();

    QString err;
    if (ShimejiBridge::saveConfig(cfg, &err)) {
        m_petStatusLabel->setStyleSheet(
            QStringLiteral("color: %1; font-size: 11px; padding: 6px;").arg(NoctaliaTheme::Success));
        m_petStatusLabel->setText(QStringLiteral("✓ 已保存并实时生效"));
    } else {
        m_petStatusLabel->setStyleSheet(
            QStringLiteral("color: %1; font-size: 11px; padding: 6px;").arg(NoctaliaTheme::Danger));
        m_petStatusLabel->setText(QStringLiteral("保存失败: %1").arg(err));
    }
}

void ConfigWindow::onSaveFocusConfig() {
    m_focus->setStudyMinutes(m_studySpin->value());
    m_focus->setBreakMinutes(m_breakSpin->value());
    m_focus->setAutoLoop(m_autoLoopSwitch->isChecked());
    m_focus->setNotifyEnabled(m_notifySwitch->isChecked());
    m_focus->setPillCorner(static_cast<FocusManager::PillCorner>(m_cornerSeg->currentIndex()));
    refreshFocusSummary();
}

void ConfigWindow::reloadStickyNotes() {
    if (!m_notesList) return;
    m_notesList->clear();
    const auto notes = m_umbriel->stickyNotes();
    for (auto it = notes.cbegin(); it != notes.cend(); ++it) {
        auto *item = new QListWidgetItem(
            QStringLiteral("📌 [%1]  %2").arg(it.key(), it.value()), m_notesList);
        item->setData(Qt::UserRole, it.key());
    }
}

void ConfigWindow::onSaveUmbrielConfig() {
    m_umbriel->setAntiDistractionEnabled(m_antiDistractionSwitch->isChecked());
    m_umbriel->setBlacklistText(m_blacklistEdit->text());
    m_umbriel->setAppAwareEnabled(m_appAwareSwitch->isChecked());
    m_umbriel->setCodingAppsText(m_codingAppsEdit->text());
    m_umbriel->setEffectsEnabled(m_effectsSwitch->isChecked());
    m_umbriel->setImpactEffectEnabled(m_impactEffectSwitch->isChecked());
    m_umbriel->setPhaseEffectEnabled(m_phaseEffectSwitch->isChecked());
    m_umbriel->setSpotlightEnabled(m_spotlightSwitch->isChecked());
    m_umbriel->setSpotlightDim(m_spotlightDimSpin->value());
    m_umbriel->setSmartDodgeEnabled(m_smartDodgeSwitch->isChecked());
    m_umbriel->setSplitPrankEnabled(m_splitPrankSwitch->isChecked());
    m_umbriel->setMediaDanceEnabled(m_mediaDanceSwitch->isChecked());
}

void ConfigWindow::refreshFocusSummary() {
    if (!m_focusLiveLabel) return;
    if (!m_focus->isActive()) {
        m_focusLiveLabel->setText(
            QStringLiteral("待机中 · 下次启动将进行 %1 分钟学习 / %2 分钟休息")
                .arg(m_focus->studyMinutes())
                .arg(m_focus->breakMinutes()));
    } else {
        m_focusLiveLabel->setText(
            QStringLiteral("%1 · 剩余 %2（已完成 %3 轮）")
                .arg(m_focus->phaseTitle())
                .arg(m_focus->formattedTime())
                .arg(m_focus->completedCycles()));
    }
}

void ConfigWindow::onSummonSelected() {
    auto *item = m_protoList->currentItem();
    if (!item) return;
    QString err;
    if (ShimejiBridge::summonMascot(item->text(), &err)) {
        m_mascotStatusLabel->setStyleSheet(
            QStringLiteral("color: %1; font-size: 12px;").arg(NoctaliaTheme::Success));
        m_mascotStatusLabel->setText(QStringLiteral("✓ 已召唤 %1").arg(item->text()));
    } else {
        m_mascotStatusLabel->setStyleSheet(
            QStringLiteral("color: %1; font-size: 12px;").arg(NoctaliaTheme::Danger));
        m_mascotStatusLabel->setText(QStringLiteral("召唤失败: %1").arg(err));
    }
}

void ConfigWindow::onImportPng() {
    const QString path = QFileDialog::getOpenFileName(
        this, QStringLiteral("选择 PNG 形象图片"), QDir::homePath(),
        QStringLiteral("PNG 图片 (*.png)"));
    if (path.isEmpty()) return;

    const QString defaultName = QFileInfo(path).baseName();
    bool ok = false;
    const QString name = QInputDialog::getText(
        this, QStringLiteral("命名新桌宠"),
        QStringLiteral("请输入桌宠英文/数字名称："),
        QLineEdit::Normal, defaultName, &ok);
    if (!ok || name.trimmed().isEmpty()) return;

    QString err;
    if (ShimejiBridge::importSinglePng(path, name, &err)) {
        reloadPrototypes();
        m_mascotStatusLabel->setStyleSheet(
            QStringLiteral("color: %1; font-size: 12px;").arg(NoctaliaTheme::Success));
        m_mascotStatusLabel->setText(QStringLiteral("✓ 已导入 PNG 桌宠: %1").arg(name));
    } else {
        QMessageBox::warning(this, QStringLiteral("导入失败"), err);
    }
}

void ConfigWindow::onImportArchive() {
    const QString path = QFileDialog::getOpenFileName(
        this, QStringLiteral("选择 Shimeji ZIP 或 .wlshm 文件"), QDir::homePath(),
        QStringLiteral("Shimeji 包 (*.zip *.wlshm);;所有文件 (*)"));
    if (path.isEmpty()) return;

    QString err;
    if (ShimejiBridge::importArchive(path, &err)) {
        reloadPrototypes();
        m_mascotStatusLabel->setStyleSheet(
            QStringLiteral("color: %1; font-size: 12px;").arg(NoctaliaTheme::Success));
        m_mascotStatusLabel->setText(QStringLiteral("✓ 导入成功！"));
    } else {
        QMessageBox::warning(this, QStringLiteral("导入失败"), err);
    }
}

void ConfigWindow::openIntegrationsTab() {
    selectNav(3);
}

void ConfigWindow::onSaveBeszelConfig() {
    if (!m_gpu || !m_beszelEnableSwitch) return;
    m_gpu->setConfig(
        m_beszelEnableSwitch->isChecked(),
        m_beszelUrlEdit->text(),
        m_beszelEmailEdit->text(),
        m_beszelPassEdit->text(),
        m_beszelSystemEdit->text(),
        m_gpuWidgetSwitch->isChecked(),
        m_cpuWidgetSwitch->isChecked(),
        m_gpuBumpSwitch->isChecked());
    refreshBeszelStatus();
}

void ConfigWindow::refreshBeszelStatus() {
    if (!m_gpu || !m_beszelStatusLabel) return;
    const QString txt = m_gpu->statusText();
    QString col = NoctaliaTheme::TextSecondary;
    if (m_gpu->online()) {
        col = NoctaliaTheme::Success;
    } else if (txt.startsWith(QStringLiteral("❌")) || txt.startsWith(QStringLiteral("⚠"))) {
        col = NoctaliaTheme::Danger;
    } else if (txt.contains(QStringLiteral("正在连接"))) {
        col = NoctaliaTheme::Primary;
    }
    m_beszelStatusLabel->setStyleSheet(QStringLiteral("color: %1; font-size: 12px;").arg(col));
    m_beszelStatusLabel->setText(txt);
}
