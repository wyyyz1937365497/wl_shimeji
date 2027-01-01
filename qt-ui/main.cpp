#include "bubble_menu.h"
#include "config_window.h"
#include "focus_manager.h"
#include "focus_pill.h"
#include "gpu_monitor.h"
#include "gpu_widget.h"
#include "media_controller.h"
#include "pet_toast_bubble.h"
#include "shimeji_bridge.h"
#include "theme.h"
#include "umbriel_controller.h"

#include <QAction>
#include <QApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QHash>
#include <QIcon>
#include <QInputDialog>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMenu>
#include <QPainter>
#include <QPixmap>
#include <QSocketNotifier>
#include <QSystemTrayIcon>
#include <QTimer>

#include <cerrno>
#include <cstring>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

namespace {

QString socketPath() {
    QByteArray rt = qgetenv("XDG_RUNTIME_DIR");
    QString dir = rt.isEmpty() ? QStringLiteral("/tmp") : QString::fromUtf8(rt);
    return dir + "/wl-shimeji-qt.sock";
}

bool sendControlJson(const QByteArray &payload) {
    const QByteArray path = socketPath().toUtf8();
    int fd = socket(AF_UNIX, SOCK_DGRAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    if (fd < 0) return false;

    sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    std::strncpy(addr.sun_path, path.constData(), sizeof(addr.sun_path) - 1);

    ssize_t sent = sendto(fd, payload.constData(), payload.size(), MSG_DONTWAIT,
                          reinterpret_cast<sockaddr *>(&addr), sizeof(addr));
    close(fd);
    return sent > 0;
}

QIcon makeTrayIcon() {
    QPixmap pm(64, 64);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setBrush(NoctaliaTheme::primaryColor());
    p.setPen(QPen(QColor(NoctaliaTheme::Bg), 3));
    p.drawRoundedRect(6, 12, 52, 44, 16, 16);
    p.setBrush(QColor(NoctaliaTheme::Bg));
    p.drawEllipse(19, 26, 8, 8);
    p.drawEllipse(37, 26, 8, 8);
    return QIcon(pm);
}

} // namespace

int main(int argc, char *argv[]) {
    if (argc > 1) {
        QString arg = QString::fromUtf8(argv[1]);
        if (arg == "--settings") {
            if (sendControlJson(R"({"event":"open_settings"})")) return 0;
        } else if (arg == "--menu") {
            if (sendControlJson(R"({"event":"right_click","mascot_id":0,"prototype":"PixelCat","x":960,"y":540,"top_y":480,"screen_w":1920,"screen_h":1080})")) return 0;
        } else if (arg == "--focus") {
            if (sendControlJson(R"({"event":"toggle_focus"})")) return 0;
        } else if (arg == "--quit") {
            sendControlJson(R"({"event":"quit"})");
            return 0;
        }
    }

    if (argc == 1 && sendControlJson(R"({"event":"ping"})")) {
        return 0;
    }

    QApplication app(argc, argv);
    app.setApplicationName("wl-shimeji-qt");
    app.setQuitOnLastWindowClosed(false);

    // Load live Noctalia/wallpaper palette before building widgets
    NoctaliaTheme::reload();

    FocusManager focus;
    MediaController media;
    GpuMonitor gpu;
    UmbrielController umbriel(&focus, &media);
    BubbleMenuWidget menu(&focus, &media);
    FocusPillWidget pill(&focus);
    GpuWidget gpuWidget(&gpu, &focus, GpuWidget::BlockKind::Gpu);
    GpuWidget cpuWidget(&gpu, &focus, GpuWidget::BlockKind::Cpu);
    gpuWidget.setPeerBlock(&cpuWidget);
    cpuWidget.setPeerBlock(&gpuWidget);
    QHash<uint32_t, PetToastBubble *> toasts;
    ConfigWindow configWin(&focus, &umbriel, &gpu);

    QElapsedTimer gpuHotCooldown;
    QObject::connect(&gpu, &GpuMonitor::statsChanged, &app, [&]() {
        if (gpu.online() && gpu.tempC() >= 82) {
            if (!gpuHotCooldown.isValid() || gpuHotCooldown.elapsed() > 10 * 60 * 1000) {
                gpuHotCooldown.start();
                const QString name = gpu.gpuName().isEmpty() ? QStringLiteral("GPU") : gpu.gpuName();
                umbriel.showPrimaryToast(
                    QStringLiteral("🔥 工作站 %1 有点烫 (%2°C · %3W)！")
                        .arg(name)
                        .arg(gpu.tempC())
                        .arg(qRound(gpu.powerW())),
                    UmbrielController::ToastKind::Warning, 4500);
            }
        }
    });

    auto getOrCreateToast = [&](uint32_t mascotId) -> PetToastBubble * {
        if (auto *existing = toasts.value(mascotId, nullptr)) {
            return existing;
        }
        auto *b = new PetToastBubble(mascotId);
        QObject::connect(b, &PetToastBubble::pauseFocusRequested, &focus, &FocusManager::togglePause);
        QObject::connect(b, &PetToastBubble::kickScratchpadRequested, &umbriel, &UmbrielController::kickFocusedToScratchpad);
        QObject::connect(b, &PetToastBubble::restoreSplitRequested, &umbriel, &UmbrielController::restoreSplitLine);
        QObject::connect(b, &PetToastBubble::dismissedByUser, &umbriel, &UmbrielController::dismissDistractionAlert);
        toasts.insert(mascotId, b);
        return b;
    };

    auto hideAllToasts = [&]() {
        for (auto *b : std::as_const(toasts)) {
            if (b) b->hideToast();
        }
    };

    auto openSettings = [&]() {
        configWin.reloadAll();
        configWin.show();
        configWin.raise();
        configWin.activateWindow();
    };

    auto editStickyNote = [&]() {
        const QString appId = umbriel.currentWindow().valid
                                  ? umbriel.currentWindow().appId
                                  : QStringLiteral("kitty");
        QInputDialog dlg;
        dlg.setWindowTitle(QStringLiteral("📌 绑定窗口便利贴"));
        dlg.setLabelText(QStringLiteral("为窗口「%1」设置随身便利贴（留空删除）：").arg(appId));
        dlg.setTextValue(umbriel.noteForApp(appId));
        dlg.setStyleSheet(QStringLiteral(
            "QDialog { background: %1; color: %2; } "
            "QLabel { color: %2; } "
            "QLineEdit { background: %3; color: %2; border: 1px solid %4; border-radius: 8px; padding: 6px 10px; } "
            "QPushButton { background: %3; color: %2; border: 1px solid %4; border-radius: 8px; padding: 6px 14px; }")
                              .arg(NoctaliaTheme::Bg, NoctaliaTheme::TextPrimary,
                                   NoctaliaTheme::SurfaceContainer, NoctaliaTheme::Border));
        if (dlg.exec() == QDialog::Accepted) {
            umbriel.setNoteForApp(appId, dlg.textValue());
        }
    };

    QObject::connect(&menu, &BubbleMenuWidget::openSettingsRequested, openSettings);
    QObject::connect(&pill, &FocusPillWidget::openSettingsRequested, openSettings);
    auto openBeszelSettings = [&]() {
        configWin.openIntegrationsTab();
        openSettings();
    };
    auto onBumpToast = [&](uint32_t mascotId, const QString &text,
                           const QString &outputName, int outX, int outY,
                           int anchorX, int topY, int screenW, int screenH) {
        getOrCreateToast(mascotId)->showToast(
            text, UmbrielController::ToastKind::Prank, 2600, false, false, false,
            outputName, outX, outY, anchorX, topY, screenW, screenH);
    };
    QObject::connect(&gpuWidget, &GpuWidget::openSettingsRequested, openBeszelSettings);
    QObject::connect(&cpuWidget, &GpuWidget::openSettingsRequested, openBeszelSettings);
    QObject::connect(&gpuWidget, &GpuWidget::mascotBumpToastRequested, onBumpToast);
    QObject::connect(&cpuWidget, &GpuWidget::mascotBumpToastRequested, onBumpToast);
    QObject::connect(&gpuWidget, &GpuWidget::mascotNudgeRequested,
                     &umbriel, &UmbrielController::nudgeAtGlobalPoint);
    QObject::connect(&cpuWidget, &GpuWidget::mascotNudgeRequested,
                     &umbriel, &UmbrielController::nudgeAtGlobalPoint);
    QObject::connect(&configWin, &ConfigWindow::triggerGpuNudgeRequested, [&]() {
        if (gpuWidget.isVisible()) gpuWidget.triggerPlayfulMascotNudge();
        else if (cpuWidget.isVisible()) cpuWidget.triggerPlayfulMascotNudge();
    });
    QObject::connect(&configWin, &ConfigWindow::resetGpuWidgetPosRequested, [&]() {
        gpuWidget.resetPosition();
        cpuWidget.resetPosition();
    });
    QObject::connect(&menu, &BubbleMenuWidget::screenshotWindowRequested, &umbriel, &UmbrielController::screenshotWindow);
    QObject::connect(&menu, &BubbleMenuWidget::screenshotRegionRequested, &umbriel, &UmbrielController::screenshotRegion);
    QObject::connect(&menu, &BubbleMenuWidget::editStickyNoteRequested, editStickyNote);
    QObject::connect(&menu, &BubbleMenuWidget::kickScratchpadRequested, &umbriel, &UmbrielController::kickFocusedToScratchpad);
    QObject::connect(&menu, &BubbleMenuWidget::climbSeamRequested, &umbriel, &UmbrielController::climbTilingSeam);
    QObject::connect(&menu, &BubbleMenuWidget::pushSplitRequested, &umbriel, &UmbrielController::pushSplitLine);
    QObject::connect(&menu, &BubbleMenuWidget::summonRequested, [&](const QString &proto) {
        ShimejiBridge::summonMascot(proto.isEmpty() ? QStringLiteral("PixelCat") : proto);
    });
    QObject::connect(&menu, &BubbleMenuWidget::stopAllRequested, [&]() {
        menu.hide();
        hideAllToasts();
        umbriel.restoreUmbrielDefaults();
        ShimejiBridge::stopOverlay();
    });
    QObject::connect(&umbriel, &UmbrielController::toastRequested,
                     [&](uint32_t mascotId, const QString &text, UmbrielController::ToastKind kind,
                         int durationMs, bool showPauseBtn, bool showKickBtn, bool showRestoreSplitBtn,
                         const QString &outputName, int outX, int outY,
                         int anchorX, int topY, int screenW, int screenH) {
        getOrCreateToast(mascotId)->showToast(
            text, kind, durationMs, showPauseBtn, showKickBtn, showRestoreSplitBtn,
            outputName, outX, outY, anchorX, topY, screenW, screenH);
    });
    QObject::connect(&umbriel, &UmbrielController::hideToastRequested, [&](uint32_t mascotId) {
        if (auto *b = toasts.value(mascotId, nullptr)) {
            b->hideToast();
        }
    });
    QObject::connect(&umbriel, &UmbrielController::hideAllToastsRequested, hideAllToasts);

    if (QSystemTrayIcon::isSystemTrayAvailable()) {
        auto *tray = new QSystemTrayIcon(makeTrayIcon(), &app);
        tray->setToolTip(QStringLiteral("wl_shimeji Qt 桌宠助手"));
        auto *trayMenu = new QMenu();
        auto *actFocus = trayMenu->addAction(QStringLiteral("🎯 开始/暂停 专注模式 (50/10)"));
        auto *actGpuWidget = trayMenu->addAction(QStringLiteral("🖥 显示/隐藏 GPU 监控方块"));
        auto *actCpuWidget = trayMenu->addAction(QStringLiteral("🧠 显示/隐藏 CPU 监控方块"));
        auto *actSettings = trayMenu->addAction(QStringLiteral("⚙ 打开配置窗口"));
        auto *actSummon = trayMenu->addAction(QStringLiteral("🐾 召唤 PixelCat"));
        trayMenu->addSeparator();
        auto *actQuit = trayMenu->addAction(QStringLiteral("退出助手"));

        QObject::connect(actFocus, &QAction::triggered, &focus, &FocusManager::togglePause);
        QObject::connect(actGpuWidget, &QAction::triggered, &gpu, [&gpu]() {
            gpu.setWidgetVisible(!gpu.widgetVisible());
        });
        QObject::connect(actCpuWidget, &QAction::triggered, &gpu, [&gpu]() {
            gpu.setCpuWidgetVisible(!gpu.cpuWidgetVisible());
        });
        QObject::connect(actSettings, &QAction::triggered, openSettings);
        QObject::connect(actSummon, &QAction::triggered, []() {
            ShimejiBridge::summonMascot(QStringLiteral("PixelCat"));
        });
        QObject::connect(actQuit, &QAction::triggered, &app, &QApplication::quit);
        tray->setContextMenu(trayMenu);
        tray->show();
        QObject::connect(NoctaliaTheme::watcher(), &NoctaliaTheme::ThemeWatcher::themeChanged,
                         tray, [tray]() { tray->setIcon(makeTrayIcon()); });
    }

    const QByteArray sockPath = socketPath().toUtf8();
    unlink(sockPath.constData());
    int sockFd = socket(AF_UNIX, SOCK_DGRAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    if (sockFd >= 0) {
        sockaddr_un addr{};
        addr.sun_family = AF_UNIX;
        std::strncpy(addr.sun_path, sockPath.constData(), sizeof(addr.sun_path) - 1);
        if (bind(sockFd, reinterpret_cast<sockaddr *>(&addr), sizeof(addr)) == 0) {
            auto *notifier = new QSocketNotifier(sockFd, QSocketNotifier::Read, &app);
            QObject::connect(notifier, &QSocketNotifier::activated, [&]() {
                char buf[2048];
                while (true) {
                    ssize_t n = recv(sockFd, buf, sizeof(buf) - 1, MSG_DONTWAIT);
                    if (n <= 0) break;
                    buf[n] = '\0';
                    const QJsonDocument doc = QJsonDocument::fromJson(QByteArray(buf, n));
                    if (!doc.isObject()) continue;
                    const QJsonObject obj = doc.object();
                    const QString ev = obj.value("event").toString();

                    const QString outName = obj.value("output").toString();
                    const int outX = obj.value("out_x").toInt(0);
                    const int outY = obj.value("out_y").toInt(0);

                    if (ev == "right_click") {
                        const uint32_t id = static_cast<uint32_t>(obj.value("mascot_id").toInt(0));
                        umbriel.noteMascotSeen(id, outName, outX, outY);
                        const int topY = obj.contains("top_y")
                                             ? obj.value("top_y").toInt(480)
                                             : obj.value("y").toInt(540);
                        menu.toggleOrShowAt(
                            id,
                            obj.value("prototype").toString("PixelCat"),
                            outName, outX, outY,
                            obj.value("x").toInt(960),
                            topY,
                            obj.value("screen_w").toInt(1920),
                            obj.value("screen_h").toInt(1080));
                    } else if (ev == "mascot_move") {
                        const uint32_t id = static_cast<uint32_t>(obj.value("mascot_id").toInt(0));
                        umbriel.noteMascotSeen(id, outName, outX, outY);
                        const int topY = obj.contains("top_y")
                                             ? obj.value("top_y").toInt(480)
                                             : obj.value("y").toInt(540);
                        const int mx = obj.value("x").toInt(960);
                        const int sw = obj.value("screen_w").toInt(1920);
                        const int sh = obj.value("screen_h").toInt(1080);
                        const bool dragging = obj.value("dragging").toBool(false);
                        menu.followMascot(id, outName, outX, outY, mx, topY, sw, sh);
                        gpuWidget.onMascotMove(id, outName, outX, outY, mx, topY, sw, sh, dragging);
                        cpuWidget.onMascotMove(id, outName, outX, outY, mx, topY, sw, sh, dragging);
                        if (auto *b = toasts.value(id, nullptr)) {
                            b->followMascot(id, outName, outX, outY, mx, topY, sw, sh);
                        }
                    } else if (ev == "impact") {
                        const uint32_t id = static_cast<uint32_t>(obj.value("mascot_id").toInt(0));
                        const int topY = obj.contains("top_y")
                                             ? obj.value("top_y").toInt(480)
                                             : obj.value("y").toInt(540);
                        umbriel.onMascotImpact(
                            id,
                            obj.value("surface").toString("edge"),
                            obj.value("speed").toDouble(0.0),
                            outName, outX, outY,
                            obj.value("x").toInt(960),
                            topY,
                            obj.value("screen_w").toInt(1920),
                            obj.value("screen_h").toInt(1080));
                    } else if (ev == "dodge") {
                        const uint32_t id = static_cast<uint32_t>(obj.value("mascot_id").toInt(0));
                        const int topY = obj.contains("top_y")
                                             ? obj.value("top_y").toInt(480)
                                             : obj.value("y").toInt(540);
                        umbriel.onMascotDodged(
                            id, outName, outX, outY,
                            obj.value("x").toInt(960),
                            topY,
                            obj.value("screen_w").toInt(1920),
                            obj.value("screen_h").toInt(1080));
                    } else if (ev == "open_settings") {
                        openSettings();
                    } else if (ev == "toggle_focus") {
                        focus.togglePause();
                    } else if (ev == "quit") {
                        app.quit();
                    }
                }
            });
        }
    }

    if (argc > 1) {
        QString arg = QString::fromUtf8(argv[1]);
        if (arg == "--settings") openSettings();
        else if (arg == "--focus") focus.startStudy();
        else if (arg == "--menu") menu.toggleOrShowAt(0, "PixelCat", {}, 0, 0, 960, 480, 1920, 1080);
    }

    // Auto-summon default mascot on fresh session boot when shimeji-overlayd is not yet running
    QTimer::singleShot(450, &app, []() {
        if (ShimejiBridge::isOverlayRunning()) {
            return;
        }
        const QStringList protos = ShimejiBridge::listPrototypes();
        QString target = ShimejiBridge::defaultPrototype();
        if (!protos.isEmpty() && !protos.contains(target)) {
            target = protos.first();
        }
        if (!target.isEmpty()) {
            ShimejiBridge::summonMascot(target);
        }
    });

    int ret = app.exec();
    qDeleteAll(toasts);
    toasts.clear();
    umbriel.restoreUmbrielDefaults();
    if (sockFd >= 0) {
        close(sockFd);
        unlink(sockPath.constData());
    }
    return ret;
}
