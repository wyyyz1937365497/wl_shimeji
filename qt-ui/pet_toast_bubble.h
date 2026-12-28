#pragma once

#include "umbriel_controller.h"

#include <QLabel>
#include <QPushButton>
#include <QTimer>
#include <QWidget>

class PetToastBubble : public QWidget {
    Q_OBJECT
public:
    explicit PetToastBubble(QWidget *parent = nullptr);

public slots:
    void showToast(const QString &text, UmbrielController::ToastKind kind,
                   int durationMs, bool showPauseBtn,
                   int anchorX, int topY, int screenW, int screenH);
    void followMascot(int anchorX, int topY, int screenW, int screenH);
    void hideToast();

signals:
    void pauseFocusRequested();
    void dismissedByUser();

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    void positionLayer(int anchorX, int topY, int screenW, int screenH, bool initialShow);

    QLabel *m_label = nullptr;
    QWidget *m_btnRow = nullptr;
    QPushButton *m_okBtn = nullptr;
    QPushButton *m_pauseBtn = nullptr;
    QTimer m_autoHideTimer;

    UmbrielController::ToastKind m_kind = UmbrielController::ToastKind::Info;
    bool m_arrowAtBottom = true;
    int m_lastLeft = -1;
    int m_lastTop = -1;
};
