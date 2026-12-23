#include "bridge.h"

#include <QCoreApplication>
#include <QFile>
#include <QDir>
#include <QThread>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

#include <iostream>
#include <string>

namespace {
void output(const QJsonObject &obj, bool split = false) {
    const auto bytes = QJsonDocument(obj).toJson(QJsonDocument::Compact);
    if (split) {
        const auto half = bytes.size() / 2;
        std::cout.write(bytes.constData(), half).flush();
        QThread::msleep(10);
        std::cout.write(bytes.constData() + half, bytes.size() - half);
    } else std::cout.write(bytes.constData(), bytes.size());
    std::cout << '\n' << std::flush;
}

int fixture(const QString &profile) {
    QHash<QString, QString> serials;
    QHash<QString, bool> streams;
    QHash<QString, qint64> generations;
    bool first = true;
    int lists = 0;
    std::string line;
    while (std::getline(std::cin, line)) {
        const auto obj = QJsonDocument::fromJson(QByteArray::fromStdString(line)).object();
        const auto req = obj.value("request_id").toString();
        const auto sid = obj.value("session_id").toString();
        const auto type = obj.value("type").toString();
        auto event = [&](const QString &kind) {
            return QJsonObject{{"version", 1}, {"request_id", req}, {"session_id", sid}, {"type", kind}};
        };
        auto state = [&](const QString &name) {
            auto v = event("state_changed");
            v.insert("generation", generations.value(sid));
            v.insert("state", name);
            v.insert("retry_attempt", 0);
            output(v);
        };
        if (type == "list") {
            ++lists;
            if (first) {
                first = false;
                std::cout << "{not json}\n" << std::string(17000, 'A') << '\n' << std::flush;
            }
            auto v = event("devices");
            v.insert("devices", QJsonArray{
                QJsonObject{{"serial", "same-model-1"}, {"state", "device"}, {"model", QString(300, QChar('X'))}},
                QJsonObject{{"serial", "same-model-2"},
                            {"state", profile.contains("offline-race") && lists > 1 ? "offline" : "device"},
                            {"model", QString(300, QChar('X'))}},
                QJsonObject{{"serial", "locked"}, {"state", "unauthorized"}, {"model", "locked phone"}},
                QJsonObject{{"serial", "offline"}, {"state", "offline"}, {"model", "offline phone"}},
                QJsonObject{{"serial", "drop"}, {"state", "device"}, {"model", "child exit"}}});
            output(v, true);
        } else if (type == "start") {
            const QString serial = obj.value("serial").toString();
            if (serial != "same-model-1" && serial != "same-model-2" && serial != "drop") return 12;
            serials.insert(sid, serial);
            generations.insert(sid, 4294967297LL);
            streams.insert(sid, true);
            if (obj.value("record").toBool()) {
                auto v = event("recording");
                v.insert("generation", generations.value(sid));
                v.insert("path", profile + ".fixture.mkv");
                output(v);
            }
            state("opening");
            if (serial == "drop") return 9;
            state("streaming");
            // The stale event must never replace the currently streaming state.
            auto stale = event("state_changed");
            stale.insert("generation", 4294967296LL);
            stale.insert("state", "idle");
            output(stale);
        } else if (type == "stop") {
            if (!serials.contains(sid)) return 13;
            streams[sid] = false;
            state("idle");
        } else if (type == "retry") {
            if (!serials.contains(sid)) return 14;
            ++generations[sid];
            streams[sid] = true;
            state("opening");
            state("streaming");
        } else if (type == "get_metrics") {
            auto v = event("metrics");
            v.insert("generation", generations.value(sid));
            v.insert("state", streams.value(sid) ? "streaming" : "idle");
            v.insert("attempts", 2);
            v.insert("pid", QCoreApplication::applicationPid());
            v.insert("streaming_ms", 123);
            if (streams.value(sid)) {
                v.insert("codec_actual", "h265");
                v.insert("fps_actual", 46.5);
                v.insert("sample_age_ms", 0);
            }
            output(v);
        } else return 15;
    }
    QFile marker(profile + ".eof");
    if (marker.open(QIODevice::WriteOnly)) {
        marker.write("EOF");
        marker.close();
    } else return 16;
    return 0;
}

QString profile(QTemporaryDir &dir, const QString &name) {
    const auto path = dir.filePath(name + ".json");
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly)) return {};
    file.write(QJsonDocument(QJsonObject{{"version", 1}, {"binary", QCoreApplication::applicationFilePath()},
                                        {"record_dir", dir.path()}, {"fps", 60}, {"codec", "h264"}}).toJson());
    return path;
}

QVariantMap row(const SessionBridge &bridge, const QString &serial) {
    for (const auto &v : bridge.devices()) {
        const auto map = v.toMap();
        if (map.value("serial").toString() == serial) return map;
    }
    return {};
}
}

class BridgeTest final : public QObject {
    Q_OBJECT
private slots:
    void twoManagers();
    void abnormalChildExit();
    void offlineBetweenActions();
};

void BridgeTest::twoManagers() {
    QTemporaryDir dir(QDir::tempPath() + "/bridge with spaces-XXXXXX");
    QVERIFY(dir.isValid());
    const auto p = profile(dir, "alpha with spaces");
    const auto q = profile(dir, "beta with spaces");
    const auto exe = QCoreApplication::applicationFilePath();
    SessionBridge bridge;
    QSignalSpy errors(&bridge, &SessionBridge::errorChanged);
    QSignalSpy closed(&bridge, &SessionBridge::shutdownFinished);
    bridge.configure(exe, exe, p);
    QTRY_COMPARE_WITH_TIMEOUT(bridge.devices().size(), 5, 5000);
    QVERIFY(bridge.connected());
    QVERIFY(errors.count() >= 2);  // malformed and overlong line, then recovery
    QCOMPARE(row(bridge, "locked").value("state").toString(), QString("unauthorized"));
    QCOMPARE(row(bridge, "offline").value("state").toString(), QString("offline"));
    bridge.startSession("locked", p, false, false);
    QVERIFY(!bridge.anySessionsActive());
    bridge.startSession("same-model-1", p, true, true);
    bridge.startSession("same-model-2", q, false, true);
    QVERIFY(bridge.anySessionsActive());
    QTRY_COMPARE_WITH_TIMEOUT(row(bridge, "same-model-1").value("sessionState").toString(), QString("streaming"), 5000);
    QTRY_COMPARE_WITH_TIMEOUT(row(bridge, "same-model-2").value("sessionState").toString(), QString("streaming"), 5000);
    QTRY_COMPARE_WITH_TIMEOUT(row(bridge, "same-model-1").value("codecActual").toString(), QString("h265"), 5000);
    QCOMPARE(row(bridge, "same-model-1").value("codecConfigured").toString(), QString("h264"));
    QCOMPARE(row(bridge, "same-model-1").value("fpsActual").toDouble(), 46.5);
    QCOMPARE(row(bridge, "same-model-1").value("fpsConfigured").toInt(), 60);
    QCOMPARE(row(bridge, "same-model-1").value("generation").toString(), QString("4294967297"));
    QVERIFY(row(bridge, "same-model-1").value("recording").toBool());
    QVERIFY(row(bridge, "same-model-1").value("recordingPath").toString().contains("alpha with spaces"));
    QVERIFY(row(bridge, "same-model-1").value("sessionId") != row(bridge, "same-model-2").value("sessionId"));
    QTRY_VERIFY_WITH_TIMEOUT(row(bridge, "same-model-2").value("pid").isValid(), 5000);
    QVERIFY(row(bridge, "same-model-1").value("pid") != row(bridge, "same-model-2").value("pid"));
    bridge.stopSession("same-model-1");
    QTRY_COMPARE_WITH_TIMEOUT(row(bridge, "same-model-1").value("sessionState").toString(), QString("idle"), 5000);
    QVERIFY(!row(bridge, "same-model-1").value("fpsActual").isValid());
    QVERIFY(bridge.anySessionsActive());
    bridge.retrySession("same-model-1");
    QTRY_COMPARE_WITH_TIMEOUT(row(bridge, "same-model-1").value("generation").toString(), QString("4294967298"), 5000);
    bridge.shutdown();
    QTRY_COMPARE_WITH_TIMEOUT(closed.count(), 1, 5000);
    QVERIFY(!bridge.anySessionsActive());
    QVERIFY(QFile::exists(p + ".eof"));
    QVERIFY(QFile::exists(q + ".eof"));
}

void BridgeTest::abnormalChildExit() {
    QTemporaryDir dir;
    const auto p = profile(dir, "default");
    const auto exe = QCoreApplication::applicationFilePath();
    SessionBridge bridge;
    QSignalSpy closed(&bridge, &SessionBridge::shutdownFinished);
    bridge.configure(exe, exe, p);
    QTRY_VERIFY_WITH_TIMEOUT(bridge.connected(), 5000);
    bridge.startSession("drop", p, false, false);
    QTRY_COMPARE_WITH_TIMEOUT(row(bridge, "drop").value("sessionState").toString(), QString("error"), 5000);
    QCOMPARE(row(bridge, "drop").value("error").toString(), QString("manager_exited_9"));
    QVERIFY(!bridge.connected());
    QVERIFY(!bridge.anySessionsActive());
    bridge.refresh();
    QTRY_VERIFY_WITH_TIMEOUT(bridge.connected(), 5000);
    bridge.shutdown();
    QTRY_COMPARE_WITH_TIMEOUT(closed.count(), 1, 5000);
    QVERIFY(QFile::exists(p + ".eof"));
}

void BridgeTest::offlineBetweenActions() {
    QTemporaryDir dir;
    const auto p = profile(dir, "offline-race");
    const auto exe = QCoreApplication::applicationFilePath();
    SessionBridge bridge;
    QSignalSpy closed(&bridge, &SessionBridge::shutdownFinished);
    bridge.configure(exe, exe, p);
    QTRY_COMPARE_WITH_TIMEOUT(row(bridge, "same-model-2").value("state").toString(), QString("device"), 5000);
    bridge.refresh();
    QTRY_COMPARE_WITH_TIMEOUT(row(bridge, "same-model-2").value("state").toString(), QString("offline"), 5000);
    bridge.startSession("same-model-2", p, false, true);
    QVERIFY(!bridge.anySessionsActive());
    QCOMPARE(bridge.error(), QString("device_not_available"));
    bridge.shutdown();
    QTRY_COMPARE_WITH_TIMEOUT(closed.count(), 1, 5000);
}

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    const auto args = app.arguments();
    if (args.size() == 4 && args.at(1) == "serve") return fixture(args.at(2));
    BridgeTest test;
    return QTest::qExec(&test, argc, argv);
}
#include "tst_bridge.moc"
