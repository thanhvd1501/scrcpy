#include "bridge.h"
#include "profiles.h"

#include <QCommandLineParser>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QImage>
#include <QIcon>
#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTimer>
#include <QWindow>
#include <cstdio>
#include <memory>

#ifdef Q_OS_WIN
static const QString suffix = ".exe";
#else
static const QString suffix;
#endif

static QString firstFile(const QStringList &paths) {
    for (const auto &p : paths) if (!p.isEmpty() && QFileInfo(p).isFile()) return QFileInfo(p).canonicalFilePath();
    return {};
}
static QString executable(const QCommandLineParser &opts, const QString &name, const QStringList &fallback) {
    if (opts.isSet(name)) return firstFile({opts.value(name)});
    return firstFile(fallback);
}
static QString repository() {
    for (QString dir : {QCoreApplication::applicationDirPath(), QDir::currentPath()}) {
        QDir d(dir);
        for (int i = 0; i < 5; ++i) {
            if (QFileInfo::exists(d.filePath("engine/Cargo.toml")) && QFileInfo::exists(d.filePath("desktop/CMakeLists.txt"))) return d.absolutePath();
            if (!d.cdUp()) break;
        }
    }
    return {};
}
static bool initialProfiles(const QString &dir, const QString &native, const QString &records, QStringList *out) {
    if (!QDir().mkpath(dir) || !QDir().mkpath(records)) return false;
    struct Preset { const char *name; int fps; int rate; const char *codec; };
    for (const auto &p : {Preset{"Cân bằng - H264",60,8000000,"h264"}, Preset{"Tiết kiệm - H264",30,3000000,"h264"},
                          Preset{"Chi tiết - HEVC",60,12000000,"h265"}}) {
        QString path = QDir(dir).absoluteFilePath(QString::fromUtf8(p.name) + ".json");
        if (!QFileInfo::exists(path)) {
            QFile f(path);
            if (!f.open(QIODevice::WriteOnly|QIODevice::NewOnly)) {
                if (!QFileInfo(path).isFile()) return false;
            } else {
                QJsonObject profile{{"version",1},{"binary",native},{"record_dir",records},{"fps",p.fps},
                                    {"bitrate",p.rate},{"codec",p.codec},{"audio_only",false}};
                const auto bytes = QJsonDocument(profile).toJson();
                if (f.write(bytes) != bytes.size() || !f.flush()) return false;
            }
        }
        *out << path;
    }
    for (const auto &f : QDir(dir).entryInfoList({"profile-*.json"}, QDir::Files, QDir::Name)) *out << f.absoluteFilePath();
    return true;
}
static int fail(const char *msg) { std::fprintf(stderr, "%s\n", msg); return 2; }

int main(int argc, char **argv) {
    QGuiApplication app(argc, argv);
    app.setWindowIcon(QIcon(QStringLiteral(":/branding/scrcpy-studio-256.png")));
    app.setOrganizationName("scrcpy-dashboard");
    app.setApplicationName("scrcpy-dashboard");
    app.setApplicationVersion("0.1.0");
    QCommandLineParser opts;
    opts.setApplicationDescription("Dashboard Qt cho scrcpy; không tự mở phiên hoặc gửi phím tới điện thoại.");
    opts.addHelpOption(); opts.addVersionOption();
    opts.addOption({"demo", "Dữ liệu mẫu cục bộ; không kết nối ADB hoặc điện thoại."});
    opts.addOption({"smoke-test", "Chỉ với --demo: thử nhanh giao diện thật và thoát."});
    opts.addOption({"demo-snapshot","Save synthetic dashboard only to a new PNG and exit (requires --demo).","file"});
    opts.addOption({"manager","Rust scrcpy-session executable.","file"});
    opts.addOption({"native","Trusted scrcpy executable for new default profiles.","file"});
    opts.addOption({"adb","Trusted adb executable.","file"});
    opts.addOption({"profile","Existing trusted v1 profile (may be repeated).","file"});
    // QCommandLineParser::process() may show a modal native help dialog on
    // Windows. Keep --help/--version usable in CMD, CI and headless checks.
    if (!opts.parse(app.arguments())) return fail(opts.errorText().toUtf8().constData());
    if (opts.isSet("help") || opts.isSet("help-all")) {
        const auto s=opts.helpText().toUtf8(); std::fwrite(s.constData(),1,size_t(s.size()),stdout); return 0;
    }
    if (opts.isSet("version")) { std::puts("scrcpy-dashboard 0.1.0"); return 0; }
    const bool demo = opts.isSet("demo"), smoke = opts.isSet("smoke-test");
    if (opts.isSet("demo-snapshot") && (!demo || smoke)) return fail("--demo-snapshot requires --demo without --smoke-test.");
    if (smoke && !demo) return fail("--smoke-test requires --demo; no device is opened.");
    if (demo && (opts.isSet("profile") || opts.isSet("adb") || opts.isSet("native")))
        return fail("--demo uses only its bundled synthetic device/adb profiles.");
    const QString repo = repository(), bin = QCoreApplication::applicationDirPath();
    const auto local = [&](const QString &p) { return repo.isEmpty() ? QString() : QDir(repo).filePath(p); };
    const QString manager = executable(opts, "manager", {bin+"/scrcpy-session"+suffix, local("engine/target/release/scrcpy-session"+suffix)});
    if (manager.isEmpty()) return fail("Rust manager not found: build engine (cargo build --release --locked --manifest-path engine/Cargo.toml) or use --manager.");
    const QString fixture = firstFile({bin+"/scrcpy-dashboard-demo"+suffix});
    std::unique_ptr<QTemporaryDir> temp;
    if (demo) {
        if (fixture.isEmpty()) return fail("Missing offline scrcpy-dashboard-demo peer.");
        temp = std::make_unique<QTemporaryDir>();
        if (!temp->isValid()) return fail("Cannot create temporary demonstration directory.");
        qputenv("SCRCPY_DASH_DEMO_DIR", temp->path().toUtf8());
    }
    if (smoke) {
        app.setApplicationName("scrcpy-dashboard-test");
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,temp->path());
    }
    const QString adb = demo ? fixture : executable(opts, "adb", {qEnvironmentVariable("ADB"), QStandardPaths::findExecutable("adb"),
        QDir::home().filePath("Downloads/scrcpy-win64-v5.1/scrcpy-win64-v5.1/adb.exe")});
    if (adb.isEmpty()) return fail("ADB not found; specify --adb PATH, or use --demo (no phone required).");
    QStringList catalog;
    for (const auto &p : opts.values("profile")) {
        const QString path = firstFile({p});
        if (path.isEmpty()) return fail("--profile must name an existing file.");
        if (!catalog.contains(path)) catalog << path;
    }
    if (catalog.isEmpty()) {
        const QString native = demo ? fixture : executable(opts,"native",{bin+"/scrcpy"+suffix,
            local("build-desktop-native/app/scrcpy"+suffix),local("build-streaming-release/app/scrcpy"+suffix),
            local("build-session-release/app/scrcpy"+suffix)});
        if (native.isEmpty()) return fail("scrcpy binary not found. Specify --native PATH, --profile PATH, or --demo.");
        const QString data = demo ? temp->path() : QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
        if (!initialProfiles(data+"/profiles", native, data+"/recordings", &catalog)) return fail("Cannot initialize profile catalog.");
    }
    QString chosen = catalog.first();
    if (!demo && !opts.isSet("profile")) {
        QString previous = QSettings().value("catalog/selected").toString();
        if (catalog.contains(previous)) chosen = previous;
    }
    QQuickStyle::setStyle("Basic");
    SessionBridge bridge;
    Profiles profiles(manager, chosen);
    profiles.setCatalog(catalog);
    QQmlApplicationEngine qml;
    qml.rootContext()->setContextProperty("bridge", &bridge);
    qml.rootContext()->setContextProperty("profiles", &profiles);
    qml.rootContext()->setContextProperty("demoMode", demo);
    qml.load(QUrl("qrc:/qml/Main.qml"));
    if (qml.rootObjects().isEmpty()) return fail("QML could not load. Check the Qt Quick Controls and QML modules.");
    QObject *window = qml.rootObjects().first();
    bridge.configure(manager, adb, chosen);
    if (!demo) QObject::connect(&app,&QCoreApplication::aboutToQuit,&profiles,[&](){
        if (profiles.valid() && !profiles.dirty()) QSettings().setValue("catalog/selected",profiles.profilePath());
    });
    if (opts.isSet("demo-snapshot")) {
        QTimer wait;
        bool selected = false, done = false;
        QObject::connect(&wait, &QTimer::timeout, &app, [&](){
            if (!bridge.connected() || bridge.devices().size()!=5 || !profiles.valid() || done) return;
            if (!selected) { selected = true; window->setProperty("selectedSerial","usb02"); return; }
            wait.stop();
            auto *view = qobject_cast<QQuickWindow*>(window);
            QImage image = view ? view->grabWindow() : QImage{};
            QFile file(opts.value("demo-snapshot"));
            if (image.isNull() || !file.open(QIODevice::WriteOnly|QIODevice::NewOnly) || !image.save(&file,"PNG")) {
                qCritical("Cannot save demo snapshot (existing paths are not overwritten)."); app.exit(1); return;
            }
            done=true; file.close(); view->close();
        });
        wait.start(200);
        QTimer::singleShot(9000,&app,[&](){app.exit(1);});
        const int code=app.exec();
        return code ? code : done ? 0 : 1;
    }
    if (!smoke) return app.exec();

    // Test the same QML window/actions + Rust session service as the user, but
    // only with a newly created demo catalog and the local synthetic executable.
    QTimer timer;
    // The synthetic native peer checks the real manager argv for both demo launches.
    qputenv("SCRCPY_DASH_SMOKE_SESSION_OPTIONS", "1");
    int phase=-1, result=1;
    QString take;
    auto check = [&]() {
        if (phase==-1 && bridge.connected() && profiles.valid() && !profiles.busy()) {
            profiles.setSessionOption("turn_screen_off", true);
            profiles.setSessionOption("stay_awake", true);
            profiles.setSessionOption("fullscreen", true);
            profiles.save();
            phase=0;
        } else if (phase==0 && !profiles.busy() && !profiles.dirty() && bridge.connected() && profiles.valid() && bridge.devices().size()==5) {
            window->setProperty("selectedSerial","usb02");
            auto *b = window->findChild<QObject*>("startButton");
            if (b && b->property("enabled").toBool()) { phase=1; QMetaObject::invokeMethod(b,"clicked"); }
        } else if (phase==1) {
            int active=0;
            for (const auto &v : bridge.devices()) {
                auto r=v.toMap();
                if (r.value("sessionState")=="streaming") {
                    if (r.value("serial")!="usb02") { qCritical("wrong demo target"); app.exit(1); return; }
                    ++active;
                }
            }
            if (active==1) {
                auto *b=window->findChild<QObject*>("stopButton");
                if (b && b->property("enabled").toBool()) { phase=2; QMetaObject::invokeMethod(b,"clicked"); }
            }
        } else if (phase==2 && !bridge.anySessionsActive()) {
            auto *record = window->findChild<QObject*>("recordCheck");
            auto *start = window->findChild<QObject*>("startButton");
            if (record && start && start->property("enabled").toBool()) {
                record->setProperty("checked",true);
                phase=3;
                QMetaObject::invokeMethod(start,"clicked");
            }
        } else if (phase==3) {
            for (const auto &v : bridge.devices()) {
                auto r=v.toMap();
                if (r.value("serial")=="usb02" && r.value("sessionState")=="streaming"
                    && r.value("recording").toBool() && !r.value("recordingPath").toString().isEmpty()) {
                    take=r.value("recordingPath").toString();
                    phase=4;
                    if (auto *w=qobject_cast<QWindow*>(window)) w->close();
                    break;
                }
            }
        } else if (phase==4) {
            auto *confirm=window->findChild<QObject*>("confirmCloseDialog");
            if (confirm && confirm->property("visible").toBool() && !bridge.shuttingDown()) {
                phase=5; QMetaObject::invokeMethod(confirm,"accept");
            }
        }
    };
    QObject::connect(&bridge,&SessionBridge::shutdownFinished,&app,[&](){ if (phase==5) {
        QFile check(take);
        if (check.open(QIODevice::ReadOnly) && check.readAll()=="DEMO ONLY - no video frames or audio\nclosed\n") {
            result=0; qInfo("PASS demo: 5 devices, usb02 only; start, stop, reopen, confirm close, recording finalized");
        }
    } });
    QObject::connect(&timer,&QTimer::timeout,&app,check);
    timer.start(60);
    QTimer::singleShot(13500,&app,[&](){ qCritical() << "demo timeout at phase" << phase << bridge.error() << bridge.devices(); bridge.shutdown(); app.exit(1); });
    int code=app.exec();
    return code ? code : result;
}
