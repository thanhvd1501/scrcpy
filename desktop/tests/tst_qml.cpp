#include <QtTest>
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
    static bool enabled(QObject *root, const char *name) {
        auto *item = named(root, name);
        return item && item->property("enabled").toBool();
    }
    static void setup(QQmlApplicationEngine &engine, FakeBridge &bridge, FakeProfiles &profiles) {
        engine.rootContext()->setContextProperty("bridge", &bridge);
        engine.rootContext()->setContextProperty("profiles", &profiles);
        engine.rootContext()->setContextProperty("demoMode", true);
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

        // Explicitly select the second serial by keyboard. The model labels are identical/long.
        list->forceActiveFocus();
        QVERIFY(list->setProperty("currentIndex", 1));
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_COMPARE(root->property("selectedSerial").toString(), QString("fixture-second"));
        QVERIFY(enabled(root,"startButton"));
        QMetaObject::invokeMethod(named(root,"startButton"),"clicked");
        QCOMPARE(bridge.calledSerial, QString("fixture-second"));
        QCOMPARE(bridge.calledProfile, profiles.profilePath);
        QVERIFY(bridge.calledAutoRetry);
        QCOMPARE(named(root,"fpsActualLabel")->property("text").toString(), QString("60 / N/A"));

        // ADB loss while still streaming: no new starts, but an owned session may stop.
        bridge.devices[1] = row("fixture-second", "offline", "streaming");
        bridge.connected = false; emit bridge.connectedChanged(); emit bridge.devicesChanged();
        QTRY_VERIFY(!enabled(root,"startButton"));
        QTRY_VERIFY(enabled(root,"stopButton"));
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
    void sessionOptionsUseNativeCheckboxes() {
        FakeBridge bridge; FakeProfiles profiles; QQmlApplicationEngine engine;
        setup(engine, bridge, profiles);
        QCOMPARE(engine.rootObjects().size(), 1);
        auto *root = engine.rootObjects().first();
        auto *window = qobject_cast<QQuickWindow *>(root);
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
        press(view); QTRY_VERIFY(!off->isEnabled());
        QVERIFY(enabled(root,"option_fullscreen"));
        profiles.audioOnly=true; emit profiles.changed();
        QTRY_VERIFY(!enabled(root,"option_fullscreen"));
        QTRY_VERIFY(!enabled(root,"option_always_on_top"));
        QVERIFY(bridge.command.isEmpty()); // editing cannot launch or touch a device
        window->close();
    }
    void glassKeyboardAndMinimumWindow() {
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
        for (const char *name: {"deviceFilter","refreshButton","startButton","stopButton","retryButton"}) {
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
        window->close();
    }

};

QTEST_MAIN(QmlDashboardTest)
#include "tst_qml.moc"
