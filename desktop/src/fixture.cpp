// Synthetic peer selected ONLY by --demo. No process, network, adb, actual media or Android I/O.
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <cstdio>
#include <QDateTime>
#include <QThread>
#include <QTimer>
#include <thread>
#include <iostream>

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    const QStringList a = app.arguments().mid(1);
    if (a == QStringList{"devices", "-l"}) {
        QFile devices(":/fixtures/adb.txt");
        if (!devices.open(QIODevice::ReadOnly)) return 2;
        const auto list = devices.readAll();
        std::fwrite(list.constData(), 1, size_t(list.size()), stdout);
        return 0;
    }
    const QStringList allowed{"usb01", "usb02", "10.1.1.2:5555"};
    const QString temp = qEnvironmentVariable("SCRCPY_DASH_DEMO_DIR");
    // Synthetic ADB readings. Scope strictly to fixture serials/commands; never dispatch to the real adb.
    if (a.size() >= 5 && a[0] == "-s" && allowed.contains(a[1]) && a[2] == "shell" && !temp.isEmpty()) {
        const auto command = a.mid(3);
        if (command == QStringList{"cat","/proc/stat","/proc/meminfo"} ||
            command == QStringList{"dumpsys","battery"}) {
            if (qEnvironmentVariable("SCRCPY_PROFILER_FIXTURE_BLOCK_SERIAL") == a[1]) {
                QFile started(QDir(temp).filePath("sampler-started-" + a[1]));
                if (started.open(QIODevice::WriteOnly)) { started.write("fixture\n"); started.close(); }
                QThread::sleep(30);
            }
            if (command.first() == "cat") {
                const auto t = QDateTime::currentMSecsSinceEpoch() / 100;
                std::cout << "cpu " << t * 3 << " 0 " << t << " " << t * 6
                          << " 0 0 0 0 0 0\n"
                          << "MemTotal:       8192000 kB\nMemAvailable:   5120000 kB\n";
            } else std::cout << "Current Battery Service state:\n  temperature: 385\n";
            return 0;
        }
        return 2;
    }
    const QStringList serials = a.filter("--serial=");
    const QString marker = qEnvironmentVariable("SCRCPY_SESSION_READY");
    if (marker.isEmpty() || serials.size() != 1 || !allowed.contains(serials[0].mid(9))) return 2;
    if (temp.isEmpty()) return 2;
    if (qEnvironmentVariableIsSet("SCRCPY_DASH_SMOKE_SESSION_OPTIONS")
        && (!a.contains("--turn-screen-off") || !a.contains("--stay-awake") || !a.contains("--fullscreen")
            || a.contains("--no-control"))) return 2;
    const int rec = a.indexOf("--record");
    QFile recording;
    if (rec != -1) {
        if (rec+1 == a.size()) return 2;
        recording.setFileName(a[rec+1]);
        const QString root = QFileInfo(temp).canonicalFilePath() + '/';
        // The output file does not exist yet. Resolve its existing parent, not the file.
        const QString dir = QFileInfo(QFileInfo(a[rec+1]).absolutePath()).canonicalFilePath() + '/';
        if (root.size() == 1 || !dir.startsWith(root) || !recording.open(QIODevice::WriteOnly|QIODevice::NewOnly)) return 2;
        recording.write("DEMO ONLY - no video frames or audio\n"); recording.flush();
    }
    QSaveFile ready(marker);
    if (!ready.open(QIODevice::WriteOnly)) return 2;
    ready.write(a.contains("--no-video") ? "{\"version\":1,\"type\":\"first_audio\"}\n" : "{\"version\":1,\"type\":\"first_frame\"}\n");
    if (!ready.commit()) return 2;
    // Write public fixture telemetry through the same native child IPC used by production.
    const QString metrics = qEnvironmentVariable("SCRCPY_SESSION_METRICS");
    QTimer timer;
    qint64 sequence = 0;
    auto writeMetrics = [&] {
        if (metrics.isEmpty() || a.contains("--no-video")) return;
        QSaveFile file(metrics);
        QJsonObject obj{{"version",1},{"sequence",++sequence},{"codec","h264"},
                        {"frames",sequence%5==0?0:60},{"elapsed_us",1000000}};
        if (file.open(QIODevice::WriteOnly)) { file.write(QJsonDocument(obj).toJson(QJsonDocument::Compact)); file.commit(); }
    };
    writeMetrics();
    QObject::connect(&timer, &QTimer::timeout, &app, writeMetrics);
    timer.start(1000);
    std::thread stdinReader([&] { char ch; while(std::cin.get(ch)) {} QMetaObject::invokeMethod(&app,"quit",Qt::QueuedConnection); });
    app.exec();
    stdinReader.join();
    if (recording.isOpen()) { recording.write("closed\n"); recording.close(); }
    return 0;
}
