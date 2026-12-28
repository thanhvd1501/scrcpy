#pragma once

#include "profiler.h"
#include <QObject>
#include <QVariant>
#include <QHash>
#include <QJsonObject>
#include <QTimer>

class QProcess;

/** JSONL v1 session manager bridge. All operations use QProcess argv, not a shell. */
class SessionBridge final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList devices READ devices NOTIFY devicesChanged)
    Q_PROPERTY(bool connected READ connected NOTIFY connectedChanged)
    Q_PROPERTY(QString error READ error NOTIFY errorChanged)
    Q_PROPERTY(bool shuttingDown READ shuttingDown NOTIFY shuttingDownChanged)
    Q_PROPERTY(bool anySessionsActive READ anySessionsActive NOTIFY devicesChanged)

public:
    explicit SessionBridge(QObject *parent = nullptr);
    ~SessionBridge() override;

    void configure(const QString &manager, const QString &adb, const QString &defaultProfile);
    QVariantList devices() const { return m_published; }
    bool connected() const { return m_connected; }
    QString error() const { return m_error; }
    bool shuttingDown() const { return m_shuttingDown; }
    bool anySessionsActive() const;
    ProfilerModel *profiler() { return &m_profiler; }

    Q_INVOKABLE bool profileInUse(const QString &path) const;
    Q_INVOKABLE void refresh();
    Q_INVOKABLE void startSession(const QString &serial, const QString &profilePath, bool record, bool autoRetry);
    Q_INVOKABLE void stopSession(const QString &serial);
    Q_INVOKABLE void retrySession(const QString &serial);
    Q_INVOKABLE void shutdown();
    Q_INVOKABLE void forceShutdown();

signals:
    void devicesChanged();
    void connectedChanged();
    void errorChanged();
    void shuttingDownChanged();
    void shutdownFinished();
    void shutdownTimeout();

private:
    struct Manager;
    struct Session {
        QString serial;
        QString model;
        QString id;
        QString profile;
        QString codec;
        int fps = 0;
        bool audioOnly = false;
        bool presentation = false;
        bool record = false;
        QString state = QStringLiteral("idle");
        QString previousState;
        QString command;
        QString commandId;
        QString previousCommandId;
        bool commandPending = false;
        QString metricsId;
        int metricsSentTick = 0;
        bool metricsProfilerRequested = false;
        int actualSampleTick = 0;
        QVariant codecActual;
        QVariant fpsActual;
        QString error;
        QString recordingPath;
        qint64 generation = -1;
        int attempts = 0;
        QVariant pid;
        QVariant streamingMs;
        QVariant retryInMs;
    };

    static bool active(const Session &session);
    static QString canonical(const QString &path);
    static bool readProfile(Session &session);
    Manager *manager(const QString &path);
    void launch(Manager *manager);
    void processExited(Manager *manager, const QString &error);
    void readOutput(Manager *manager);
    void drainError(Manager *manager);
    void acceptLine(Manager *manager, const QByteArray &line);
    void protocolError(Manager *manager, const QString &error);
    QString send(Manager *manager, const QString &type, const QString &sessionId,
                 const QJsonObject &fields = {});
    void setConnected(bool connected);
    void setError(const QString &error);
    void updateProfilerAvailability();
    void publish();
    void tick();
    void maybeFinishShutdown();

    QString m_executable;
    QString m_adb;
    QString m_defaultProfile;
    QHash<QString, Manager *> m_managers;
    QHash<QString, QVariantMap> m_deviceMap;
    QHash<QString, Session> m_sessions;
    QVariantList m_published;
    ProfilerModel m_profiler;
    QTimer m_timer;
    QTimer m_shutdownTimer;
    quint64 m_nextId = 0;
    int m_tick = 0;
    bool m_dirty = false;
    bool m_connected = false;
    QString m_error;
    bool m_shuttingDown = false;
    bool m_shutdownReported = false;
    bool m_destroying = false;
};
