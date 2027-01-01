#pragma once

#include "umbriel_controller.h"

#include <QLabel>
#include <QPushButton>
#include <QTimer>
#include <QWidget>

class PetToastBubble : public QWidget {
    Q_OBJECT
public:
    explicit PetToastBubble(uint32_t mascotId, QWidget *parent = nullptr);
    uint32_t mascotId() const { return m_mascotId; }

public slots:
    void showToast(const QString &text, UmbrielController::ToastKind kind,
                   int durationMs, bool showPauseBtn, bool showKickBtn, bool showRestoreSplitBtn,
                   const QString &outputName, int outX, int outY,
                   int anchorX, int topY, int screenW, int screenH);
    void followMascot(uint32_t mascotId, const QString &outputName, int outX, int outY,
                      int anchorX, int topY, int screenW, int screenH);
    void hideToast();

signals:
    void pauseFocusRequested();
    void kickScratchpadRequested();
    void restoreSplitRequested();
    void dismissedByUser();

protected:
    void paintEvent(QPaintEvent *event) override;

private slots:
    void applyTheme();

private:
    void positionLayer(const QString &outputName, int outX, int outY,
                       int anchorX, int topY, int screenW, int screenH, bool initialShow);

    QLabel *m_label = nullptr;
    QWidget *m_btnRow = nullptr;
    QPushButton *m_okBtn = nullptr;
    QPushButton *m_kickBtn = nullptr;
    QPushButton *m_pauseBtn = nullptr;
    QPushButton *m_restoreSplitBtn = nullptr;
    QTimer m_autoHideTimer;

    UmbrielController::ToastKind m_kind = UmbrielController::ToastKind::Info;
    uint32_t m_mascotId = 0;
    QScreen *m_currentScreen = nullptr;
    bool m_arrowAtBottom = true;
    int m_lastLeft = -1;
    int m_lastTop = -1;
};
