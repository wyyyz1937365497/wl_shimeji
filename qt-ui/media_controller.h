#pragma once

#include <QObject>
#include <QProcess>
#include <QString>
#include <QTimer>

class MediaController : public QObject {
    Q_OBJECT
public:
    explicit MediaController(QObject *parent = nullptr);

    bool hasPlayer() const { return m_hasPlayer; }
    bool isPlaying() const { return m_playing; }
    QString playerName() const { return m_playerName; }
    QString title() const { return m_title; }
    QString artist() const { return m_artist; }
    QString summary() const;

public slots:
    void playPause();
    void nextTrack();
    void prevTrack();
    void pollNow();

signals:
    void mediaChanged();
    void playingStateChanged(bool playing);

private:
    QTimer m_timer;
    QProcess *m_proc = nullptr;
    bool m_hasPlayer = false;
    bool m_playing = false;
    QString m_playerName;
    QString m_title;
    QString m_artist;
};
