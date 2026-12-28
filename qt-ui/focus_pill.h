#pragma once

#include <QLabel>
#include <QProgressBar>
#include <QPushButton>
#include <QWidget>

class FocusManager;

class FocusPillWidget : public QWidget {
    Q_OBJECT
public:
    explicit FocusPillWidget(FocusManager *focus, QWidget *parent = nullptr);

signals:
    void openSettingsRequested();

protected:
    void paintEvent(QPaintEvent *event) override;

private slots:
    void refresh();
    void updateAnchor();

private:
    FocusManager *m_focus;
    QLabel *m_phaseLabel = nullptr;
    QLabel *m_timeLabel = nullptr;
    QProgressBar *m_bar = nullptr;
    QPushButton *m_pauseBtn = nullptr;
};
