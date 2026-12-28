#include "media_controller.h"

MediaController::MediaController(QObject *parent) : QObject(parent) {
    m_timer.setInterval(2500);
    connect(&m_timer, &QTimer::timeout, this, &MediaController::pollNow);
    m_timer.start();
    pollNow();
}

QString MediaController::summary() const {
    if (!m_hasPlayer) return QString();
    if (!m_title.isEmpty() && !m_artist.isEmpty()) {
        return QStringLiteral("%1 - %2").arg(m_title, m_artist);
    }
    if (!m_title.isEmpty()) return m_title;
    return m_playerName;
}

void MediaController::pollNow() {
    if (m_proc) return;
    m_proc = new QProcess(this);
    connect(m_proc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
            this, [this](int exitCode, QProcess::ExitStatus) {
        const QString out = QString::fromUtf8(m_proc->readAllStandardOutput()).trimmed();
        m_proc->deleteLater();
        m_proc = nullptr;

        bool nextHas = false;
        bool nextPlaying = false;
        QString nextPlayer, nextTitle, nextArtist;

        if (exitCode == 0 && !out.isEmpty()) {
            const QStringList parts = out.section('\n', 0, 0).split('\t');
            if (parts.size() >= 1 && !parts[0].isEmpty()) {
                nextHas = true;
                nextPlaying = (parts[0].compare("Playing", Qt::CaseInsensitive) == 0);
                if (parts.size() >= 2) nextPlayer = parts[1].trimmed();
                if (parts.size() >= 3) nextTitle = parts[2].trimmed();
                if (parts.size() >= 4) nextArtist = parts[3].trimmed();
            }
        }

        const bool playChanged = (nextPlaying != m_playing);
        const bool changed = (nextHas != m_hasPlayer || playChanged ||
                              nextTitle != m_title || nextArtist != m_artist ||
                              nextPlayer != m_playerName);
        m_hasPlayer = nextHas;
        m_playing = nextPlaying;
        m_playerName = nextPlayer;
        m_title = nextTitle;
        m_artist = nextArtist;

        if (playChanged) emit playingStateChanged(m_playing);
        if (changed) emit mediaChanged();
    });

    m_proc->start("playerctl", {"metadata", "--format", "{{status}}\t{{playerName}}\t{{title}}\t{{artist}}"});
}

void MediaController::playPause() {
    QProcess::startDetached("playerctl", {"play-pause"});
    QTimer::singleShot(250, this, &MediaController::pollNow);
}

void MediaController::nextTrack() {
    QProcess::startDetached("playerctl", {"next"});
    QTimer::singleShot(350, this, &MediaController::pollNow);
}

void MediaController::prevTrack() {
    QProcess::startDetached("playerctl", {"previous"});
    QTimer::singleShot(350, this, &MediaController::pollNow);
}
