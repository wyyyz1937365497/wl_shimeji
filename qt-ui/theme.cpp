#include "theme.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QRegularExpression>

namespace NoctaliaTheme {
namespace {

QColor blend(const QColor &a, const QColor &b, double ratio) {
    const double t = qBound(0.0, ratio, 1.0);
    return QColor::fromRgbF(
        a.redF() * (1.0 - t) + b.redF() * t,
        a.greenF() * (1.0 - t) + b.greenF() * t,
        a.blueF() * (1.0 - t) + b.blueF() * t);
}

QHash<QString, QString> parseGtkDefines(const QString &path) {
    QHash<QString, QString> map;
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return map;
    }
    static const QRegularExpression re(
        QStringLiteral(R"(@define-color\s+([A-Za-z0-9_-]+)\s+(#[0-9A-Fa-f]{6})\s*;)"));
    while (!f.atEnd()) {
        const QString line = QString::fromUtf8(f.readLine());
        const auto m = re.match(line);
        if (m.hasMatch()) {
            map.insert(m.captured(1), m.captured(2).toLower());
        }
    }
    return map;
}

QString pickColor(const QHash<QString, QString> &a,
                  const QHash<QString, QString> &b,
                  const QStringList &keys,
                  const QString &fallback) {
    for (const QString &k : keys) {
        if (a.contains(k)) return a.value(k);
        if (b.contains(k)) return b.value(k);
    }
    return fallback;
}

QString gtkDirPath() {
    const QByteArray xdg = qgetenv("XDG_CONFIG_HOME");
    const QString cfg = xdg.isEmpty() ? (QDir::homePath() + QStringLiteral("/.config"))
                                      : QString::fromUtf8(xdg);
    return cfg + QStringLiteral("/gtk-3.0");
}

} // namespace

bool reload() {
    const QString dir = gtkDirPath();
    const auto gtkCss = parseGtkDefines(dir + QStringLiteral("/gtk.css"));
    const auto colorsCss = parseGtkDefines(dir + QStringLiteral("/colors.css"));
    if (gtkCss.isEmpty() && colorsCss.isEmpty()) {
        return false;
    }

    const QString oldSig = Bg + Surface + SurfaceContainer + Primary + TextPrimary + Border;

    const QString rawBg = pickColor(gtkCss, colorsCss,
        {"window_bg_color", "theme_base_color_breeze"}, Bg);
    const QString rawSurface = pickColor(colorsCss, gtkCss,
        {"theme_bg_color_breeze", "card_bg_color", "window_bg_color"}, Surface);
    const QString rawHover = pickColor(colorsCss, gtkCss,
        {"theme_button_background_normal_breeze"}, SurfaceHover);
    const QString rawBorder = pickColor(colorsCss, gtkCss,
        {"borders_breeze"}, Border);
    const QString rawPrimary = pickColor(gtkCss, colorsCss,
        {"accent_color", "accent_bg_color", "theme_selected_bg_color_breeze"}, Primary);
    const QString rawOnPrimary = pickColor(gtkCss, colorsCss,
        {"accent_fg_color", "theme_button_foreground_active_breeze"}, OnPrimary);
    const QString rawText = pickColor(gtkCss, colorsCss,
        {"window_fg_color", "theme_button_foreground_normal_breeze"}, TextPrimary);
    const QString rawMuted = pickColor(colorsCss, gtkCss,
        {"insensitive_fg_color_breeze", "theme_fg_color_breeze"}, TextSecondary);
    const QString rawDanger = pickColor(colorsCss, gtkCss,
        {"error_color_breeze"}, Danger);
    const QString rawSuccess = pickColor(colorsCss, gtkCss,
        {"success_color_breeze"}, Success);

    const QColor cBg(rawBg);
    const QColor cSurf(rawSurface);
    const QColor cHover(rawHover);
    const QColor cBorder(rawBorder);
    const QColor cPrim(rawPrimary);
    const QColor cText(rawText);

    Bg = cBg.name();
    Surface = blend(cBg, cSurf, 0.65).name();
    SurfaceContainer = cSurf.name();
    SurfaceHover = cHover.name();
    Border = cBorder.name();
    BorderSubtle = blend(cSurf, cBorder, 0.50).name();

    Primary = cPrim.name();
    PrimaryHover = blend(cPrim, QColor("#ffffff"), 0.22).name();
    OnPrimary = QColor(rawOnPrimary).name();
    PrimaryContainer = blend(cSurf, cPrim, 0.26).name();
    SwitchTrackOn = blend(cSurf, cPrim, 0.58).name();
    SwitchTrackOff = blend(cSurf, cBorder, 0.65).name();

    TextPrimary = cText.name();
    TextSecondary = blend(QColor(rawMuted), cText, 0.22).name();
    Danger = QColor(rawDanger).name();
    Success = blend(QColor(rawSuccess), QColor("#d8ffe6"), 0.25).name();

    const QString newSig = Bg + Surface + SurfaceContainer + Primary + TextPrimary + Border;
    return oldSig != newSig;
}

ThemeWatcher::ThemeWatcher(QObject *parent) : QObject(parent) {
    m_debounce.setSingleShot(true);
    m_debounce.setInterval(250);
    connect(&m_debounce, &QTimer::timeout, this, &ThemeWatcher::doReload);
    connect(&m_watcher, &QFileSystemWatcher::fileChanged, this, &ThemeWatcher::scheduleReload);
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, this, &ThemeWatcher::scheduleReload);
    rearmWatcher();
}

void ThemeWatcher::rearmWatcher() {
    const QString dir = gtkDirPath();
    if (QFileInfo::exists(dir) && !m_watcher.directories().contains(dir)) {
        m_watcher.addPath(dir);
    }
    for (const QString &name : {QStringLiteral("/gtk.css"), QStringLiteral("/colors.css")}) {
        const QString p = dir + name;
        if (QFileInfo::exists(p) && !m_watcher.files().contains(p)) {
            m_watcher.addPath(p);
        }
    }
}

void ThemeWatcher::scheduleReload() {
    rearmWatcher();
    m_debounce.start();
}

void ThemeWatcher::doReload() {
    rearmWatcher();
    if (reload()) {
        emit themeChanged();
    }
}

ThemeWatcher *watcher() {
    static ThemeWatcher *instance = new ThemeWatcher();
    return instance;
}

} // namespace NoctaliaTheme
