#pragma once

#include <QObject>
#include <QElapsedTimer>
#include <QHash>
#include <QJsonObject>
#include <QTimer>
#include <QVariant>
#include <array>
#include <deque>

// The only history buffer is held by the dashboard, never persisted automatically.
class ProfilerModel final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool enabled READ enabled WRITE setEnabled NOTIFY enabledChanged)
    Q_PROPERTY(bool monitorBackground READ monitorBackground WRITE setMonitorBackground NOTIFY monitorBackgroundChanged)
    Q_PROPERTY(QString serial READ serial WRITE setSerial NOTIFY serialChanged)
    Q_PROPERTY(bool available READ available NOTIFY availableChanged)
    Q_PROPERTY(bool paused READ paused WRITE setPaused NOTIFY pausedChanged)
    Q_PROPERTY(int rangeSeconds READ rangeSeconds WRITE setRangeSeconds NOTIFY rangeSecondsChanged)
    Q_PROPERTY(QVariantList rows READ rows NOTIFY dataChanged)
    Q_PROPERTY(QVariantList latest READ latest NOTIFY dataChanged)
    Q_PROPERTY(int sampleCount READ sampleCount NOTIFY dataChanged)
    Q_PROPERTY(qint64 nowElapsedMs READ nowElapsedMs NOTIFY dataChanged)
    Q_PROPERTY(QString exportError READ exportError NOTIFY exportErrorChanged)
public:
    explicit ProfilerModel(QObject *parent = nullptr);
    static constexpr int MaxSamples = 900, MaxTracked = 8;
    bool enabled() const { return m_enabled; }
    bool monitorBackground() const { return m_background; }
    QString serial() const { return m_serial; }
    bool available() const { return m_available; }
    bool paused() const { return m_paused; }
    int rangeSeconds() const { return m_range; }
    QString exportError() const { return m_exportError; }
    void setEnabled(bool v);
    void setMonitorBackground(bool v);
    void setSerial(const QString &v);
    void setAvailable(bool v);
    void setPaused(bool v);
    void setRangeSeconds(int v);
    bool wants(const QString &serial) const;
    void sessionState(const QString &serial, const QString &id, qint64 generation, bool streaming);
    bool ingest(const QString &serial, const QString &id, qint64 generation, const QJsonObject &snapshot);
    QVariantList rows() const;
    QVariantList latest() const;
    int sampleCount() const;
    qint64 nowElapsedMs() const;
    Q_INVOKABLE bool exportWindow(const QString &path);

signals:
    void enabledChanged();
    void monitorBackgroundChanged();
    void serialChanged();
    void availableChanged();
    void pausedChanged();
    void rangeSecondsChanged();
    void dataChanged();
    void exportErrorChanged();

private:
    struct Metric { QVariant value; qint64 age = -1; QString status = QStringLiteral("unavailable"); };
    struct Sample { qint64 generation = -1, seq = -1, elapsed = 0; std::array<Metric,7> metrics; };
    struct History {
        QString id;
        qint64 generation = -1, lastSeq = -1, lastElapsed = -1, received = 0, used = 0;
        bool streaming = false;
        std::deque<Sample> points;
    };
    const History *selected() const;
    qint64 now(const History *history) const;
    QVariantList windowRows(const History *history, qint64 edge) const;
    QVariantList metricRows(const Sample &sample, qint64 extraAge = 0) const;
    Sample gap(qint64 generation, qint64 time) const;
    void append(History &history, Sample sample);
    void changed();
    void clearPause();
    void setExportError(const QString &error);
    QHash<QString,History> m_histories;
    QString m_serial, m_exportError;
    QElapsedTimer m_clock;
    QTimer m_timer;
    bool m_enabled = false, m_background = false, m_available = false, m_paused = false;
    int m_range = 60, m_frozenCount = 0;
    qint64 m_frozenEdge = 0;
    QVariantList m_frozenRows, m_frozenLatest;
};
