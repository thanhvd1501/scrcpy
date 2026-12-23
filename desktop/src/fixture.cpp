// Synthetic peer selected ONLY by --demo. No process, network, adb, actual media or Android I/O.
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <cstdio>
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
    const QStringList serials = a.filter("--serial=");
    const QString marker = qEnvironmentVariable("SCRCPY_SESSION_READY");
    if (marker.isEmpty() || serials.size() != 1 || !allowed.contains(serials[0].mid(9))) return 2;
    const QString temp = qEnvironmentVariable("SCRCPY_DASH_DEMO_DIR");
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
    char ch;
    while(std::cin.get(ch)) {} // same EOF contract as a managed native client
    if (recording.isOpen()) { recording.write("closed\n"); recording.close(); }
    return 0;
}
