#pragma once

#include <QColor>
#include <QFileSystemWatcher>
#include <QGuiApplication>
#include <QObject>
#include <QPoint>
#include <QScreen>
#include <QString>
#include <QTimer>

namespace NoctaliaTheme {

inline QScreen *resolveScreen(const QString &outputName, int outX = 0, int outY = 0,
                              int localX = 0, int localY = 0) {
    const auto screens = QGuiApplication::screens();
    if (!outputName.isEmpty()) {
        for (QScreen *s : screens) {
            if (s && s->name() == outputName) {
                return s;
            }
        }
    }
    const QPoint gp(outX + localX, outY + localY);
    for (QScreen *s : screens) {
        if (s && s->geometry().contains(gp)) {
            return s;
        }
    }
    for (QScreen *s : screens) {
        if (s && s->geometry().topLeft() == QPoint(outX, outY)) {
            return s;
        }
    }
    return QGuiApplication::primaryScreen();
}

// Dynamic Noctalia Shell palette (live-loaded from ~/.config/gtk-3.0/{gtk,colors}.css,
// with Material 3 Fruit Salad Dark defaults as fallback).
inline QString Bg               = QStringLiteral("#130f14");
inline QString Surface          = QStringLiteral("#19141b");
inline QString SurfaceContainer = QStringLiteral("#211a24");
inline QString SurfaceHover     = QStringLiteral("#2c2330");
inline QString Border           = QStringLiteral("#342a3b");
inline QString BorderSubtle     = QStringLiteral("#261e2c");

inline QString Primary          = QStringLiteral("#d6b4fc");
inline QString PrimaryHover     = QStringLiteral("#e3caff");
inline QString OnPrimary        = QStringLiteral("#221430");
inline QString PrimaryContainer = QStringLiteral("#4a3563");
inline QString SwitchTrackOn    = QStringLiteral("#8c61c2");
inline QString SwitchTrackOff   = QStringLiteral("#3a2f42");

inline QString TextPrimary      = QStringLiteral("#f2eaf7");
inline QString TextSecondary    = QStringLiteral("#9f92a8");
inline QString Danger           = QStringLiteral("#f28b9f");
inline QString Success          = QStringLiteral("#a8e6b8");

inline QColor bgColor(int alpha = 242) {
    QColor c(Surface);
    c.setAlpha(alpha);
    return c;
}
inline QColor borderColor(int alpha = 190) {
    QColor c(Border);
    c.setAlpha(alpha);
    return c;
}
inline QColor primaryColor(int alpha = 255) {
    QColor c(Primary);
    c.setAlpha(alpha);
    return c;
}
inline QColor successColor(int alpha = 255) {
    QColor c(Success);
    c.setAlpha(alpha);
    return c;
}
inline QColor dangerColor(int alpha = 255) {
    QColor c(Danger);
    c.setAlpha(alpha);
    return c;
}

// Reloads tokens from Noctalia's live GTK CSS files. Returns true if any color changed.
bool reload();

class ThemeWatcher : public QObject {
    Q_OBJECT
public:
    explicit ThemeWatcher(QObject *parent = nullptr);

signals:
    void themeChanged();

private slots:
    void scheduleReload();
    void doReload();

private:
    void rearmWatcher();

    QFileSystemWatcher m_watcher;
    QTimer m_debounce;
};

ThemeWatcher *watcher();

} // namespace NoctaliaTheme
