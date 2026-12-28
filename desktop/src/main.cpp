#include "bridge.h"
#include "profiles.h"

#include <QCommandLineParser>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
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

#ifdef SCRCPY_STUDIO_STANDALONE
#include <qt_windows.h>
static constexpr bool standalone = true;
#else
static constexpr bool standalone = false;
#endif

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
static int fail(const char *msg) {
    std::fprintf(stderr, "%s\n", msg);
#ifdef SCRCPY_STUDIO_STANDALONE
    if (QCoreApplication::arguments().size() == 1) {
        MessageBoxW(nullptr, QString::fromUtf8(msg).toStdWString().c_str(),
                    L"scrcpy Studio", MB_OK | MB_ICONERROR);
    }
#endif
    return 2;
}

#ifdef SCRCPY_STUDIO_STANDALONE
static void configureRuntime(const QString &bin) {
    const auto setPath = [](const wchar_t *name, const QString &path) {
        SetEnvironmentVariableW(name, QDir::toNativeSeparators(path).toStdWString().c_str());
    };
    setPath(L"SCRCPY_ICON_DIR", bin);
    setPath(L"SCRCPY_SERVER_PATH", bin + "/scrcpy-server");
    const QString worker = bin + "/scrcpy-ocr-worker.exe";
    setPath(L"SCRCPY_OCR_WORKER", worker);
    qunsetenv("SCRCPY_OCR_LANGUAGES");
    QProcess probe;
    probe.start(worker, {"--list-languages"});
    if (probe.waitForFinished(3000) && probe.exitStatus() == QProcess::NormalExit && probe.exitCode() == 0) {
        qputenv("SCRCPY_OCR_LANGUAGES", probe.readAllStandardOutput().trimmed());
    } else if (probe.state() != QProcess::NotRunning) {
        probe.kill();
        probe.waitForFinished(1000);
    }
}
#endif

int main(int argc, char **argv) {
    QGuiApplication app(argc, argv);
    app.setWindowIcon(QIcon(QStringLiteral(":/branding/scrcpy-studio-256.png")));
    app.setOrganizationName(standalone ? "scrcpy" : "scrcpy-dashboard");
    app.setApplicationName(standalone ? "Studio" : "scrcpy-dashboard");
    app.setApplicationVersion("0.1.0");
    QCommandLineParser opts;
    opts.setApplicationDescription("Dashboard Qt cho scrcpy; không tự mở phiên hoặc gửi phím tới điện thoại.");
    opts.addHelpOption(); opts.addVersionOption();
    opts.addOption({"demo", "Dữ liệu mẫu cục bộ; không kết nối ADB hoặc điện thoại."});
    opts.addOption({"smoke-test", "Chỉ với --demo: thử nhanh giao diện thật và thoát."});
    opts.addOption({"demo-snapshot","Save synthetic dashboard only to a new PNG and exit (requires --demo).","file"});
    opts.addOption({"snapshot-view","Demo snapshot page: devices, detail, streaming or profiler (synthetic session).","page","devices"});
    opts.addOption({"snapshot-compact","Use minimum window size for a demo snapshot."});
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
    if ((opts.isSet("snapshot-view") || opts.isSet("snapshot-compact")) && !opts.isSet("demo-snapshot"))
        return fail("Snapshot options require --demo --demo-snapshot FILE.");
    const QString snapshotView=opts.value("snapshot-view");
    if (!QStringList{"devices","detail","streaming","profiler"}.contains(snapshotView))
        return fail("Invalid --snapshot-view: use devices, detail, streaming or profiler.");
    if (smoke && !demo) return fail("--smoke-test requires --demo; no device is opened.");
    if (demo && (opts.isSet("profile") || opts.isSet("adb") || opts.isSet("native")))
        return fail("--demo uses only its bundled synthetic device/adb profiles.");
    const QString repo = standalone ? QString() : repository(), bin = QCoreApplication::applicationDirPath();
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
    if (smoke || opts.isSet("demo-snapshot")) {
        app.setApplicationName("scrcpy-dashboard-test");
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,temp->path());
    }
    const QStringList adbPaths = standalone ? QStringList{bin + "/adb.exe"} :
        QStringList{qEnvironmentVariable("ADB"), QStandardPaths::findExecutable("adb"),
                    QDir::home().filePath("Downloads/scrcpy-win64-v5.1/scrcpy-win64-v5.1/adb.exe")};
    const QString adb = demo ? fixture : executable(opts, "adb", adbPaths);
    if (adb.isEmpty()) return fail("ADB not found; specify --adb PATH, or use --demo (no phone required).");
#ifdef SCRCPY_STUDIO_STANDALONE
    if (!demo) configureRuntime(bin);
#endif
    // A new native build is offered explicitly in the profile editor. Never
    // silently rewrite a saved executable path belonging to the user.
    const QString presentationNativePath = demo ? QString() :
        firstFile({standalone ? bin+"/scrcpy"+suffix : QString(),
                   local("build-ocr-multilingual-native/app/scrcpy"+suffix),
                   local("build-ocr-native/app/scrcpy"+suffix),
                   local("build-presentation-native/app/scrcpy"+suffix)});
    QStringList catalog;
    for (const auto &p : opts.values("profile")) {
        const QString path = firstFile({p});
        if (path.isEmpty()) return fail("--profile must name an existing file.");
        if (!catalog.contains(path)) catalog << path;
    }
    if (catalog.isEmpty()) {
        const QString native = demo ? fixture : executable(opts,"native",{bin+"/scrcpy"+suffix, presentationNativePath,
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
    profiles.setDeletionScope(opts.isSet("profile") ? QString() : QFileInfo(catalog.first()).absolutePath(),
        [&bridge](const QString &path) { return bridge.profileInUse(path); });
    QQmlApplicationEngine qml;
    qml.rootContext()->setContextProperty("bridge", &bridge);
    qml.rootContext()->setContextProperty("profiles", &profiles);
    qml.rootContext()->setContextProperty("presentationNativePath", presentationNativePath);
    qml.rootContext()->setContextProperty("profiler", bridge.profiler());
    qml.rootContext()->setContextProperty("demoMode", demo);
    qml.load(QUrl("qrc:/qml/Main.qml"));
    if (qml.rootObjects().isEmpty()) return fail("QML could not load. Check the Qt Quick Controls and QML modules.");
    QObject *window = qml.rootObjects().first();
    bridge.configure(manager, adb, chosen);
    if (!demo) QObject::connect(&app,&QCoreApplication::aboutToQuit,&profiles,[&](){
        if (profiles.valid() && !profiles.dirty()) QSettings().setValue("catalog/selected",profiles.profilePath());
    });
    if (opts.isSet("demo-snapshot")) {
        auto *view = qobject_cast<QQuickWindow*>(window);
        if (!view) return fail("No dashboard window.");
        view->resize(opts.isSet("snapshot-compact") ? view->minimumSize() : QSize(1240,800));
        QTimer wait;
        int phase=0;
        bool done=false;
        const bool snapshotLive=snapshotView=="streaming" || snapshotView=="profiler";
        QObject::connect(&wait, &QTimer::timeout, &app, [&](){
            if (phase==3) {
                if (!bridge.anySessionsActive()) { wait.stop(); view->close(); }
                return;
            }
            if (!bridge.connected() || bridge.devices().size()!=5 || !profiles.valid() || profiles.busy()) return;
            if (phase==0) {
                if (snapshotView!="devices") {
                    const QVariant serial(QStringLiteral("usb02"));
                    if (!QMetaObject::invokeMethod(window,"openDevice",Q_ARG(QVariant,serial))) { app.exit(1); return; }
                }
                phase=1;
                return; // allow the 160 ms page transition to complete
            }
            if (phase==1 && snapshotLive) {
                QObject *startButton=window->findChild<QObject*>("startButton");
                if (!startButton || !startButton->property("enabled").toBool()) return;
                if (!QMetaObject::invokeMethod(startButton,"clicked")) { app.exit(1); return; }
                phase=2;
                return;
            }
            if (snapshotLive) {
                bool live=false;
                for (const auto &v:bridge.devices()) {
                    const auto device=v.toMap();
                    if (device.value("sessionState")=="streaming") {
                        if (device.value("serial")!="usb02") { app.exit(1); return; }
                        live=true;
                    }
                }
                if (!live) return;
                if (phase==2) {
                    if (snapshotView=="profiler") {
                        auto *tab=window->findChild<QObject*>("profilerTab");
                        if (!tab || !tab->property("enabled").toBool()) return;
                        if (!QMetaObject::invokeMethod(tab,"clicked")) { app.exit(1); return; }
                    }
                    phase=4; return; // wait for one paint after the session controls change
                }
                if (snapshotView=="profiler") {
                    const auto *model=bridge.profiler();
                    if (!model->available() || model->serial()!="usb02" || model->sampleCount()<6) return;
                    bool hasFps=false;
                    for (const auto &v:model->latest()) {
                        const auto metric=v.toMap();
                        if (metric.value("key")=="fps" && metric.value("status")=="ok" && metric.value("value").isValid()) hasFps=true;
                    }
                    if (!hasFps) return; // not an empty plot disguised as a populated demo
                }
            }
            const QImage image=view->grabWindow();
            QFile file(opts.value("demo-snapshot"));
            if (image.isNull() || !file.open(QIODevice::WriteOnly|QIODevice::NewOnly) || !image.save(&file,"PNG")) {
                qCritical("Cannot save demo snapshot (existing paths are not overwritten)."); app.exit(1); return;
            }
            file.close();
            done=true;
            phase=3;
            if (snapshotLive) bridge.stopSession("usb02");
            else { wait.stop(); view->close(); }
        });
        wait.start(250);
        QTimer::singleShot(snapshotView=="profiler"?15000:9000,&app,[&](){bridge.shutdown(); app.exit(1);});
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
            const QVariant serial(QStringLiteral("usb02"));
            if (!window->property("detailOpen").toBool()
                && !QMetaObject::invokeMethod(window,"openDevice",Q_ARG(QVariant,serial))) {
                app.exit(1); return;
            }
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
