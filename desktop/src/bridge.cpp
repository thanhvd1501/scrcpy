#include "bridge.h"

#include <QDebug>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QProcess>
#include <QSet>

#include <algorithm>

namespace {
constexpr qsizetype MaxLine = 16 * 1024;
constexpr qsizetype MaxRead = 256 * 1024;
constexpr qsizetype MaxWrite = 128 * 1024;
constexpr int MaxManagers = 8;
constexpr int MaxSessions = 128;

QString str(const QJsonObject &obj, const char *key) {
    return obj.value(QLatin1String(key)).toString();
}

QVariant number(const QJsonValue &value) {
    const qint64 n = value.toInteger(-1);
    return n < 0 ? QVariant() : QVariant::fromValue(n);
}

bool idValid(const QString &id, bool emptyAllowed = false) {
    if (id.isEmpty()) return emptyAllowed;
    if (id.size() > 64) return false;
    for (QChar c : id) {
        ushort u = c.unicode();
        if (!(u >= '0' && u <= '9') && !(u >= 'a' && u <= 'z') && !(u >= 'A' && u <= 'Z')
                && u != '.' && u != '_' && u != '-') return false;
    }
    return true;
}
}

struct SessionBridge::Manager {
    QProcess *process = nullptr;
    QString profile;
    QByteArray line;
    QByteArray pendingWrites;
    QString listRequest;
    int listSentTick = 0;
    bool discardLine = false;
    bool exited = true;
    bool profilerAvailable = false;
};

SessionBridge::SessionBridge(QObject *parent) : QObject(parent) {
    m_timer.setInterval(250);
    connect(&m_timer, &QTimer::timeout, this, &SessionBridge::tick);
    m_timer.start();
    connect(&m_profiler,&ProfilerModel::serialChanged,this,&SessionBridge::updateProfilerAvailability);
    m_shutdownTimer.setSingleShot(true);
    m_shutdownTimer.setInterval(8000);
    connect(&m_shutdownTimer, &QTimer::timeout, this, [this] {
        setError(QStringLiteral("shutdown_timeout_recording_may_be_incomplete"));
        emit shutdownTimeout();
    });
}

SessionBridge::~SessionBridge() {
    m_destroying = true;
    m_timer.stop();
    m_shutdownTimer.stop();
    for (Manager *m : m_managers) m->process->closeWriteChannel();
    QElapsedTimer deadline;
    deadline.start();
    for (Manager *m : m_managers) {
        if (m->process->state() != QProcess::NotRunning) {
            m->process->waitForFinished(qMax(0, 7000 - int(deadline.elapsed())));
        }
    }
    for (Manager *m : m_managers) {
        if (m->process->state() != QProcess::NotRunning) {
            qWarning("Session manager did not exit: recording may be incomplete");
            m->process->kill();
            m->process->waitForFinished(1000);
        }
        m->process->disconnect(this);
        delete m->process;
        delete m;
    }
}

QString SessionBridge::canonical(const QString &path) {
    if (path.isEmpty() || !QDir::isAbsolutePath(path)) return {};
    return QFileInfo(path).canonicalFilePath();
}

bool SessionBridge::readProfile(Session &s) {
    QFile file(s.profile);
    if (!file.open(QIODevice::ReadOnly) || file.size() > 32768) return false;
    const auto profile = QJsonDocument::fromJson(file.read(32769)).object();
    if (profile.value(QStringLiteral("version")).toInt() != 1) return false;
    s.audioOnly = profile.value(QStringLiteral("audio_only")).toBool(false);
    s.presentation = !s.audioOnly && profile.value("session_options").toObject().value("presentation").toBool(false);
    s.codec = s.audioOnly ? QStringLiteral("audio only") : profile.value(QStringLiteral("codec")).toString(QStringLiteral("h264"));
    s.fps = s.audioOnly ? 0 : profile.value(QStringLiteral("fps")).toInt(60);
    return true;
}

bool SessionBridge::active(const Session &s) {
    return s.state == QStringLiteral("opening") || s.state == QStringLiteral("streaming")
        || s.state == QStringLiteral("retry_wait") || s.state == QStringLiteral("stopping");
}

bool SessionBridge::anySessionsActive() const {
    return std::any_of(m_sessions.cbegin(), m_sessions.cend(), [](const Session &s) { return active(s); });
}

void SessionBridge::setConnected(bool value) {
    if (m_connected == value) return;
    m_connected = value;
    if (!m_destroying) emit connectedChanged();
}

void SessionBridge::setError(const QString &value) {
    if (m_error == value) return;
    m_error = value;
    if (!m_destroying) emit errorChanged();
}

void SessionBridge::configure(const QString &managerPath, const QString &adb, const QString &defaultProfile) {
    if (m_shuttingDown || !m_managers.isEmpty()) return;
    m_executable = canonical(managerPath);
    m_adb = canonical(adb);
    m_defaultProfile = canonical(defaultProfile);
    if (m_executable.isEmpty() || m_adb.isEmpty() || m_defaultProfile.isEmpty()
            || !QFileInfo(m_executable).isFile() || !QFileInfo(m_adb).isFile() || !QFileInfo(m_defaultProfile).isFile()) {
        setError(QStringLiteral("invalid_manager_adb_or_profile_path"));
        return;
    }
    refresh();
}

SessionBridge::Manager *SessionBridge::manager(const QString &path) {
    if (Manager *m = m_managers.value(path, nullptr)) return m;
    if (m_shuttingDown || m_managers.size() >= MaxManagers) {
        setError(QStringLiteral("profile_manager_limit"));
        return nullptr;
    }
    auto *m = new Manager;
    m->profile = path;
    m->process = new QProcess(this);
    auto *p = m->process;
    p->setProcessChannelMode(QProcess::SeparateChannels);
    m_managers.insert(path, m);
    connect(p, &QProcess::started, this, [this, m] {
        if (m_shuttingDown) {
            m->pendingWrites.clear();
            m->process->closeWriteChannel();
            return;
        }
        if (!m->pendingWrites.isEmpty()) {
            const auto bytes = m->pendingWrites.size();
            if (m->process->write(m->pendingWrites) != bytes) {
                protocolError(m, QStringLiteral("manager_write_failed"));
                m->process->closeWriteChannel();
            }
            m->pendingWrites.clear();
        }
    });
    connect(p, &QProcess::readyReadStandardOutput, this, [this, m] { readOutput(m); });
    connect(p, &QProcess::readyReadStandardError, this, [this, m] { drainError(m); });
    connect(p, &QProcess::errorOccurred, this, [this, m](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart) processExited(m, QStringLiteral("manager_failed_to_start"));
        else if (e == QProcess::ReadError || e == QProcess::WriteError) {
            protocolError(m, QStringLiteral("manager_io_error"));
            m->process->closeWriteChannel();
        }
    });
    connect(p, &QProcess::finished, this, [this, m](int code, QProcess::ExitStatus status) {
        readOutput(m);
        drainError(m);
        const bool normal = code == 0 && status == QProcess::NormalExit;
        processExited(m, m_shuttingDown && normal ? QString()
                          : status == QProcess::CrashExit ? QStringLiteral("manager_crashed")
                          : QStringLiteral("manager_exited_%1").arg(code));
    });
    return m;
}

void SessionBridge::launch(Manager *m) {
    if (m_shuttingDown || m->process->state() != QProcess::NotRunning) return;
    m->line.clear();
    m->discardLine = false;
    m->pendingWrites.clear();
    m->listRequest.clear();
    m->exited = false;
    m->profilerAvailable = false;
    m->process->start(m_executable, {QStringLiteral("serve"), m->profile, m_adb});
}

void SessionBridge::processExited(Manager *m, const QString &why) {
    if (m->exited) return;
    m->exited = true;
    m->profilerAvailable = false;
    m->pendingWrites.clear();
    m->listRequest.clear();
    m->line.clear();
    m->discardLine = false;
    if (m->profile == m_defaultProfile) setConnected(false);
    if (!why.isEmpty()) setError(why);
    for (Session &s : m_sessions) {
        if (s.profile != m->profile) continue;
        s.commandId.clear();
        s.previousCommandId.clear();
        s.metricsId.clear();
        m_profiler.sessionState(s.serial,s.id,s.generation,false);
        s.codecActual = QVariant();
        s.fpsActual = QVariant();
        if (active(s)) {
            s.error = why.isEmpty() ? s.error : why;
            s.state = why.isEmpty() ? QStringLiteral("idle") : QStringLiteral("error");
            s.pid = {};
            s.retryInMs = {};
            s.streamingMs = {};
            s.metricsId.clear();
            s.codecActual = QVariant();
            s.fpsActual = QVariant();
            s.commandId.clear();
        }
    }
    m_dirty = true;
    updateProfilerAvailability();
    maybeFinishShutdown();
}

void SessionBridge::protocolError(Manager *m, const QString &why) {
    setError(why);
    if (m->profile == m_defaultProfile) setConnected(false);
}

void SessionBridge::drainError(Manager *m) {
    // Diagnostic output is deliberately not a protocol or a state oracle. Discard
    // without keeping unbounded logs (or exposing paths/serials in the UI).
    m->process->setReadChannel(QProcess::StandardError);
    qsizetype consumed = 0;
    while (m->process->bytesAvailable() && consumed < MaxRead) {
        const auto bytes = m->process->read(4096);
        if (bytes.isEmpty()) break;
        consumed += bytes.size();
    }
    const bool more = m->process->bytesAvailable() > 0;
    m->process->setReadChannel(QProcess::StandardOutput);
    if (more && !m_destroying) QTimer::singleShot(0, this, [this, m] { drainError(m); });
}

void SessionBridge::readOutput(Manager *m) {
    m->process->setReadChannel(QProcess::StandardOutput);
    qsizetype consumed = 0;
    while (m->process->bytesAvailable() && consumed < MaxRead) {
        const auto bytes = m->process->read(4096);
        if (bytes.isEmpty()) break;
        consumed += bytes.size();
        for (char c : bytes) {
            if (c == '\n') {
                if (!m->exited && !m->discardLine && !m->line.isEmpty()) acceptLine(m, m->line);
                m->line.clear();
                m->discardLine = false;
            } else if (!m->discardLine) {
                if (m->line.size() == MaxLine) {
                    m->line.clear();
                    m->discardLine = true;
                    protocolError(m, QStringLiteral("manager_line_too_long"));
                } else m->line.append(c);
            }
        }
    }
    if (m->process->bytesAvailable() && !m_destroying) QTimer::singleShot(0, this, [this, m] { readOutput(m); });
}

QString SessionBridge::send(Manager *m, const QString &type, const QString &sessionId, const QJsonObject &fields) {
    if (!m || m_shuttingDown || m->exited || m->process->state() == QProcess::NotRunning) return {};
    const QString id = QStringLiteral("r%1").arg(++m_nextId);
    QJsonObject command = fields;
    command.insert(QStringLiteral("version"), 1);
    command.insert(QStringLiteral("request_id"), id);
    command.insert(QStringLiteral("session_id"), sessionId);
    command.insert(QStringLiteral("type"), type);
    auto bytes = QJsonDocument(command).toJson(QJsonDocument::Compact) + '\n';
    if (bytes.size() > MaxLine || m->pendingWrites.size() + m->process->bytesToWrite() + bytes.size() > MaxWrite) {
        protocolError(m, QStringLiteral("manager_request_limit"));
        return {};
    }
    if (m->process->state() == QProcess::Starting) m->pendingWrites += bytes;
    else if (m->process->write(bytes) != bytes.size()) {
        protocolError(m, QStringLiteral("manager_write_failed"));
        m->process->closeWriteChannel();
        return {};
    }
    return id;
}

void SessionBridge::acceptLine(Manager *m, const QByteArray &line) {
    QJsonParseError parse;
    const auto doc = QJsonDocument::fromJson(line, &parse);
    if (parse.error != QJsonParseError::NoError || !doc.isObject()) {
        protocolError(m, QStringLiteral("invalid_json"));
        return;
    }
    const auto obj = doc.object();
    const auto type = str(obj, "type");
    const auto req = str(obj, "request_id");
    const auto sid = str(obj, "session_id");
    if (obj.value(QStringLiteral("version")).toInt() != 1
            || !obj.value(QStringLiteral("request_id")).isString() || !obj.value(QStringLiteral("session_id")).isString()
            || !idValid(req, true) || !idValid(sid, true)) {
        protocolError(m, QStringLiteral("invalid_protocol_envelope"));
        return;
    }
    if (sid.isEmpty()) {
        if (type == "devices" || type == "devices_changed") {
            if (m->profile != m_defaultProfile) return;
            if (type == "devices" && req != m->listRequest) return;
            if (type == "devices_changed" && !req.isEmpty()) return;
            const auto value = obj.value(QStringLiteral("devices"));
            if (!value.isArray()) {
                protocolError(m, QStringLiteral("invalid_device_snapshot"));
                return;
            }
            QHash<QString, QVariantMap> fresh;
            for (const auto &entry : value.toArray()) {
                const auto d = entry.toObject();
                const QString serial = str(d, "serial");
                const QString state = str(d, "state");
                if (serial.isEmpty() || serial.size() > 512 || state.isEmpty() || fresh.contains(serial)) {
                    protocolError(m, QStringLiteral("invalid_device_snapshot"));
                    return;
                }
                fresh.insert(serial, QVariantMap{{"serial", serial}, {"model", str(d, "model")}, {"state", state}});
            }
            if (type == "devices") {
                m->listRequest.clear();
                m->profilerAvailable = obj.value("capabilities").toArray().contains(QJsonValue("profiler_v1"));
                updateProfilerAvailability();
            }
            if (m_deviceMap != fresh) {
                m_deviceMap = fresh;
                m_dirty = true;
            }
            if (!m_shuttingDown) setConnected(true);
            setError({});
        } else if (type == "error") {
            if (!req.isEmpty() && req == m->listRequest) m->listRequest.clear();
            const auto code = str(obj, "code");
            if (m->profile == m_defaultProfile) protocolError(m, code.isEmpty() ? QStringLiteral("manager_error") : code);
            else setError(code);
        } else protocolError(m, QStringLiteral("unknown_event"));
        return;
    }
    auto found = std::find_if(m_sessions.begin(), m_sessions.end(), [m, &sid](const Session &s) {
        return s.id == sid && s.profile == m->profile;
    });
    if (found == m_sessions.end()) return;  // event from a replaced/finished logical session
    Session &s = *found;
    const auto generation = obj.value(QStringLiteral("generation")).toInteger(-1);
    if (type == "metrics") {
        if (req != s.metricsId) return;
        s.metricsId.clear();
        if (generation != s.generation) return;
        if (obj.value("capabilities").toArray().contains(QJsonValue("profiler_v1"))) m->profilerAvailable = true;
        if (m->profilerAvailable && s.metricsProfilerRequested && s.state=="streaming")
            m_profiler.ingest(s.serial,s.id,generation,obj.value("profiler").toObject());
        updateProfilerAvailability();
        s.attempts = obj.value(QStringLiteral("attempts")).toInt();
        s.pid = number(obj.value(QStringLiteral("pid")));
        s.streamingMs = number(obj.value(QStringLiteral("streaming_ms")));
        s.retryInMs = number(obj.value(QStringLiteral("retry_in_ms")));
        const QString measuredCodec = str(obj, "codec_actual");
        const auto measuredFps = obj.value(QStringLiteral("fps_actual"));
        const qint64 age = obj.value(QStringLiteral("sample_age_ms")).toInteger(-1);
        if (s.state == "streaming" && age >= 0 && age <= 2000) {
            s.codecActual = measuredCodec == "h264" || measuredCodec == "h265" || measuredCodec == "av1"
                    ? QVariant(measuredCodec) : QVariant();
            const double fps = measuredFps.toDouble(-1);
            s.fpsActual = fps >= 0 && fps <= 1000 ? QVariant(fps) : QVariant();
            s.actualSampleTick = m_tick - int(age / 250);
        } else {
            s.codecActual = QVariant();
            s.fpsActual = QVariant();
        }
        m_dirty = true;
        return;
    }
    if (type == "error" && req == s.metricsId) {
        s.metricsId.clear();
        return;
    }
    const bool prior = s.commandPending && !s.previousCommandId.isEmpty() && req == s.previousCommandId;
    if ((req != s.commandId && !prior) || req.isEmpty() || (generation >= 0 && generation < s.generation)) return;
    if (type == "state_changed" || type == "recording") {
        if (generation < 0) {
            protocolError(m, QStringLiteral("invalid_generation"));
            return;
        }
        if (type=="state_changed" && obj.value("capabilities").toArray().contains(QJsonValue("profiler_v1")))
            m->profilerAvailable = true;
        if (generation > s.generation) {
            s.generation = generation;
            readProfile(s); // manager reloads the saved profile at each generation
            s.codecActual = QVariant();
            s.fpsActual = QVariant();
            s.recordingPath.clear();
            s.pid = {};
            s.streamingMs = {};
            s.retryInMs = {};
        }
        if (type == "recording") {
            s.recordingPath = str(obj, "path");
        } else {
            const auto state = str(obj, "state");
            if (state != "idle" && state != "opening" && state != "streaming" && state != "retry_wait" && state != "stopping") {
                protocolError(m, QStringLiteral("invalid_session_state"));
                return;
            }
            if (prior) s.previousState = state;
            else {
                s.state = state;
                s.commandPending = false;
                s.previousCommandId.clear();
            }
            s.attempts = obj.value(QStringLiteral("retry_attempt")).toInt();
            if (state == "streaming" && !prior) s.error.clear();
            if (state != "streaming") { s.codecActual = QVariant(); s.fpsActual = QVariant(); }
            if (state == "idle") {
                s.pid = {};
                s.retryInMs = {};
                s.streamingMs = {};
            }
        }
        m_profiler.sessionState(s.serial,s.id,s.generation,s.state=="streaming");
        updateProfilerAvailability();
        m_dirty = true;
    } else if (type == "error") {
        s.error = str(obj, "code");
        if (generation < 0 && !prior) {
            if (s.command == "start" || s.error == "unknown_session") {
                s.state = QStringLiteral("error");
                s.commandId.clear();
            } else {
                s.state = s.previousState;
                s.commandId = s.previousCommandId;
            }
            s.commandPending = false;
            s.previousCommandId.clear();
        }
        m_dirty = true;
    } else protocolError(m, QStringLiteral("unknown_event"));
}

bool SessionBridge::profileInUse(const QString &path) const {
    const auto candidate=canonical(path);
    if (candidate.isEmpty()) return false;
    auto same = [&candidate](const QString &other) {
#ifdef Q_OS_WIN
        return candidate.compare(other,Qt::CaseInsensitive)==0;
#else
        return candidate==other;
#endif
    };
    if (same(m_defaultProfile)) return true; // required for future main-manager operations
    for (auto it=m_managers.cbegin(); it!=m_managers.cend(); ++it)
        if (same(it.key()) && !it.value()->exited && it.value()->process->state()!=QProcess::NotRunning)
            return true;
    return std::any_of(m_sessions.cbegin(),m_sessions.cend(),[&](const Session &s) {
        return same(s.profile) && active(s);
    });
}

void SessionBridge::refresh() {
    if (m_shuttingDown || m_executable.isEmpty() || m_defaultProfile.isEmpty() || m_adb.isEmpty()) return;
    auto *m = manager(m_defaultProfile);
    if (!m) return;
    if (m->process->state() == QProcess::NotRunning) launch(m);
    if (!m->listRequest.isEmpty() && m_tick - m->listSentTick < 16) return;
    m->listRequest = send(m, QStringLiteral("list"), {});
    m->listSentTick = m_tick;
}

void SessionBridge::startSession(const QString &serial, const QString &profilePath, bool record, bool autoRetry) {
    if (m_shuttingDown) return;
    if (!m_connected || m_deviceMap.value(serial).value(QStringLiteral("state")).toString() != "device") {
        setError(QStringLiteral("device_not_available"));
        return;
    }
    if (m_sessions.contains(serial) && active(m_sessions[serial])) return;
    const auto path = canonical(profilePath.isEmpty() ? m_defaultProfile : profilePath);
    Session s;
    s.serial = serial;
    s.model = m_deviceMap.value(serial).value(QStringLiteral("model")).toString();
    s.profile = path;
    if (path.isEmpty() || !readProfile(s)) {
        setError(QStringLiteral("invalid_profile"));
        return;
    }
    if (record && s.presentation) {
        setError(QStringLiteral("presentation_record_conflict"));
        return;
    }
    if (m_sessions.size() >= MaxSessions && !m_sessions.contains(serial)) {
        for (auto it = m_sessions.begin(); it != m_sessions.end(); ++it) {
            if (!active(it.value()) && !m_deviceMap.contains(it.key())) {
                m_sessions.erase(it);
                break;
            }
        }
        if (m_sessions.size() >= MaxSessions) { setError(QStringLiteral("session_limit")); return; }
    }
    auto *m = manager(path);
    if (!m) return;
    if (m->process->state() == QProcess::NotRunning) launch(m);
    s.id = QStringLiteral("s%1").arg(++m_nextId);
    s.state = QStringLiteral("opening");
    s.previousState = QStringLiteral("idle");
    s.error.clear();
    s.record = record;
    s.command = QStringLiteral("start");
    s.commandPending = true;
    s.commandId = send(m, s.command, s.id, {{"serial", serial}, {"record", record}, {"auto_retry", autoRetry}});
    if (s.commandId.isEmpty()) {
        s.error = QStringLiteral("manager_unavailable");
        s.state = QStringLiteral("error");
    }
    m_profiler.sessionState(serial,s.id,s.generation,false);
    m_sessions.insert(serial, s);
    updateProfilerAvailability();
    m_dirty = true;
}

void SessionBridge::stopSession(const QString &serial) {
    if (m_shuttingDown || !m_sessions.contains(serial)) return;
    Session &s = m_sessions[serial];
    if (!active(s) || s.state == "stopping") return;
    const auto id = send(m_managers.value(s.profile, nullptr), QStringLiteral("stop"), s.id);
    if (id.isEmpty()) return;
    if (!s.commandPending || s.previousCommandId.isEmpty()) {
        s.previousState = s.state;
        s.previousCommandId = s.commandId;
    }
    s.commandPending = true;
    s.command = QStringLiteral("stop");
    s.commandId = id;
    s.state = QStringLiteral("stopping");
    m_profiler.sessionState(serial,s.id,s.generation,false);
    m_dirty = true;
}

void SessionBridge::retrySession(const QString &serial) {
    if (m_shuttingDown || !m_sessions.contains(serial) || !m_connected
            || m_deviceMap.value(serial).value(QStringLiteral("state")).toString() != "device") return;
    Session &s = m_sessions[serial];
    if (s.state != "idle" && s.state != "retry_wait" && s.state != "error") return;
    if (s.commandId.isEmpty() || s.generation < 0 || serial.contains(':') || serial.contains("._adb")) {
        setError(QStringLiteral("retry_requires_fresh_start"));
        return;
    }
    if (!readProfile(s)) {
        setError(QStringLiteral("invalid_profile"));
        return;
    }
    const auto id = send(m_managers.value(s.profile, nullptr), QStringLiteral("retry"), s.id);
    if (id.isEmpty()) return;
    if (!s.commandPending || s.previousCommandId.isEmpty()) {
        s.previousState = s.state;
        s.previousCommandId = s.commandId;
    }
    s.commandPending = true;
    s.command = QStringLiteral("retry");
    s.commandId = id;
    s.error.clear();
    s.state = QStringLiteral("opening");
    m_dirty = true;
}

void SessionBridge::publish() {
    if (!m_dirty || m_destroying) return;
    m_dirty = false;
    QSet<QString> keys;
    for (auto it = m_deviceMap.cbegin(); it != m_deviceMap.cend(); ++it) keys.insert(it.key());
    for (auto it = m_sessions.cbegin(); it != m_sessions.cend(); ++it) keys.insert(it.key());
    auto ordered = keys.values();
    std::sort(ordered.begin(), ordered.end());
    QVariantList list;
    for (const auto &serial : ordered) {
        const auto s = m_sessions.value(serial);
        QVariantMap row = m_deviceMap.value(serial);
        if (row.isEmpty()) row = {{"serial", serial}, {"model", s.model}, {"state", "absent"}};
        row.insert("sessionId", s.id);
        row.insert("sessionState", s.state);
        row.insert("generation", s.generation < 0 ? QString() : QString::number(s.generation));
        row.insert("profilePath", s.profile);
        row.insert("profileName", QFileInfo(s.profile).completeBaseName());
        row.insert("codecConfigured", s.codec);
        row.insert("fpsConfigured", s.fps ? QVariant(s.fps) : QVariant());
        row.insert("codecActual", s.codecActual);
        row.insert("fpsActual", s.fpsActual);
        row.insert("recording", s.record && active(s));
        row.insert("recordingPath", s.recordingPath);
        row.insert("attempts", s.attempts);
        row.insert("pid", s.pid);
        row.insert("streamingMs", s.streamingMs);
        row.insert("retryInMs", s.retryInMs);
        row.insert("error", s.error);
        const auto *owner = m_managers.value(s.profile, nullptr);
        row.insert("retryAvailable", owner && !owner->exited && !s.commandId.isEmpty() && s.generation >= 0
                   && !serial.contains(':') && !serial.contains("._adb"));
        list.append(row);
    }
    if (m_published != list) {
        m_published = list;
        emit devicesChanged();
    }
}

void SessionBridge::updateProfilerAvailability() {
    const auto serial=m_profiler.serial();
    const auto it=m_sessions.constFind(serial);
    const auto *owner=m_managers.value(it==m_sessions.cend()?m_defaultProfile:it->profile,nullptr);
    m_profiler.setAvailable(!serial.isEmpty() && !m_shuttingDown && owner && !owner->exited && owner->profilerAvailable);
}

void SessionBridge::tick() {
    ++m_tick;
    if (!m_shuttingDown) {
        Manager *m = m_managers.value(m_defaultProfile, nullptr);
        if (m && !m->exited && m_tick % 4 == 0) {
            if (!m->listRequest.isEmpty() && m_tick - m->listSentTick >= 16) protocolError(m, QStringLiteral("adb_stale"));
            refresh();
        }
        // Select a deterministic, bounded set. Prefer the current detail; background
        // collection is opt-in and cannot increase legacy metrics polling frequency.
        QStringList tracked;
        const auto selected=m_profiler.serial();
        for (const Session &s:m_sessions) {
            const auto *owner=m_managers.value(s.profile,nullptr);
            if (s.state=="streaming" && owner && !owner->exited && owner->profilerAvailable
                    && m_profiler.wants(s.serial)) tracked.append(s.serial);
        }
        tracked.sort();
        if (tracked.removeOne(selected)) tracked.prepend(selected);
        if (tracked.size()>ProfilerModel::MaxTracked) tracked=tracked.mid(0,ProfilerModel::MaxTracked);
        for (Session &s : m_sessions) {
            if ((s.fpsActual.isValid() || s.codecActual.isValid()) && m_tick - s.actualSampleTick > 8) {
                s.fpsActual = QVariant();
                s.codecActual = QVariant();
                m_dirty = true;
            }
            if (active(s) && (s.metricsId.isEmpty() || m_tick - s.metricsSentTick >= 16)) {
                s.metricsSentTick = m_tick;
                auto *owner=m_managers.value(s.profile,nullptr);
                QJsonObject fields;
                s.metricsProfilerRequested=owner && owner->profilerAvailable && tracked.contains(s.serial);
                // No extra request field at all is sent to an old v1 manager.
                if (owner && owner->profilerAvailable) fields.insert("profiler",s.metricsProfilerRequested);
                s.metricsId = send(owner, QStringLiteral("get_metrics"), s.id,fields);
            }
        }
    }
    updateProfilerAvailability();
    publish();
}

void SessionBridge::shutdown() {
    if (m_shuttingDown) return;
    m_shuttingDown = true;
    setConnected(false);
    m_profiler.setEnabled(false);
    updateProfilerAvailability();
    emit shuttingDownChanged();
    for (Manager *m : m_managers) {
        m->pendingWrites.clear();
        m->process->closeWriteChannel();
    }
    m_shutdownTimer.start();
    QTimer::singleShot(0, this, &SessionBridge::maybeFinishShutdown);
}

void SessionBridge::forceShutdown() {
    if (!m_shuttingDown) return;
    setError(QStringLiteral("forced_manager_shutdown_recording_may_be_incomplete"));
    for (Manager *m : m_managers) if (m->process->state() != QProcess::NotRunning) m->process->kill();
    maybeFinishShutdown();
}

void SessionBridge::maybeFinishShutdown() {
    if (!m_shuttingDown || m_shutdownReported) return;
    for (Manager *m : m_managers) if (m->process->state() != QProcess::NotRunning) return;
    m_shutdownReported = true;
    m_shutdownTimer.stop();
    publish();
    if (!m_destroying) emit shutdownFinished();
}
