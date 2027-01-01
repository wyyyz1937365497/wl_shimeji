#include "gpu_monitor.h"

#include <QDebug>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSettings>
#include <QUrl>
#include <QUrlQuery>

namespace {

constexpr int kMaxHistory = 36;

QString cleanGpuName(QString name) {
    name = name.trimmed();
    name.remove(QStringLiteral("NVIDIA GeForce "));
    name.remove(QStringLiteral("NVIDIA "));
    name.remove(QStringLiteral("GeForce "));
    return name.trimmed();
}

int extractGpuTemp(const QJsonObject &statsObj, const QJsonObject &gpuObj, const QString &rawName) {
    if (gpuObj.contains(QStringLiteral("t"))) {
        const double direct = gpuObj.value(QStringLiteral("t")).toDouble(0.0);
        if (direct > 0.0) return qRound(direct);
    }

    const QJsonObject temps = statsObj.value(QStringLiteral("t")).toObject();
    if (temps.isEmpty()) return 0;

    if (!rawName.isEmpty() && temps.contains(rawName)) {
        return qRound(temps.value(rawName).toDouble(0.0));
    }

    const QString lowerRaw = rawName.toLower();
    const QString lowerShort = cleanGpuName(rawName).toLower();
    for (auto it = temps.constBegin(); it != temps.constEnd(); ++it) {
        const QString k = it.key().toLower();
        if ((!lowerRaw.isEmpty() && (k == lowerRaw || k.contains(lowerRaw) || lowerRaw.contains(k))) ||
            (!lowerShort.isEmpty() && (k.contains(lowerShort) || lowerShort.contains(k)))) {
            const double v = it.value().toDouble(0.0);
            if (v > 0.0) return qRound(v);
        }
    }

    for (auto it = temps.constBegin(); it != temps.constEnd(); ++it) {
        const QString k = it.key().toLower();
        if (k.contains(QStringLiteral("nvidia")) || k.contains(QStringLiteral("rtx")) ||
            k.contains(QStringLiteral("gtx")) || k.contains(QStringLiteral("gpu")) ||
            k.contains(QStringLiteral("amdgpu"))) {
            const double v = it.value().toDouble(0.0);
            if (v > 0.0) return qRound(v);
        }
    }

    return 0;
}

int extractCpuTemp(const QJsonObject &statsObj) {
    const QJsonObject temps = statsObj.value(QStringLiteral("t")).toObject();
    if (temps.isEmpty()) return 0;

    // Priority list for AMD Ryzen (k10temp Tctl/Tdie) & Intel (coretemp Package)
    static const QStringList kPriorityKeys = {
        QStringLiteral("tctl"),
        QStringLiteral("tdie"),
        QStringLiteral("package id 0"),
        QStringLiteral("k10temp"),
        QStringLiteral("coretemp"),
        QStringLiteral("cpu_pkg"),
        QStringLiteral("cpu"),
    };
    for (const QString &needle : kPriorityKeys) {
        for (auto it = temps.constBegin(); it != temps.constEnd(); ++it) {
            const QString k = it.key().toLower();
            if (k.contains(needle) && !k.contains(QStringLiteral("gpu"))) {
                const double v = it.value().toDouble(0.0);
                if (v > 5.0 && v < 115.0) return qRound(v);
            }
        }
    }
    return 0;
}

bool parseMetricsFromRecord(const QJsonObject &recordObj,
                            QString *outName, int *outTemp, int *outUtil,
                            int *outUsedMiB, int *outTotalMiB, double *outPowerW,
                            int *outCpuPct, int *outCpuTempC,
                            double *outMemPct, double *outMemUsedGiB, double *outMemTotalGiB) {
    const QJsonObject statsObj = recordObj.value(QStringLiteral("stats")).toObject();
    if (statsObj.isEmpty()) return false;

    const int cpuPct = qBound(0, qRound(statsObj.value(QStringLiteral("cpu")).toDouble(0.0)), 100);
    const int cpuTemp = extractCpuTemp(statsObj);
    if (outCpuPct) *outCpuPct = cpuPct;
    if (outCpuTempC) *outCpuTempC = cpuTemp;

    // Parse system RAM (supports Beszel >=0.21.1 `mem: [total, used, ...]` bytes AND legacy `m`/`mu`/`mp` GB)
    double memTotG = 0.0;
    double memUsedG = 0.0;
    double memPct = statsObj.value(QStringLiteral("mp")).toDouble(0.0);
    const QJsonArray memArr = statsObj.value(QStringLiteral("mem")).toArray();
    if (memArr.size() >= 2 && memArr[0].toDouble(0.0) > 0.0) {
        memTotG = memArr[0].toDouble() / (1024.0 * 1024.0 * 1024.0);
        memUsedG = memArr[1].toDouble() / (1024.0 * 1024.0 * 1024.0);
        if (memPct <= 0.0 && memTotG > 0.0) memPct = 100.0 * memUsedG / memTotG;
    } else if (statsObj.contains(QStringLiteral("m"))) {
        memTotG = statsObj.value(QStringLiteral("m")).toDouble(0.0);
        memUsedG = statsObj.value(QStringLiteral("mu")).toDouble(0.0);
        if (memPct <= 0.0 && memTotG > 0.0) memPct = 100.0 * memUsedG / memTotG;
    }
    if (outMemPct) *outMemPct = qBound(0.0, memPct, 100.0);
    if (outMemUsedGiB) *outMemUsedGiB = memUsedG;
    if (outMemTotalGiB) *outMemTotalGiB = memTotG;

    const QJsonObject gMap = statsObj.value(QStringLiteral("g")).toObject();
    if (gMap.isEmpty()) {
        if (outName) *outName = QString();
        if (outTemp) *outTemp = 0;
        if (outUtil) *outUtil = 0;
        if (outUsedMiB) *outUsedMiB = 0;
        if (outTotalMiB) *outTotalMiB = 0;
        if (outPowerW) *outPowerW = 0.0;
        return statsObj.contains(QStringLiteral("cpu"));
    }

    QJsonObject bestGpu;
    double bestTotal = -1.0;
    for (auto it = gMap.constBegin(); it != gMap.constEnd(); ++it) {
        const QJsonObject g = it.value().toObject();
        const double mt = g.value(QStringLiteral("mt")).toDouble(0.0);
        if (bestGpu.isEmpty() || mt > bestTotal) {
            bestGpu = g;
            bestTotal = mt;
        }
    }

    const QString rawName = bestGpu.value(QStringLiteral("n")).toString();
    double mu = bestGpu.value(QStringLiteral("mu")).toDouble(0.0);
    double mt = bestGpu.value(QStringLiteral("mt")).toDouble(0.0);
    if (mt > 0.0 && mt < 256.0) {
        mu *= 1024.0;
        mt *= 1024.0;
    }

    if (outName) *outName = cleanGpuName(rawName);
    if (outUsedMiB) *outUsedMiB = qRound(mu);
    if (outTotalMiB) *outTotalMiB = qRound(mt);
    if (outUtil) *outUtil = qBound(0, qRound(bestGpu.value(QStringLiteral("u")).toDouble(0.0)), 100);
    if (outPowerW) {
        *outPowerW = bestGpu.contains(QStringLiteral("p"))
                         ? bestGpu.value(QStringLiteral("p")).toDouble(0.0)
                         : bestGpu.value(QStringLiteral("pp")).toDouble(0.0);
    }
    if (outTemp) *outTemp = extractGpuTemp(statsObj, bestGpu, rawName);
    return true;
}

} // namespace

GpuMonitor::GpuMonitor(QObject *parent) : QObject(parent) {
    m_nam = new QNetworkAccessManager(this);
    loadSettings();

    m_timer.setInterval(20000);
    connect(&m_timer, &QTimer::timeout, this, &GpuMonitor::pollNow);
    m_timer.start();
    QTimer::singleShot(1000, this, &GpuMonitor::pollNow);
}

void GpuMonitor::resetNetworkManager() {
    if (m_nam) {
        m_nam->clearConnectionCache();
        m_nam->clearAccessCache();
        m_nam->deleteLater();
    }
    m_nam = new QNetworkAccessManager(this);
}

QNetworkRequest GpuMonitor::makeRequest(const QUrl &url, bool withAuth) const {
    QNetworkRequest req(url);
    // Avoid Qt6 HTTP/2 stale connection pool zombies when TUN/Wi-Fi interfaces reset
    req.setAttribute(QNetworkRequest::Http2AllowedAttribute, false);
    req.setRawHeader("Connection", "close");
    req.setTransferTimeout(8000);
    if (withAuth && !m_token.isEmpty()) {
        req.setRawHeader("Authorization", m_token.toUtf8());
    }
    return req;
}

void GpuMonitor::handleTransientNetworkError(const QString &errStr, const QString &context,
                                             int httpStatus, const QByteArray &body) {
    m_inFlight = false;
    m_consecutiveNetErrors++;
    qWarning() << "[GpuMonitor]" << context << "http=" << httpStatus
               << "err=" << errStr << "body=" << body.left(240);
    // Always rebuild QNetworkAccessManager so dead sockets from TUN rebuilds / sleep are flushed
    resetNetworkManager();

    const QString shortReason = (httpStatus > 0)
                                    ? QStringLiteral("HTTP %1").arg(httpStatus)
                                    : (errStr.contains(QStringLiteral("canceled"), Qt::CaseInsensitive)
                                           ? QStringLiteral("请求超时")
                                           : errStr.left(26));
    const QString status = QStringLiteral("❌ %1（%2）：%3").arg(context, shortReason, errStr);
    if (m_consecutiveNetErrors < 3 && m_online) {
        // Brief hiccup (e.g. Clash TUN reload): keep last chart visible & fast-retry in 3s
        m_statusText = status;
        QTimer::singleShot(3000, this, &GpuMonitor::pollNow);
        return;
    }

    setOfflineWithError(QStringLiteral("重连中 · %1").arg(shortReason), status);
    if (m_consecutiveNetErrors <= 2) {
        QTimer::singleShot(4000, this, &GpuMonitor::pollNow);
    }
}

bool GpuMonitor::configured() const {
    return m_enabled && !normalizedBaseUrl().isEmpty() && !m_email.isEmpty() && !m_password.isEmpty();
}

QString GpuMonitor::normalizedBaseUrl() const {
    QString u = m_hubUrl.trimmed();
    while (u.endsWith('/')) u.chop(1);
    return u;
}

void GpuMonitor::loadSettings() {
    QSettings s("wl_shimeji", "wl_shimeji_qt");
    m_enabled = s.value("beszel/enabled", true).toBool();
    m_widgetVisible = s.value("beszel/widget_visible", true).toBool();
    m_cpuWidgetVisible = s.value("beszel/cpu_widget_visible", true).toBool();
    m_bumpEnabled = s.value("beszel/bump_enabled", true).toBool();
    m_hubUrl = s.value("beszel/url", QString()).toString().trimmed();
    m_email = s.value("beszel/email", QString()).toString().trimmed();
    m_password = s.value("beszel/password", QString()).toString();
    m_systemName = s.value("beszel/system_name", QString()).toString().trimmed();

    if (!m_enabled) {
        m_statusText = QStringLiteral("已关闭 Beszel 探针监控");
    } else if (!configured()) {
        m_statusText = QStringLiteral("请填写 Beszel 登录邮箱与密码后点击“保存并测试”");
    } else {
        m_statusText = QStringLiteral("等待首次拉取 Beszel 数据...");
    }
}

void GpuMonitor::saveSettings() {
    QSettings s("wl_shimeji", "wl_shimeji_qt");
    s.setValue("beszel/enabled", m_enabled);
    s.setValue("beszel/widget_visible", m_widgetVisible);
    s.setValue("beszel/cpu_widget_visible", m_cpuWidgetVisible);
    s.setValue("beszel/bump_enabled", m_bumpEnabled);
    s.setValue("beszel/url", normalizedBaseUrl());
    s.setValue("beszel/email", m_email);
    s.setValue("beszel/password", m_password);
    s.setValue("beszel/system_name", m_systemName);
    s.sync();

    const QString cfgPath = s.fileName();
    if (!cfgPath.isEmpty() && QFile::exists(cfgPath)) {
        QFile::setPermissions(cfgPath, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    }
}

void GpuMonitor::setWidgetVisible(bool visible) {
    if (m_widgetVisible == visible) return;
    m_widgetVisible = visible;
    saveSettings();
    emit configChanged();
}

void GpuMonitor::setCpuWidgetVisible(bool visible) {
    if (m_cpuWidgetVisible == visible) return;
    m_cpuWidgetVisible = visible;
    saveSettings();
    emit configChanged();
}

void GpuMonitor::setBumpEnabled(bool enabled) {
    if (m_bumpEnabled == enabled) return;
    m_bumpEnabled = enabled;
    saveSettings();
    emit configChanged();
}

void GpuMonitor::setConfig(bool enabled, const QString &hubUrl, const QString &email,
                           const QString &password, const QString &systemName,
                           bool widgetVisible, bool cpuWidgetVisible, bool bumpEnabled) {
    m_enabled = enabled;
    m_widgetVisible = widgetVisible;
    m_cpuWidgetVisible = cpuWidgetVisible;
    m_bumpEnabled = bumpEnabled;
    m_hubUrl = hubUrl.trimmed();
    m_email = email.trimmed();
    m_password = password;
    m_systemName = systemName.trimmed();
    saveSettings();

    m_token.clear();
    m_systemId.clear();
    m_lastRecordId.clear();
    m_history.clear();
    m_inFlight = false;
    m_authRetried = false;
    m_consecutiveNetErrors = 0;
    resetNetworkManager();

    emit configChanged();

    if (!m_enabled) {
        m_online = false;
        m_errorMsg.clear();
        m_statusText = QStringLiteral("已关闭 Beszel 探针监控");
        emit statsChanged();
        return;
    }

    if (!configured()) {
        m_online = false;
        m_errorMsg.clear();
        m_statusText = QStringLiteral("请填写 Beszel 地址、登录邮箱与密码");
        emit statsChanged();
        return;
    }

    m_errorMsg.clear();
    m_statusText = QStringLiteral("正在连接 Beszel 探针...");
    emit statsChanged();
    pollNow();
}

void GpuMonitor::setOfflineWithError(const QString &err, const QString &status) {
    m_inFlight = false;
    const bool changed = (m_online || m_errorMsg != err || m_statusText != status);
    m_online = false;
    m_errorMsg = err;
    m_statusText = status;
    if (changed) emit statsChanged();
}

void GpuMonitor::pollNow() {
    if (m_inFlight) return;
    if (!m_enabled || !configured()) {
        if (m_online || !m_errorMsg.isEmpty()) {
            m_online = false;
            m_errorMsg.clear();
            emit statsChanged();
        }
        return;
    }

    m_inFlight = true;
    m_authRetried = false;
    if (m_token.isEmpty()) {
        authenticate();
    } else if (m_systemId.isEmpty()) {
        fetchSystems();
    } else {
        fetchLatestStats(true, m_history.isEmpty() ? kMaxHistory : 1);
    }
}

void GpuMonitor::authenticate() {
    const QUrl url(normalizedBaseUrl() + QStringLiteral("/api/collections/users/auth-with-password"));
    QNetworkRequest req = makeRequest(url, false);
    req.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));

    QJsonObject body;
    body.insert(QStringLiteral("identity"), m_email);
    body.insert(QStringLiteral("password"), m_password);

    QNetworkReply *reply = m_nam->post(req, QJsonDocument(body).toJson(QJsonDocument::Compact));
    connect(reply, &QNetworkReply::finished, this, [this, reply]() {
        const int httpStatus = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QNetworkReply::NetworkError netErr = reply->error();
        const QString errStr = reply->errorString();
        const QByteArray data = reply->isOpen() ? reply->readAll() : QByteArray();
        reply->deleteLater();

        if (netErr != QNetworkReply::NoError) {
            if (httpStatus == 400 || httpStatus == 401 || httpStatus == 403) {
                m_token.clear();
                m_consecutiveNetErrors = 0;
                setOfflineWithError(
                    QStringLiteral("Beszel 账号或密码错误"),
                    QStringLiteral("❌ 登录失败（HTTP %1）：请检查 Beszel 邮箱和密码").arg(httpStatus));
            } else {
                handleTransientNetworkError(errStr, QStringLiteral("无法连接 Beszel"), httpStatus, data);
            }
            return;
        }

        const QJsonObject obj = QJsonDocument::fromJson(data).object();
        const QString tok = obj.value(QStringLiteral("token")).toString();
        if (tok.isEmpty()) {
            setOfflineWithError(
                QStringLiteral("Beszel 返回无效令牌"),
                QStringLiteral("❌ 登录响应缺少 token，请确认 Beszel 地址是否正确"));
            return;
        }

        m_token = tok;
        fetchSystems();
    });
}

void GpuMonitor::fetchSystems() {
    QUrl url(normalizedBaseUrl() + QStringLiteral("/api/collections/systems/records"));
    QUrlQuery q;
    q.addQueryItem(QStringLiteral("perPage"), QStringLiteral("50"));
    url.setQuery(q);

    QNetworkRequest req = makeRequest(url, true);

    QNetworkReply *reply = m_nam->get(req);
    connect(reply, &QNetworkReply::finished, this, [this, reply]() {
        const int httpStatus = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QNetworkReply::NetworkError netErr = reply->error();
        const QString errStr = reply->errorString();
        const QByteArray data = reply->isOpen() ? reply->readAll() : QByteArray();
        reply->deleteLater();

        if (httpStatus == 401 || httpStatus == 403) {
            m_token.clear();
            if (!m_authRetried) {
                m_authRetried = true;
                authenticate();
                return;
            }
            setOfflineWithError(
                QStringLiteral("Beszel 认证失效"),
                QStringLiteral("❌ Beszel 认证失效（HTTP %1）").arg(httpStatus));
            return;
        }

        if (netErr != QNetworkReply::NoError) {
            handleTransientNetworkError(errStr, QStringLiteral("拉取客户端列表失败"), httpStatus, data);
            return;
        }

        const QJsonArray items = QJsonDocument::fromJson(data).object().value(QStringLiteral("items")).toArray();
        if (items.isEmpty()) {
            setOfflineWithError(
                QStringLiteral("Beszel 中暂无客户端"),
                QStringLiteral("⚠ Beszel 已登录，但未找到任何监控客户端"));
            return;
        }

        QJsonObject chosen;
        const QString filter = m_systemName.trimmed().toLower();

        if (!filter.isEmpty()) {
            for (const QJsonValue &v : items) {
                const QJsonObject sys = v.toObject();
                const QString nm = sys.value(QStringLiteral("name")).toString().toLower();
                const QString hs = sys.value(QStringLiteral("host")).toString().toLower();
                if (nm == filter || hs == filter) {
                    chosen = sys;
                    break;
                }
            }
            if (chosen.isEmpty()) {
                for (const QJsonValue &v : items) {
                    const QJsonObject sys = v.toObject();
                    const QString nm = sys.value(QStringLiteral("name")).toString().toLower();
                    const QString hs = sys.value(QStringLiteral("host")).toString().toLower();
                    if (nm.contains(filter) || hs.contains(filter)) {
                        chosen = sys;
                        break;
                    }
                }
            }
        }

        if (chosen.isEmpty() && filter.isEmpty()) {
            for (const QJsonValue &v : items) {
                const QJsonObject sys = v.toObject();
                const QJsonObject info = sys.value(QStringLiteral("info")).toObject();
                if (sys.value(QStringLiteral("status")).toString() == QLatin1String("up") &&
                    info.contains(QStringLiteral("g"))) {
                    chosen = sys;
                    break;
                }
            }
            if (chosen.isEmpty()) {
                for (const QJsonValue &v : items) {
                    const QJsonObject sys = v.toObject();
                    if (sys.value(QStringLiteral("status")).toString() == QLatin1String("up")) {
                        chosen = sys;
                        break;
                    }
                }
            }
            if (chosen.isEmpty()) {
                chosen = items.first().toObject();
            }
        }

        if (chosen.isEmpty()) {
            setOfflineWithError(
                QStringLiteral("未找到客户端「%1」").arg(m_systemName),
                QStringLiteral("⚠ 未在 Beszel 中找到名称匹配「%1」的客户端").arg(m_systemName));
            return;
        }

        m_systemId = chosen.value(QStringLiteral("id")).toString();
        m_hostLabel = chosen.value(QStringLiteral("name")).toString();
        if (m_hostLabel.isEmpty()) m_hostLabel = QStringLiteral("工作站");

        if (chosen.value(QStringLiteral("status")).toString() != QLatin1String("up")) {
            setOfflineWithError(
                QString(),
                QStringLiteral("⏸ 客户端 %1 当前处于离线状态").arg(m_hostLabel));
            return;
        }

        fetchLatestStats(true, m_history.isEmpty() ? kMaxHistory : 1);
    });
}

void GpuMonitor::fetchLatestStats(bool filterOneMin, int perPage) {
    const QString filterExpr = filterOneMin
                                   ? QStringLiteral("(system='%1'&&type='1m')").arg(m_systemId)
                                   : QStringLiteral("(system='%1')").arg(m_systemId);
    const QString encodedFilter = QString::fromUtf8(QUrl::toPercentEncoding(filterExpr));
    const QUrl url = QUrl::fromEncoded(
        (normalizedBaseUrl() + QStringLiteral("/api/collections/system_stats/records?filter=") +
         encodedFilter + QStringLiteral("&sort=-created&perPage=") + QString::number(perPage))
            .toUtf8());

    QNetworkRequest req = makeRequest(url, true);

    QNetworkReply *reply = m_nam->get(req);
    connect(reply, &QNetworkReply::finished, this, [this, reply, filterOneMin, perPage]() {
        const int httpStatus = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QNetworkReply::NetworkError netErr = reply->error();
        const QString errStr = reply->errorString();
        const QByteArray data = reply->isOpen() ? reply->readAll() : QByteArray();
        reply->deleteLater();

        if (httpStatus == 401 || httpStatus == 403) {
            m_token.clear();
            if (!m_authRetried) {
                m_authRetried = true;
                authenticate();
                return;
            }
            setOfflineWithError(
                QStringLiteral("Beszel 认证失效"),
                QStringLiteral("❌ Beszel 认证失效（HTTP %1）").arg(httpStatus));
            return;
        }

        if (netErr != QNetworkReply::NoError) {
            handleTransientNetworkError(errStr, QStringLiteral("拉取监控数据失败"), httpStatus, data);
            return;
        }

        const QJsonArray items = QJsonDocument::fromJson(data).object().value(QStringLiteral("items")).toArray();
        if (items.isEmpty()) {
            if (filterOneMin) {
                fetchLatestStats(false, perPage);
                return;
            }
            setOfflineWithError(
                QString(),
                QStringLiteral("⚠ 客户端 %1 暂无历史监控记录").arg(m_hostLabel));
            return;
        }

        QString nextName;
        int nextTemp = 0;
        int nextUtil = 0;
        int nextUsed = 0;
        int nextTotal = 0;
        double nextPower = 0.0;
        int nextCpuPct = 0;
        int nextCpuTemp = 0;
        double nextMemPct = 0.0;
        double nextMemUsedG = 0.0;
        double nextMemTotG = 0.0;

        const QJsonObject newestRec = items.first().toObject();
        if (!parseMetricsFromRecord(newestRec, &nextName, &nextTemp, &nextUtil,
                                    &nextUsed, &nextTotal, &nextPower,
                                    &nextCpuPct, &nextCpuTemp,
                                    &nextMemPct, &nextMemUsedG, &nextMemTotG)) {
            setOfflineWithError(
                QStringLiteral("%1 监控数据为空").arg(m_hostLabel),
                QStringLiteral("⚠ 已连上 %1，但最新记录中没有 CPU/GPU 数据").arg(m_hostLabel));
            return;
        }

        const QString newestId = newestRec.value(QStringLiteral("id")).toString();

        // Populate or append rolling history (items are sorted newest-first)
        if (m_history.isEmpty() || perPage > 1) {
            QVector<GpuSample> hist;
            hist.reserve(items.size());
            for (int i = items.size() - 1; i >= 0; --i) {
                int u = 0, t = 0, used = 0, tot = 0, cp = 0, ct = 0;
                double pw = 0.0, mp = 0.0, muG = 0.0, mtG = 0.0;
                if (parseMetricsFromRecord(items[i].toObject(), nullptr, &t, &u,
                                           &used, &tot, &pw, &cp, &ct,
                                           &mp, &muG, &mtG)) {
                    GpuSample smp;
                    smp.utilPct = u;
                    smp.tempC = t;
                    smp.powerW = pw;
                    smp.vramPct = (tot > 0) ? qBound(0.0, 100.0 * used / tot, 100.0) : 0.0;
                    smp.cpuPct = cp;
                    smp.cpuTempC = ct;
                    smp.memPct = mp;
                    hist.append(smp);
                }
            }
            if (!hist.isEmpty()) {
                m_history = hist;
            }
        } else {
            GpuSample smp;
            smp.utilPct = nextUtil;
            smp.tempC = nextTemp;
            smp.powerW = nextPower;
            smp.vramPct = (nextTotal > 0) ? qBound(0.0, 100.0 * nextUsed / nextTotal, 100.0) : 0.0;
            smp.cpuPct = nextCpuPct;
            smp.cpuTempC = nextCpuTemp;
            smp.memPct = nextMemPct;
            if (!newestId.isEmpty() && newestId == m_lastRecordId && !m_history.isEmpty()) {
                m_history.last() = smp;
            } else {
                m_history.append(smp);
                while (m_history.size() > kMaxHistory) {
                    m_history.removeFirst();
                }
            }
        }
        m_lastRecordId = newestId;

        m_inFlight = false;
        m_consecutiveNetErrors = 0;
        const QString nextStatus = QStringLiteral("✅ 已连接 %1 · CPU %2% · 内存 %3% · %4 %5%6% · %7W · 显存 %8/%9 GiB")
                                       .arg(m_hostLabel)
                                       .arg(nextCpuPct)
                                       .arg(nextMemPct, 0, 'f', 0)
                                       .arg(nextName.isEmpty() ? QStringLiteral("GPU") : nextName,
                                            nextTemp > 0 ? QStringLiteral("%1°C ").arg(nextTemp) : QString())
                                       .arg(nextUtil)
                                       .arg(qRound(nextPower))
                                       .arg(nextUsed / 1024.0, 0, 'f', 1)
                                       .arg(nextTotal / 1024.0, 0, 'f', 1);

        m_online = true;
        m_errorMsg.clear();
        m_statusText = nextStatus;
        m_gpuName = nextName;
        m_cpuPct = nextCpuPct;
        m_cpuTempC = nextCpuTemp;
        m_memPct = nextMemPct;
        m_memUsedGiB = nextMemUsedG;
        m_memTotalGiB = nextMemTotG;
        m_tempC = nextTemp;
        m_utilPct = nextUtil;
        m_vramUsedMiB = nextUsed;
        m_vramTotalMiB = nextTotal;
        m_powerW = nextPower;

        emit statsChanged();
    });
}
