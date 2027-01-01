#pragma once

#include <QLabel>
#include <QPushButton>
#include <QWidget>

class FocusManager;
class MediaController;

class BubbleMenuWidget : public QWidget {
    Q_OBJECT
public:
    explicit BubbleMenuWidget(FocusManager *focus, MediaController *media, QWidget *parent = nullptr);

    void toggleOrShowAt(uint32_t mascotId, const QString &prototypeName,
                        const QString &outputName, int outX, int outY,
                        int anchorX, int topY, int screenW, int screenH);
    void followMascot(uint32_t mascotId, const QString &outputName, int outX, int outY,
                      int anchorX, int topY, int screenW, int screenH);

signals:
    void openSettingsRequested();
    void summonRequested(const QString &prototypeName);
    void stopAllRequested();
    void screenshotWindowRequested();
    void screenshotRegionRequested();
    void editStickyNoteRequested();
    void kickScratchpadRequested();
    void climbSeamRequested();
    void pushSplitRequested();

protected:
    void paintEvent(QPaintEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;

private slots:
    void refreshFocusUi();
    void refreshMediaUi();
    void applyTheme();

private:
    void positionLayer(const QString &outputName, int outX, int outY,
                       int anchorX, int topY, int screenW, int screenH, bool initialShow);

    FocusManager *m_focus;
    MediaController *m_media;
    uint32_t m_mascotId = 0;
    QString m_currentProto = "PixelCat";
    QScreen *m_currentScreen = nullptr;
    bool m_arrowAtBottom = true;
    int m_lastLeft = -1;
    int m_lastTop = -1;

    QLabel *m_titleLabel = nullptr;
    QLabel *m_focusBadge = nullptr;
    QLabel *m_focusDetail = nullptr;

    QPushButton *m_focusPrimaryBtn = nullptr;
    QPushButton *m_focusSkipBtn = nullptr;
    QPushButton *m_focusStopBtn = nullptr;
    QWidget *m_focusSubRow = nullptr;

    QWidget *m_mediaBox = nullptr;
    QLabel *m_mediaLabel = nullptr;
    QPushButton *m_mediaPlayBtn = nullptr;
};
