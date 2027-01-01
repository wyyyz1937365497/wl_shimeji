#pragma once

#include <QNetworkAccessManager>
#include <QObject>
#include <QString>
#include <QTimer>
#include <QVector>

struct GpuSample {
    int utilPct = 0;
    int tempC = 0;
    double powerW = 0.0;
    double vramPct = 0.0;
    int cpuPct = 0;
    int cpuTempC = 0;
    double memPct = 0.0;
};

// Polls workstation GPU metrics (temperature, utilization, VRAM, power)
// asynchronously from a Beszel Hub (PocketBase REST API), including
// rolling history for live sparkline / bar chart rendering.
class GpuMonitor : public QObject {
    Q_OBJECT
public:
    explicit GpuMonitor(QObject *parent = nullptr);

    // Persisted configuration
    bool enabled() const { return m_enabled; }
    bool widgetVisible() const { return m_widgetVisible; }
    bool cpuWidgetVisible() const { return m_cpuWidgetVisible; }
    bool bumpEnabled() const { return m_bumpEnabled; }
    QString hubUrl() const { return m_hubUrl; }
    QString email() const { return m_email; }
    QString password() const { return m_password; }
    QString systemName() const { return m_systemName; }
    bool configured() const;

    void setConfig(bool enabled, const QString &hubUrl, const QString &email,
                   const QString &password, const QString &systemName,
                   bool widgetVisible = true, bool cpuWidgetVisible = true,
                   bool bumpEnabled = true);
    void setWidgetVisible(bool visible);
    void setCpuWidgetVisible(bool visible);
    void setBumpEnabled(bool enabled);

    // Live state
    bool online() const { return m_online; }
    bool hasError() const { return !m_errorMsg.isEmpty(); }
    QString errorMsg() const { return m_errorMsg; }
    QString statusText() const { return m_statusText; }

    QString hostLabel() const { return m_hostLabel; }
    QString gpuName() const { return m_gpuName; }
    int cpuPct() const { return m_cpuPct; }
    int cpuTempC() const { return m_cpuTempC; }
    double memPct() const { return m_memPct; }
    double memUsedGiB() const { return m_memUsedGiB; }
    double memTotalGiB() const { return m_memTotalGiB; }
    int tempC() const { return m_tempC; }
    int utilPct() const { return m_utilPct; }
    int vramUsedMiB() const { return m_vramUsedMiB; }
    int vramTotalMiB() const { return m_vramTotalMiB; }
    double powerW() const { return m_powerW; }
    const QVector<GpuSample> &history() const { return m_history; }

public slots:
    void pollNow();

signals:
    void statsChanged();
    void configChanged();

private:
    void loadSettings();
    void saveSettings();
    QString normalizedBaseUrl() const;

    void authenticate();
    void fetchSystems();
    void fetchLatestStats(bool filterOneMin = true, int perPage = 1);
    void setOfflineWithError(const QString &err, const QString &status);
    void handleTransientNetworkError(const QString &errStr, const QString &context,
                                     int httpStatus = 0, const QByteArray &body = {});
    void resetNetworkManager();
    QNetworkRequest makeRequest(const QUrl &url, bool withAuth = false) const;

    QNetworkAccessManager *m_nam = nullptr;
    QTimer m_timer;
    bool m_inFlight = false;
    bool m_authRetried = false;
    int m_consecutiveNetErrors = 0;

    // Config
    bool m_enabled = true;
    bool m_widgetVisible = true;
    bool m_cpuWidgetVisible = true;
    bool m_bumpEnabled = true;
    QString m_hubUrl;
    QString m_email;
    QString m_password;
    QString m_systemName;

    // Auth / resolved target cache
    QString m_token;
    QString m_systemId;
    QString m_lastRecordId;

    // Live metrics
    bool m_online = false;
    QString m_errorMsg;
    QString m_statusText;
    QString m_hostLabel = QStringLiteral("工作站");
    QString m_gpuName;
    int m_cpuPct = 0;
    int m_cpuTempC = 0;
    double m_memPct = 0.0;
    double m_memUsedGiB = 0.0;
    double m_memTotalGiB = 0.0;
    int m_tempC = 0;
    int m_utilPct = 0;
    int m_vramUsedMiB = 0;
    int m_vramTotalMiB = 0;
    double m_powerW = 0.0;
    QVector<GpuSample> m_history;
};
