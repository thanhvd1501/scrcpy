#include "profiler.h"
#include <QtTest>
#include <QPointer>
#include <QJsonArray>
#include <QFile>
#include <QJSValue>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickWindow>
#include <QQuickItem>
#include <QSettings>
#include <QTemporaryDir>

class FakeBridge final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList devices MEMBER devices NOTIFY devicesChanged)
    Q_PROPERTY(bool connected MEMBER connected NOTIFY connectedChanged)
    Q_PROPERTY(QString error MEMBER error NOTIFY errorChanged)
    Q_PROPERTY(bool shuttingDown MEMBER shuttingDown NOTIFY shuttingDownChanged)
    Q_PROPERTY(bool anySessionsActive MEMBER anySessionsActive NOTIFY devicesChanged)
public:
    QVariantList devices;
    bool connected = true;
    QString error;
    bool shuttingDown = false;
    bool anySessionsActive = false;
    QString calledSerial;
    QString calledProfile;
    bool calledRecording = false;
    bool calledAutoRetry = false;
    QString command;
    Q_INVOKABLE void refresh() { command = QStringLiteral("refresh"); }
    Q_INVOKABLE void startSession(const QString &serial, const QString &profile, bool record, bool retry) {
        command = QStringLiteral("start"); calledSerial = serial; calledProfile = profile;
        calledRecording = record; calledAutoRetry = retry;
    }
    Q_INVOKABLE void stopSession(const QString &serial) { command = QStringLiteral("stop"); calledSerial = serial; }
    Q_INVOKABLE void retrySession(const QString &serial) { command = QStringLiteral("retry"); calledSerial = serial; }
    Q_INVOKABLE void shutdown() { command = QStringLiteral("shutdown"); shuttingDown = true; emit shuttingDownChanged(); emit shutdownFinished(); }
    Q_INVOKABLE void forceShutdown() { command = QStringLiteral("force"); emit shutdownFinished(); }
signals:
    void devicesChanged();
    void connectedChanged();
    void errorChanged();
    void shuttingDownChanged();
    void shutdownFinished();
    void shutdownTimeout();
};

class FakeProfiles final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString binary MEMBER binary NOTIFY changed)
    Q_PROPERTY(QString recordDir MEMBER recordDir NOTIFY changed)
    Q_PROPERTY(QString profilePath MEMBER profilePath NOTIFY changed)
    Q_PROPERTY(int fps MEMBER fps NOTIFY changed)
    Q_PROPERTY(int bitrate MEMBER bitrate NOTIFY changed)
    Q_PROPERTY(QString codec MEMBER codec NOTIFY changed)
    Q_PROPERTY(bool audioOnly MEMBER audioOnly NOTIFY changed)
    Q_PROPERTY(QVariantMap sessionOptions MEMBER sessionOptions NOTIFY changed)
    Q_PROPERTY(bool valid MEMBER valid NOTIFY changed)
    Q_PROPERTY(bool dirty MEMBER dirty NOTIFY changed)
    Q_PROPERTY(bool busy MEMBER busy NOTIFY changed)
    Q_PROPERTY(QString error MEMBER error NOTIFY changed)
    Q_PROPERTY(QString exportJson MEMBER exportJson NOTIFY changed)
    Q_PROPERTY(QStringList presetNames MEMBER presetNames NOTIFY changed)
    Q_PROPERTY(QVariantList savedProfiles MEMBER savedProfiles NOTIFY changed)
public:
    QString binary = QStringLiteral("fixture.exe");
    QString recordDir = QStringLiteral("fixture-takes");
    QString profilePath = QStringLiteral("test-profile.json");
    int fps = 60, bitrate = 8000000;
    QString codec = QStringLiteral("h264");
    bool audioOnly = false, valid = true, dirty = false, busy = false;
    QVariantMap sessionOptions;
    QString error, exportJson;
    QStringList presetNames{QStringLiteral("Fixture")};
    QVariantList savedProfiles;
    QString deletedPath, protectedPath;
    Q_INVOKABLE void applyPreset(int) { dirty = false; emit changed(); }
    Q_INVOKABLE void setDraft(QString b, QString dir, int f, int r, QString c, bool audio) {
        binary=b; recordDir=dir; fps=f; bitrate=r; codec=c; audioOnly=audio; dirty=true; emit changed();
    }
    Q_INVOKABLE void setSessionOption(QString key, bool value) {
        if (value) sessionOptions.insert(key, true); else sessionOptions.remove(key);
        dirty=true; emit changed();
    }
    Q_INVOKABLE void loadFrom(QString) { dirty=true; emit changed(); }
    Q_INVOKABLE void save() { dirty=false; emit changed(); }
    Q_INVOKABLE void exportArgs(QString serial, bool) { exportJson=serial; emit changed(); }
    Q_INVOKABLE void reload() { dirty=false; emit changed(); }
    Q_INVOKABLE QString deletionBlockReason(const QString &path) const {
        return path==protectedPath || path==profilePath ? QString("protected") : QString();
    }
    Q_INVOKABLE bool deleteSavedProfile(const QString &path) {
        if (!deletionBlockReason(path).isEmpty()) return false;
        deletedPath=path;
        for(int i=0;i<savedProfiles.size();++i) {
            if(savedProfiles[i].toMap().value("path")==path) {savedProfiles.removeAt(i); emit changed(); return true;}
        }
        return false;
    }
signals:
    void changed();
};

class QmlDashboardTest final : public QObject {
    Q_OBJECT
private:
    QTemporaryDir settings;
    static QVariantMap row(QString serial, QString state, QString session = QStringLiteral("idle")) {
        return {{"serial", serial}, {"model", QString(160, QChar('A'))}, {"state", state},
                {"sessionState", session}, {"codecConfigured", "h264"}, {"fpsConfigured", 60},
                {"recording", false}, {"generation", "1"}, {"error", QString()}};
    }
    static QObject *named(QObject *root, const char *name) {
        return root->findChild<QObject *>(QString::fromLatin1(name));
    }
    // View delegates may be children of the view's visual contentItem, not its QObject tree.
    static QQuickItem *visual(QQuickItem *item, const QString &name) {
        if (!item) return nullptr;
        if (item->objectName()==name && item->isVisible()) return item;
        for (auto *child:item->childItems())
            if (auto *candidate=visual(child,name)) return candidate;
        return nullptr;
    }
    static bool visible(QObject *root, const char *name) {
        auto *i=qobject_cast<QQuickItem*>(named(root,name));
        return i && i->isVisible();
    }
    static bool openDevice(QObject *root, const QString &serial) {
        const QVariant arg(serial);
        return QMetaObject::invokeMethod(root,"openDevice",Q_ARG(QVariant,arg));
    }
    static bool clickVisible(QQuickWindow *window, const char *name) {
        auto *item=visual(window->contentItem(),QString::fromLatin1(name));
        if (!item || !item->isEnabled() || item->width()<1 || item->height()<1) return false;
        const QPoint point=item->mapToScene(QPointF(item->width()/2,item->height()/2)).toPoint();
        if (!QRect(QPoint(0,0),window->size()).contains(point)) return false;
        QTest::mouseClick(window,Qt::LeftButton,Qt::NoModifier,point);
        return true;
    }
    static bool enabled(QObject *root, const char *name) {
        auto *item = named(root, name);
        return item && item->property("enabled").toBool();
    }
    static void setup(QQmlApplicationEngine &engine, FakeBridge &bridge, FakeProfiles &profiles) {
        engine.rootContext()->setContextProperty("bridge", &bridge);
        engine.rootContext()->setContextProperty("profiles", &profiles);
        engine.rootContext()->setContextProperty("demoMode", true);
        engine.rootContext()->setContextProperty("profiler", new ProfilerModel(&engine));
        engine.load(QUrl(QStringLiteral("qrc:/qml/Main.qml")));
    }
private slots:
    void initTestCase() {
        QVERIFY(settings.isValid());
        QCoreApplication::setOrganizationName("scrcpy-dashboard-test");
        QCoreApplication::setApplicationName("qml-fixture");
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settings.path());
    }
    void dashboardKeyboardAndGuards() {
        FakeBridge bridge;
        FakeProfiles profiles;
        bridge.devices = {row("fixture-first", "offline"), row("fixture-second", "device"), row("fixture-third", "unauthorized")};
        QQmlApplicationEngine engine;
        setup(engine, bridge, profiles);
        QCOMPARE(engine.rootObjects().size(), 1);
        auto *root = engine.rootObjects().first();
        auto *window = qobject_cast<QQuickWindow *>(root);
        QVERIFY(window);
        QVERIFY(named(root, "deviceList"));
        auto *list = qobject_cast<QQuickItem *>(named(root, "deviceList"));
        QVERIFY(list);
        QCOMPARE(list->property("count").toInt(), 3);
        QVERIFY(!enabled(root,"startButton"));
        QVERIFY(!root->property("detailOpen").toBool());
        QTRY_VERIFY(visible(root,"masterPage"));
        QVERIFY(!visible(root,"detailPage"));

        // Explicitly select the second serial by keyboard. The model labels are identical/long.
        list->forceActiveFocus();
        QVERIFY(list->setProperty("currentIndex", 1));
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_VERIFY(root->property("detailOpen").toBool());
        QTRY_VERIFY(visible(root,"detailPage"));
        QTRY_COMPARE(root->property("selectedSerial").toString(), QString("fixture-second"));
        QVERIFY(enabled(root,"startButton"));
        QMetaObject::invokeMethod(named(root,"startButton"),"clicked");
        QCOMPARE(bridge.calledSerial, QString("fixture-second"));
        QCOMPARE(bridge.calledProfile, profiles.profilePath);
        QVERIFY(bridge.calledAutoRetry);
        QCOMPARE(named(root,"fpsActualLabel")->property("text").toString(), QString("60 / N/A"));

        // ADB loss while still streaming: no new starts, but an owned session may stop.
        auto stream=row("fixture-second", "offline", "streaming");
        stream["fpsActual"]=59.25;
        stream["codecActual"]="h265";
        bridge.devices[1]=stream;
        bridge.connected = false; emit bridge.connectedChanged(); emit bridge.devicesChanged();
        QTRY_VERIFY(!enabled(root,"startButton"));
        QTRY_VERIFY(enabled(root,"stopButton"));
        QTRY_COMPARE(named(root,"fpsActualLabel")->property("text").toString(),QString("60 / 59.25"));
        QTRY_COMPARE(named(root,"codecActualLabel")->property("text").toString().toLower(),QString("h264 / h265"));
        QMetaObject::invokeMethod(named(root,"stopButton"),"clicked");
        QCOMPARE(bridge.calledSerial, QString("fixture-second"));
        QCOMPARE(bridge.command, QString("stop"));
        bridge.devices[1] = row("fixture-second", "device");
        bridge.connected = true; emit bridge.connectedChanged(); emit bridge.devicesChanged();
        profiles.dirty = true; emit profiles.changed();
        QTRY_VERIFY(!enabled(root,"startButton"));
        QVERIFY(enabled(root,"saveProfileButton"));
        profiles.dirty = false; emit profiles.changed();
        QTRY_VERIFY(enabled(root,"startButton"));

        // Search only changes the visible list, not the selected serial routed to commands.
        QVERIFY(named(root,"deviceFilter")->setProperty("text", "fixture-third"));
        QTRY_COMPARE(list->property("count").toInt(), 1);
        QCOMPARE(root->property("selectedSerial").toString(), QString("fixture-second"));
        QVERIFY(named(root,"deviceFilter")->setProperty("text", ""));
        QVERIFY(root->setProperty("width", 1008));
        QVERIFY(root->setProperty("height", 680));
        // QtCore.Settings batches alias writes. Allow the asynchronous write to reach
        // the isolated INI before destroying the window, then verify a fresh engine restores it.
        QTRY_COMPARE(root->property("width").toInt(),1008);
        QTRY_COMPARE(root->property("height").toInt(),680);
        QSettings layout;
        auto savedWidth = [&layout] { layout.sync(); return layout.value("DashboardLayoutV1/windowWidth").toInt(); };
        auto savedHeight = [&layout] { layout.sync(); return layout.value("DashboardLayoutV1/windowHeight").toInt(); };
        QTRY_COMPARE_WITH_TIMEOUT(savedWidth(),1008,2000);
        QTRY_COMPARE_WITH_TIMEOUT(savedHeight(),680,2000);
        window->close();
        QTRY_COMPARE(bridge.command, QString("shutdown"));
    }
    void restoreLayoutWithoutSelectingDevice() {
        FakeBridge bridge;
        FakeProfiles profiles;
        QQmlApplicationEngine engine;
        setup(engine, bridge, profiles);
        QCOMPARE(engine.rootObjects().size(), 1);
        auto *root = engine.rootObjects().first();
        // Settings is scoped to the fixture's isolated user directory, never the real app.
        QCOMPARE(root->property("width").toInt(), 1008);
        QCOMPARE(root->property("height").toInt(), 680);
        QVERIFY(root->property("selectedSerial").toString().isEmpty());
        QVERIFY(!enabled(root,"startButton"));
        qobject_cast<QQuickWindow *>(root)->close();
    }
    void cardsGearAndBreadcrumbRouteExactSerial() {
        FakeBridge bridge; FakeProfiles profiles; QQmlApplicationEngine engine;
        for (const char *id:{"usb-left","usb-right","10.1.1.2:5555","usb-last"})
            bridge.devices.append(row(QString::fromLatin1(id),"device"));
        setup(engine,bridge,profiles);
        QCOMPARE(engine.rootObjects().size(),1);
        auto *root=engine.rootObjects().first();
        auto *window=qobject_cast<QQuickWindow*>(root);
        QVERIFY(window);
        window->resize(1240,800);
        QTRY_VERIFY(visual(window->contentItem(),"gear_1"));
        QVERIFY(clickVisible(window,"gear_1"));
        QTRY_COMPARE(root->property("selectedSerial").toString(),QString("usb-right"));
        QTRY_VERIFY(visible(root,"detailPage"));
        QVERIFY(bridge.command.isEmpty()); // navigation must never open SDL automatically
        QTRY_VERIFY(visual(window->contentItem(),"detailBackButton"));
        QTRY_VERIFY_WITH_TIMEOUT(!root->property("detailOpen").toBool() || (clickVisible(window,"detailBackButton") && !root->property("detailOpen").toBool()),1000);
        QTRY_VERIFY(!visible(root,"detailPage"));
        QTRY_VERIFY(visual(window->contentItem(),"deviceRow_0"));
        QTRY_VERIFY_WITH_TIMEOUT(root->property("detailOpen").toBool() || (clickVisible(window,"deviceRow_0") && root->property("detailOpen").toBool()),1000);
        QTRY_COMPARE(root->property("selectedSerial").toString(),QString("usb-left"));
        QVERIFY(bridge.command.isEmpty());
        QTRY_VERIFY_WITH_TIMEOUT(!root->property("detailOpen").toBool() || (clickVisible(window,"backButton") && !root->property("detailOpen").toBool()),1000);
        // A stopped/reordered device list still routes exact serial, never a model label or stale index.
        auto first=bridge.devices.takeFirst(); bridge.devices.append(first); emit bridge.devicesChanged();
        // The persistent list coalesces model updates; wait for the *role*, not
        // merely an existing gear object, before clicking the newly ordered tile.
        auto serialAtOne=[&] {
            auto *item=visual(window->contentItem(),"deviceRow_1");
            if (!item) return QString();
            auto v=item->property("device");
            auto data=v.metaType()==QMetaType::fromType<QJSValue>()?v.value<QJSValue>().toVariant().toMap():v.toMap();
            return data.value("serial").toString();
        };
        QTRY_COMPARE(serialAtOne(),QString("10.1.1.2:5555"));
        QTRY_VERIFY(visual(window->contentItem(),"gear_1"));
        QTRY_VERIFY_WITH_TIMEOUT(root->property("detailOpen").toBool() || (clickVisible(window,"gear_1") && root->property("detailOpen").toBool()),1000);
        QTRY_COMPARE(root->property("selectedSerial").toString(),QString("10.1.1.2:5555"));
        QVERIFY(bridge.command.isEmpty());
        window->close();
    }
    void deviceTilesStayStableWhileMetricsChange() {
        FakeBridge bridge; FakeProfiles profiles; QQmlApplicationEngine engine;
        bridge.devices={row("alpha","device"),row("beta","device"),row("gamma","device")};
        setup(engine,bridge,profiles);
        QCOMPARE(engine.rootObjects().size(),1);
        auto *root=engine.rootObjects().first();
        auto *window=qobject_cast<QQuickWindow*>(root);
        QVERIFY(window); window->resize(1240,800);
        QTRY_VERIFY(visual(window->contentItem(),"deviceRow_0"));
        QTRY_VERIFY(visual(window->contentItem(),"deviceRow_1"));
        QTRY_VERIFY(visual(window->contentItem(),"deviceRow_2"));
        QPointer<QQuickItem> first=visual(window->contentItem(),"deviceRow_0");
        QPointer<QQuickItem> second=visual(window->contentItem(),"deviceRow_1");
        QPointer<QQuickItem> art=visual(first,"devicePhoneArt");
        QVERIFY(art);
        const auto variant=art->property("variant");
        for(int i=0;i<5;++i) {
            auto updated=bridge.devices[0].toMap();
            updated["fpsActual"]=i; updated["streamingMs"]=i*250;
            bridge.devices[0]=updated; emit bridge.devicesChanged();
            QTest::qWait(30);
            QCOMPARE(visual(window->contentItem(),"deviceRow_0"),first.data());
            QCOMPARE(visual(window->contentItem(),"deviceRow_1"),second.data());
            QCOMPARE(visual(first,"devicePhoneArt"),art.data());
        }
        auto state=bridge.devices[0].toMap(); state["state"]="offline"; state["sessionState"]="retry_wait";
        bridge.devices[0]=state; emit bridge.devicesChanged();
        auto data=[&] {
            if (!first) return QVariantMap{};
            auto v=first->property("device");
            return v.metaType()==QMetaType::fromType<QJSValue>()?v.value<QJSValue>().toVariant().toMap():v.toMap();
        };
        QTRY_COMPARE(data().value("state").toString(),QString("offline"));
        QCOMPARE(data().value("sessionState").toString(),QString("retry_wait"));
        QCOMPARE(visual(window->contentItem(),"deviceRow_0"),first.data());
        QCOMPARE(visual(first,"devicePhoneArt"),art.data());
        QCOMPARE(art->property("variant"),variant);
        auto data0=bridge.devices.takeFirst(); bridge.devices.append(data0); emit bridge.devicesChanged();
        QTRY_COMPARE(visual(window->contentItem(),"deviceRow_2"),first.data());
        QCOMPARE(visual(first,"devicePhoneArt"),art.data());
        QVERIFY(named(root,"deviceFilter")->setProperty("text","alpha"));
        QTRY_COMPARE(visual(window->contentItem(),"deviceRow_0"),first.data());
        QVERIFY(named(root,"deviceFilter")->setProperty("text",""));
        QTRY_COMPARE(visual(window->contentItem(),"deviceRow_2"),first.data());
        QCOMPARE(visual(first,"devicePhoneArt"),art.data());
        window->close();
    }
    void profilerPanelUsesSelectedFixture() {
        FakeBridge bridge; FakeProfiles profiles; QQmlApplicationEngine engine;
        bridge.devices={row("abc-fixture","device","streaming")};
        setup(engine,bridge,profiles);
        QCOMPARE(engine.rootObjects().size(),1);
        auto *root=engine.rootObjects().first();
        auto *window=qobject_cast<QQuickWindow*>(root);
        auto *model=qobject_cast<ProfilerModel *>(engine.rootContext()->contextProperty("profiler").value<QObject*>());
        QVERIFY(model && window); QVERIFY(!model->enabled());
        QVERIFY(openDevice(root,"abc-fixture"));
        QTRY_VERIFY(visible(root,"detailPage"));
        QVERIFY(!visible(root,"profilerPanel"));
        QVERIFY(QMetaObject::invokeMethod(named(root,"profilerTab"),"clicked"));
        QTRY_VERIFY(visible(root,"profilerPanel"));
        QTRY_COMPARE(model->serial(),QString("abc-fixture"));
        QVERIFY(model->enabled());
        QVERIFY(!enabled(root,"profilerSampling")); // legacy manager
        model->setAvailable(true);
        QTRY_VERIFY(enabled(root,"profilerSampling"));
        const QJsonObject point{{"generation",1},{"seq",1},{"elapsed_ms",1000},{"metrics",QJsonArray{
            QJsonObject{{"key","fps"},{"unit","fps"},{"status","ok"},{"value",0},{"age_ms",0}},
            QJsonObject{{"key","pc_ram"},{"unit","MiB"},{"status","unavailable"},{"value",QJsonValue()}}
        }}};
        QVERIFY(model->ingest("abc-fixture","session",1,point));
        auto *range=named(root,"profilerRange");
        QVERIFY(range);
        QVERIFY(range->setProperty("currentIndex",3));
        QVERIFY(QMetaObject::invokeMethod(range,"activated",Q_ARG(int,3)));
        QCOMPARE(model->rangeSeconds(),300);
        QVERIFY(QMetaObject::invokeMethod(named(root,"profilerPause"),"clicked"));
        QVERIFY(model->paused());
        window->resize(850,580);
        auto *chart=qobject_cast<QQuickItem*>(named(root,"profilerChart_fps"));
        QVERIFY(chart);
        QTRY_VERIFY(chart->width()>0 && chart->width()<window->width());
        QTemporaryDir tmp; QVERIFY(tmp.isValid());
        QVERIFY(named(root,"profilerExportPath")->setProperty("text",tmp.filePath("perf.csv")));
        QVERIFY(enabled(root,"profilerExport"));
        QVERIFY(QMetaObject::invokeMethod(named(root,"profilerExport"),"clicked"));
        QVERIFY(QFile::exists(tmp.filePath("perf.csv")));
        QVERIFY(QMetaObject::invokeMethod(named(root,"configurationTab"),"clicked"));
        QTRY_VERIFY(model->serial().isEmpty());
        QVERIFY(!visible(root,"profilerPanel"));
        QVERIFY(bridge.command.isEmpty());
        window->close();
    }
    void profileDeletionRequiresConfirmationAndRevalidates() {
        FakeBridge bridge; FakeProfiles profiles; QQmlApplicationEngine engine;
        bridge.devices={row("fixture","device")};
        setup(engine,bridge,profiles); QCOMPARE(engine.rootObjects().size(),1);
        auto *root=engine.rootObjects().first(); auto *window=qobject_cast<QQuickWindow*>(root);
        QVERIFY(window); QVERIFY(openDevice(root,"fixture")); QTRY_VERIFY(visible(root,"detailPage"));
        QVERIFY(!enabled(root,"deleteSavedProfileButton"));
        profiles.savedProfiles={QVariantMap{{"name","Protected"},{"path",profiles.profilePath}},
                               QVariantMap{{"name","Saved"},{"path","saved-profile.json"}}};
        emit profiles.changed();
        auto *picker=named(root,"savedProfilePicker"); QVERIFY(picker);
        QTRY_COMPARE(picker->property("count").toInt(),2);
        QVERIFY(picker->setProperty("currentIndex",0));
        QVERIFY(QMetaObject::invokeMethod(picker,"activated",Q_ARG(int,0)));
        QVERIFY(!enabled(root,"deleteSavedProfileButton"));
        QVERIFY(picker->setProperty("currentIndex",1));
        QVERIFY(QMetaObject::invokeMethod(picker,"activated",Q_ARG(int,1)));
        QTRY_VERIFY(enabled(root,"deleteSavedProfileButton"));
        auto *btn=named(root,"deleteSavedProfileButton"); auto *dialog=named(root,"deleteProfileDialog");
        QVERIFY(btn && dialog); QVERIFY(QMetaObject::invokeMethod(btn,"clicked"));
        QTRY_VERIFY(dialog->property("visible").toBool());
        QVERIFY(QMetaObject::invokeMethod(dialog,"reject"));
        QVERIFY(profiles.deletedPath.isEmpty());
        QTRY_VERIFY(!dialog->property("visible").toBool());
        QVERIFY(QMetaObject::invokeMethod(btn,"clicked"));
        QTRY_VERIFY(dialog->property("visible").toBool());
        profiles.protectedPath="saved-profile.json"; // ownership changes while prompt open
        QVERIFY(QMetaObject::invokeMethod(dialog,"accept"));
        QVERIFY(profiles.deletedPath.isEmpty());
        profiles.protectedPath.clear();
        QTRY_VERIFY(!dialog->property("visible").toBool());
        QVERIFY(QMetaObject::invokeMethod(btn,"clicked"));
        QTRY_VERIFY(dialog->property("visible").toBool());
        QVERIFY(QMetaObject::invokeMethod(dialog,"accept"));
        QCOMPARE(profiles.deletedPath,QString("saved-profile.json"));
        QCOMPARE(profiles.savedProfiles.size(),1);
        QVERIFY(bridge.command.isEmpty());
        window->close();
    }
    void sessionOptionsUseNativeCheckboxes() {
        FakeBridge bridge; FakeProfiles profiles; QQmlApplicationEngine engine;
        bridge.devices={row("usb-options","device")};
        setup(engine, bridge, profiles);
        QCOMPARE(engine.rootObjects().size(), 1);
        auto *root = engine.rootObjects().first();
        auto *window = qobject_cast<QQuickWindow *>(root);
        QVERIFY(openDevice(root,"usb-options"));
        QTRY_VERIFY(visible(root,"detailPage"));
        for (const char *name : {"option_turn_screen_off","option_stay_awake","option_power_off_on_close",
                                  "option_show_touches","option_no_control","option_fullscreen","option_always_on_top","option_presentation","option_software_decode"})
            QVERIFY2(named(root,name),name);
        auto *off = qobject_cast<QQuickItem *>(named(root,"option_turn_screen_off"));
        auto *view = qobject_cast<QQuickItem *>(named(root,"option_no_control"));
        QVERIFY(off && view && window);
        auto press = [window](QQuickItem *it) {
            it->forceActiveFocus(Qt::TabFocusReason);
            QTest::keyClick(window, Qt::Key_Space);
        };
        QVERIFY(!off->property("checked").toBool());
        press(off); QTRY_VERIFY(profiles.sessionOptions.value("turn_screen_off").toBool());
        QVERIFY(!view->isEnabled());
        QVERIFY(profiles.dirty);
        press(off); QTRY_VERIFY(view->isEnabled());
        press(view);
        for (const char *name : {"option_turn_screen_off","option_stay_awake","option_power_off_on_close","option_show_touches"})
            QTRY_VERIFY(!enabled(root,name));
        QVERIFY(enabled(root,"option_fullscreen"));
        QVERIFY(enabled(root,"option_presentation"));
        profiles.sessionOptions.insert("presentation",true);
        profiles.dirty=false; emit profiles.changed();
        QTRY_VERIFY(enabled(root,"startButton"));
        auto *record=qobject_cast<QQuickItem*>(named(root,"recordCheck"));
        QVERIFY(record);
        record->setProperty("checked",true);
        QTRY_VERIFY(!enabled(root,"startButton")); // raw recording is never a protected output
        record->setProperty("checked",false);
        QTRY_VERIFY(enabled(root,"startButton"));
        profiles.audioOnly=true; emit profiles.changed();
        QTRY_VERIFY(!enabled(root,"option_fullscreen"));
        QTRY_VERIFY(!enabled(root,"option_always_on_top"));
        QTRY_VERIFY(!enabled(root,"option_presentation"));
        QTRY_VERIFY(!enabled(root,"option_software_decode"));
        QVERIFY(bridge.command.isEmpty()); // editing cannot launch or touch a device
        window->close();
    }
    void fluentKeyboardAndMinimumWindow() {
        FakeBridge bridge;
        FakeProfiles profiles;
        bridge.devices = {row("alpha", "unauthorized"), row("beta", "device")};
        QQmlApplicationEngine engine;
        setup(engine, bridge, profiles);
        QCOMPARE(engine.rootObjects().size(), 1);
        auto *root=engine.rootObjects().first();
        auto *window=qobject_cast<QQuickWindow*>(root);
        QVERIFY(window);
        window->resize(850,580);
        QCoreApplication::processEvents();
        for (const char *name: {"deviceFilter","refreshButton","statusFilter","deviceList"}) {
            auto *it=qobject_cast<QQuickItem*>(named(root,name));
            QVERIFY2(it,name);
            auto r=it->mapRectToScene(QRectF(0,0,it->width(),it->height()));
            QVERIFY2(r.width()>0 && r.left()>=0 && r.right()<=window->width()+1,name);
        }
        auto *combo=qobject_cast<QQuickItem*>(named(root,"statusFilter"));
        QVERIFY(combo); combo->forceActiveFocus(Qt::TabFocusReason);
        QVERIFY(combo->hasActiveFocus());
        auto *popup=combo->property("popup").value<QObject*>();
        QVERIFY(popup);
        QTest::keyClick(window,Qt::Key_Space);
        QTRY_VERIFY(popup->property("visible").toBool());
        QTest::keyClick(window,Qt::Key_Down);
        QTest::keyClick(window,Qt::Key_Return);
        QTRY_VERIFY(!popup->property("visible").toBool());
        QCOMPARE(combo->property("currentIndex").toInt(),1);
        auto *list=named(root,"deviceList");
        QTRY_COMPARE(list->property("count").toInt(),1);

        auto *filter=qobject_cast<QQuickItem*>(named(root,"deviceFilter"));
        filter->forceActiveFocus(Qt::TabFocusReason);
        QVERIFY(filter->hasActiveFocus());
        QTest::keyClick(window,Qt::Key_A);
        QCOMPARE(filter->property("text").toString(),QString("a"));
        QTest::keyClick(window,Qt::Key_Escape);
        QVERIFY(filter->property("text").toString().isEmpty());

        QVERIFY(openDevice(root,"beta"));
        QTRY_VERIFY(visible(root,"detailPage"));
        for (const char *name : {"detailBackButton","startButton","stopButton","retryButton"}) {
            auto *it=qobject_cast<QQuickItem*>(named(root,name));
            QVERIFY2(it,name);
            QTRY_VERIFY_WITH_TIMEOUT(it->mapToScene(QPointF(0,0)).x()>=-1
                    && it->mapToScene(QPointF(it->width(),0)).x()<=window->width()+1 && it->width()>0,800);
        }
        QVERIFY(QMetaObject::invokeMethod(root,"goBack"));
        QTRY_VERIFY(visible(root,"masterPage"));
        window->close();
    }

};

QTEST_MAIN(QmlDashboardTest)
#include "tst_qml.moc"
