#pragma once

#include <QLabel>
#include <QPoint>
#include <QPointF>
#include <QProgressBar>
#include <QPushButton>
#include <QScreen>
#include <QWidget>
#include <cstdint>

class FocusManager;
struct wl_callback;

class FocusPillWidget : public QWidget {
    Q_OBJECT
public:
    explicit FocusPillWidget(FocusManager *focus, QWidget *parent = nullptr);
    ~FocusPillWidget() override;

signals:
    void openSettingsRequested();

protected:
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;

private slots:
    void refresh();
    void onSettingsChanged();

private:
    QScreen *currentTargetScreen() const;
    void migrateToScreen(QScreen *nextScr, int newLocalX, int newLocalY);
    void applyCornerDefault();
    void applyLayerPosition(bool initialSetup);
    void commitDragPosition(int targetX, int targetY);
    void cancelSyncCallback();
    void onWaylandSyncDone(wl_callback *cb);
    static void handleWaylandSyncDone(void *data, wl_callback *cb, uint32_t callbackData);
    void loadCustomPos();
    void saveCustomPos();

    FocusManager *m_focus;
    QLabel *m_phaseLabel = nullptr;
    QLabel *m_timeLabel = nullptr;
    QProgressBar *m_bar = nullptr;
    QPushButton *m_pauseBtn = nullptr;

    QString m_screenName;
    bool m_hasCustomPos = false;
    int m_posX = 20;
    int m_posY = 56;
    bool m_dragging = false;
    QPointF m_dragStartLocal;
    QPoint m_appliedPos{20, 56};
    QPoint m_pendingPos{20, 56};
    bool m_waitingSync = false;
    uint64_t m_syncGeneration = 0;
    wl_callback *m_syncCallback = nullptr;
};
