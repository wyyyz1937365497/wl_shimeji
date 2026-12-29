#pragma once

#include <QMap>
#include <QString>
#include <QStringList>

struct ShimejiConfig {
    bool breeding = true;
    bool dragging = true;
    bool cursorPosition = true;
    bool allowDraggingMultihead = true;
    bool allowThrowingMultihead = true;
    bool unifiedOutputs = true;
    bool dismissAnimations = true;
    bool affordances = true;
    bool tabletsEnabled = true;
    int mascotLimit = 512;
    int interpolationFramerate = 0;
    double opacity = -1.0;
    double mascotScale = -1.0;
    QString shellLayer = "overlay";
};

class ShimejiBridge {
public:
    static QString shimejictlPath();
    static QString workspaceRoot();

    static ShimejiConfig loadConfig(QString *errOut = nullptr);
    static bool saveConfig(const ShimejiConfig &cfg, QString *errOut = nullptr);

    static QStringList listPrototypes(QString *errOut = nullptr);
    static bool isOverlayRunning();
    static QString defaultPrototype();
    static bool summonMascot(const QString &prototypeName, QString *errOut = nullptr);
    static bool stopOverlay(QString *errOut = nullptr);

    // Import a single PNG image by auto-wrapping it into a valid Shimeji-EE pack -> .wlshm -> import
    static bool importSinglePng(const QString &pngPath, const QString &mascotName, QString *errOut = nullptr);
    // Import a Shimeji-EE .zip archive or .wlshm file
    static bool importArchive(const QString &archivePath, QString *errOut = nullptr);

private:
    static bool runCmd(const QString &program, const QStringList &args,
                       QString *stdOut = nullptr, QString *stdErr = nullptr,
                       const QByteArray &stdIn = {});
};
