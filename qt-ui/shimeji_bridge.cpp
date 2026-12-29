#include "shimeji_bridge.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QProcess>
#include <QRegularExpression>
#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTextStream>

QString ShimejiBridge::shimejictlPath() {
    QString local = QDir::homePath() + "/.local/bin/shimejictl";
    if (QFileInfo::exists(local)) {
        return local;
    }
    QString inPath = QStandardPaths::findExecutable("shimejictl");
    return inPath.isEmpty() ? QStringLiteral("shimejictl") : inPath;
}

QString ShimejiBridge::workspaceRoot() {
    QString ws = QDir::homePath() + "/ws/wl_shimeji";
    if (QDir(ws).exists()) {
        return ws;
    }
    return QDir::homePath() + "/.local/share/wl_shimeji";
}

bool ShimejiBridge::runCmd(const QString &program, const QStringList &args,
                           QString *stdOut, QString *stdErr,
                           const QByteArray &stdIn) {
    QProcess proc;
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    const QString localBin = QDir::homePath() + "/.local/bin";
    const QString curPath = env.value("PATH");
    if (!curPath.split(':').contains(localBin)) {
        env.insert("PATH", localBin + (curPath.isEmpty() ? QString() : (":" + curPath)));
    }
    proc.setProcessEnvironment(env);
    proc.start(program, args);
    if (!proc.waitForStarted(3000)) {
        if (stdErr) *stdErr = QStringLiteral("无法启动命令: %1").arg(program);
        return false;
    }
    if (!stdIn.isEmpty()) {
        proc.write(stdIn);
        proc.closeWriteChannel();
    }
    if (!proc.waitForFinished(15000)) {
        proc.kill();
        if (stdErr) *stdErr = QStringLiteral("命令执行超时: %1").arg(program);
        return false;
    }
    if (stdOut) *stdOut = QString::fromUtf8(proc.readAllStandardOutput());
    if (stdErr) *stdErr = QString::fromUtf8(proc.readAllStandardError());
    return proc.exitStatus() == QProcess::NormalExit && proc.exitCode() == 0;
}

ShimejiConfig ShimejiBridge::loadConfig(QString *errOut) {
    ShimejiConfig cfg;
    QString out, err;
    if (!runCmd(shimejictlPath(), {"config", "list"}, &out, &err)) {
        if (errOut) *errOut = err.trimmed();
        return cfg;
    }

    static const QRegularExpression lineRe(R"(\(([A-Z0-9_]+)\)\s*=\s*(\S+))");
    const auto lines = out.split('\n', Qt::SkipEmptyParts);
    for (const QString &line : lines) {
        auto m = lineRe.match(line);
        if (!m.hasMatch()) continue;
        const QString key = m.captured(1);
        const QString val = m.captured(2);
        const bool bval = (val == "true" || val == "1");

        if (key == "BREEDING") cfg.breeding = bval;
        else if (key == "DRAGGING") cfg.dragging = bval;
        else if (key == "CURSOR_POSITION") cfg.cursorPosition = bval;
        else if (key == "ALLOW_DRAGGING_MULTIHEAD") cfg.allowDraggingMultihead = bval;
        else if (key == "ALLOW_THROWING_MULTIHEAD") cfg.allowThrowingMultihead = bval;
        else if (key == "UNIFIED_OUTPUTS") cfg.unifiedOutputs = bval;
        else if (key == "DISMISS_ANIMATIONS") cfg.dismissAnimations = bval;
        else if (key == "AFFORDANCES") cfg.affordances = bval;
        else if (key == "TABLETS_ENABLED") cfg.tabletsEnabled = bval;
        else if (key == "MASCOT_LIMIT") cfg.mascotLimit = val.toInt();
        else if (key == "INTERPOLATION_FRAMERATE") cfg.interpolationFramerate = val.toInt();
        else if (key == "OPACITY") cfg.opacity = val.toDouble();
        else if (key == "MASCOT_SCALE") cfg.mascotScale = val.toDouble();
        else if (key == "WLR_SHELL_LAYER") cfg.shellLayer = val;
    }
    return cfg;
}

bool ShimejiBridge::saveConfig(const ShimejiConfig &cfg, QString *errOut) {
    auto bstr = [](bool v) { return v ? QStringLiteral("true") : QStringLiteral("false"); };

    const QList<QPair<QString, QString>> entries = {
        {"BREEDING", bstr(cfg.breeding)},
        {"DRAGGING", bstr(cfg.dragging)},
        {"CURSOR_POSITION", bstr(cfg.cursorPosition)},
        {"ALLOW_DRAGGING_MULTIHEAD", bstr(cfg.allowDraggingMultihead)},
        {"ALLOW_THROWING_MULTIHEAD", bstr(cfg.allowThrowingMultihead)},
        {"UNIFIED_OUTPUTS", bstr(cfg.unifiedOutputs)},
        {"DISMISS_ANIMATIONS", bstr(cfg.dismissAnimations)},
        {"AFFORDANCES", bstr(cfg.affordances)},
        {"TABLETS_ENABLED", bstr(cfg.tabletsEnabled)},
        {"MASCOT_LIMIT", QString::number(cfg.mascotLimit)},
        {"INTERPOLATION_FRAMERATE", QString::number(cfg.interpolationFramerate)},
        {"OPACITY", QString::number(cfg.opacity, 'f', 2)},
        {"MASCOT_SCALE", QString::number(cfg.mascotScale, 'f', 2)},
        {"WLR_SHELL_LAYER", cfg.shellLayer},
    };

    QStringList errors;
    for (const auto &kv : entries) {
        QString out, err;
        if (!runCmd(shimejictlPath(), {"config", "set", kv.first, kv.second}, &out, &err)) {
            errors.append(QStringLiteral("%1: %2").arg(kv.first, err.trimmed()));
        }
    }
    if (!errors.isEmpty()) {
        if (errOut) *errOut = errors.join("\n");
        return false;
    }
    return true;
}

QStringList ShimejiBridge::listPrototypes(QString *errOut) {
    QString out, err;
    QStringList result;
    if (!runCmd(shimejictlPath(), {"prototypes", "list"}, &out, &err)) {
        if (errOut) *errOut = err.trimmed();
        return result;
    }
    static const QRegularExpression re(R"(^\s*\d+:\s*(.+?)\s*$)");
    for (const QString &line : out.split('\n', Qt::SkipEmptyParts)) {
        auto m = re.match(line);
        if (m.hasMatch()) {
            result.append(m.captured(1));
        }
    }
    return result;
}

bool ShimejiBridge::isOverlayRunning() {
    // Linux /proc/<pid>/comm truncates process names at 15 chars ("shimeji-overlay"),
    // so match against full cmdline via -f instead of -x.
    QProcess p;
    p.start(QStringLiteral("pgrep"),
            {QStringLiteral("-f"), QStringLiteral("(^|/)shimeji-overlayd([[:space:]]|$)")});
    if (!p.waitForFinished(1500)) {
        return false;
    }
    return p.exitStatus() == QProcess::NormalExit && p.exitCode() == 0;
}

QString ShimejiBridge::defaultPrototype() {
    QSettings s("wl_shimeji", "wl_shimeji_qt");
    const QString proto = s.value("pet/default_prototype", QStringLiteral("PixelCat")).toString().trimmed();
    return proto.isEmpty() ? QStringLiteral("PixelCat") : proto;
}

bool ShimejiBridge::summonMascot(const QString &prototypeName, QString *errOut) {
    QString out, err;
    bool ok = runCmd(shimejictlPath(), {"mascot", "summon", prototypeName}, &out, &err);
    if (ok && !prototypeName.trimmed().isEmpty()) {
        QSettings s("wl_shimeji", "wl_shimeji_qt");
        s.setValue("pet/default_prototype", prototypeName.trimmed());
    }
    if (!ok && errOut) *errOut = err.trimmed();
    return ok;
}

bool ShimejiBridge::stopOverlay(QString *errOut) {
    QString out, err;
    bool ok = runCmd(shimejictlPath(), {"stop"}, &out, &err);
    if (!ok && errOut) *errOut = err.trimmed();
    return ok;
}

bool ShimejiBridge::importSinglePng(const QString &pngPath, const QString &mascotName, QString *errOut) {
    QImage img(pngPath);
    if (img.isNull()) {
        if (errOut) *errOut = QStringLiteral("无法读取 PNG 图片: %1").arg(pngPath);
        return false;
    }

    // Clamp huge images to a reasonable mascot size while preserving aspect ratio
    if (img.width() > 220 || img.height() > 220) {
        img = img.scaled(160, 160, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    }

    QString safeName = mascotName.trimmed();
    safeName.replace(QRegularExpression(R"([^A-Za-z0-9_\-])"), "_");
    if (safeName.isEmpty()) safeName = "CustomPet";

    QTemporaryDir tmp;
    if (!tmp.isValid()) {
        if (errOut) *errOut = QStringLiteral("无法创建临时目录");
        return false;
    }

    const QString root = tmp.path();
    const QString imgDir = root + "/img/" + safeName;
    const QString confDir = root + "/conf";
    const QString outDir = workspaceRoot() + "/custom-mascots/out";
    QDir().mkpath(imgDir);
    QDir().mkpath(confDir);
    QDir().mkpath(outDir);

    QImage leftImg = img.convertToFormat(QImage::Format_RGBA8888);
    QImage rightImg = leftImg.flipped(Qt::Horizontal);

    leftImg.save(imgDir + "/idle.png", "PNG");
    rightImg.save(imgDir + "/idle_right.png", "PNG");

    const int ax = leftImg.width() / 2;
    const int ay = leftImg.height() - 4;
    const QString anchor = QStringLiteral("%1,%2").arg(ax).arg(ay);

    const QString actionsXml = QStringLiteral(R"(<?xml version="1.0" encoding="UTF-8" ?>
<Mascot xmlns="http://www.group-finity.com/Mascot">
  <ActionList>
    <Action Name="StandCore" Type="Stay" BorderType="Floor">
      <Animation>
        <Pose Image="/idle.png" ImageRight="/idle_right.png" ImageAnchor="%1" Velocity="0,0" Duration="40" />
      </Animation>
    </Action>
    <Action Name="WalkCore" Type="Move" BorderType="Floor">
      <Animation>
        <Pose Image="/idle.png" ImageRight="/idle_right.png" ImageAnchor="%1" Velocity="-4,0" Duration="8" />
        <Pose Image="/idle.png" ImageRight="/idle_right.png" ImageAnchor="%1" Velocity="-4,-2" Duration="6" />
      </Animation>
    </Action>
    <Action Name="FallCore" Type="Embedded" Class="com.group_finity.mascot.action.Fall" InitialVX="0" InitialVY="0" Gravity="2" RegistanceX="0.05" RegistanceY="0.1">
      <Animation>
        <Pose Image="/idle.png" ImageRight="/idle_right.png" ImageAnchor="%1" Velocity="0,0" Duration="10" />
      </Animation>
    </Action>
    <Action Name="DraggedCore" Type="Embedded" Class="com.group_finity.mascot.action.Dragged">
      <Animation>
        <Pose Image="/idle.png" ImageRight="/idle_right.png" ImageAnchor="%1" Velocity="0,0" Duration="10" />
      </Animation>
    </Action>
    <Action Name="Stand" Type="Sequence">
      <ActionReference Name="StandCore" Duration="120" />
    </Action>
    <Action Name="Fall" Type="Sequence">
      <ActionReference Name="FallCore" />
    </Action>
    <Action Name="Dragged" Type="Sequence">
      <ActionReference Name="DraggedCore" />
    </Action>
    <Action Name="Thrown" Type="Sequence">
      <ActionReference Name="FallCore" InitialVX="${mascot.environment.cursor.dx}" InitialVY="${mascot.environment.cursor.dy}" />
    </Action>
    <Action Name="Wander" Type="Sequence">
      <ActionReference Name="WalkCore" Duration="120" TargetX="#{Math.floor(Math.random() * (mascot.environment.workArea.width - 160)) + 80}" />
      <ActionReference Name="StandCore" Duration="100" />
    </Action>
    <Action Name="PerchCore" Type="Stay" BorderType="Any">
      <Animation>
        <Pose Image="/idle.png" ImageRight="/idle_right.png" ImageAnchor="%1" Velocity="0,0" Duration="40" />
      </Animation>
    </Action>
    <Action Name="Watch" Type="Sequence">
      <ActionReference Name="PerchCore" Duration="600" />
    </Action>
    <Action Name="Companion" Type="Sequence">
      <ActionReference Name="PerchCore" Duration="900" />
    </Action>
    <Action Name="BreakPlay" Type="Sequence">
      <ActionReference Name="WalkCore" Duration="120" TargetX="#{Math.floor(Math.random() * (mascot.environment.workArea.width - 160)) + 80}" />
      <ActionReference Name="StandCore" Duration="60" />
    </Action>
  </ActionList>
</Mascot>
)").arg(anchor);

    const QString behaviorsXml = QStringLiteral(R"(<?xml version="1.0" encoding="UTF-8" ?>
<Mascot xmlns="http://www.group-finity.com/Mascot">
  <BehaviorList>
    <Behavior Name="Fall" Frequency="0" Hidden="true" />
    <Behavior Name="Dragged" Frequency="0" Hidden="true" />
    <Behavior Name="Thrown" Frequency="0" Hidden="true" />
    <Behavior Name="Watch" Frequency="0" Hidden="true" />
    <Behavior Name="Companion" Frequency="0" Hidden="true" />
    <Behavior Name="BreakPlay" Frequency="0" Hidden="true" />
    <Condition Condition="#{mascot.environment.floor.isOn(mascot.anchor)}">
      <Behavior Name="Stand" Frequency="90" />
      <Behavior Name="Wander" Frequency="120" />
    </Condition>
    <Condition Condition="#{!mascot.environment.floor.isOn(mascot.anchor)}">
      <Behavior Name="Fall" Frequency="100" />
    </Condition>
  </BehaviorList>
</Mascot>
)");

    {
        QFile f1(confDir + "/actions.xml");
        if (!f1.open(QIODevice::WriteOnly | QIODevice::Text)) {
            if (errOut) *errOut = QStringLiteral("写入 actions.xml 失败");
            return false;
        }
        f1.write(actionsXml.toUtf8());
    }
    {
        QFile f2(confDir + "/behaviors.xml");
        if (!f2.open(QIODevice::WriteOnly | QIODevice::Text)) {
            if (errOut) *errOut = QStringLiteral("写入 behaviors.xml 失败");
            return false;
        }
        f2.write(behaviorsXml.toUtf8());
    }

    QString out, err;
    if (!runCmd(shimejictlPath(), {"convert", root, "-O", outDir, "-f"}, &out, &err, "A\n")) {
        if (errOut) *errOut = err.isEmpty() ? out : err;
        return false;
    }

    const QString wlshmPath = outDir + "/Shimeji." + safeName + ".wlshm";
    if (!runCmd(shimejictlPath(), {"prototypes", "import", "-f", wlshmPath}, &out, &err)) {
        if (errOut) *errOut = err.isEmpty() ? out : err;
        return false;
    }
    return true;
}

bool ShimejiBridge::importArchive(const QString &archivePath, QString *errOut) {
    QFileInfo fi(archivePath);
    QString out, err;
    if (fi.suffix().compare("wlshm", Qt::CaseInsensitive) == 0) {
        if (!runCmd(shimejictlPath(), {"prototypes", "import", "-f", archivePath}, &out, &err)) {
            if (errOut) *errOut = err.isEmpty() ? out : err;
            return false;
        }
        return true;
    }

    const QString outDir = workspaceRoot() + "/custom-mascots/out";
    QDir().mkpath(outDir);
    if (!runCmd(shimejictlPath(), {"convert", archivePath, "-O", outDir, "-f"}, &out, &err, "A\n")) {
        if (errOut) *errOut = err.isEmpty() ? out : err;
        return false;
    }

    QDir dir(outDir);
    const QStringList wlshms = dir.entryList({"*.wlshm"}, QDir::Files);
    if (wlshms.isEmpty()) {
        if (errOut) *errOut = QStringLiteral("未生成 .wlshm 文件");
        return false;
    }
    QStringList args = {"prototypes", "import", "-f"};
    for (const QString &f : wlshms) {
        args.append(dir.absoluteFilePath(f));
    }
    if (!runCmd(shimejictlPath(), args, &out, &err)) {
        if (errOut) *errOut = err.isEmpty() ? out : err;
        return false;
    }
    return true;
}
