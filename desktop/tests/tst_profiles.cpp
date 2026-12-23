#include "profiles.h"
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QTemporaryDir>
#include <QtTest>

class ProfileTest : public QObject {
    Q_OBJECT
private slots:
    void immutableAndExport();
    void importRejectsMalformed();
    void sessionOptionsArePinnedAndRoundTrip();
private:
    static QString manager() {
        QString path = qEnvironmentVariable("SCRCPY_TEST_MANAGER");
#ifdef Q_OS_WIN
        if (path.isEmpty()) path = QDir::current().absoluteFilePath("engine/target/release/scrcpy-session.exe");
#else
        if (path.isEmpty()) path = QDir::current().absoluteFilePath("engine/target/release/scrcpy-session");
#endif
        return path;
    }
    static QByteArray draft(const QTemporaryDir &dir, int fps) {
        return QJsonDocument(QJsonObject{
            {"version",1}, {"binary", QCoreApplication::applicationFilePath()},
            {"record_dir",dir.path()}, {"fps",fps},{"bitrate",8000000},
            {"codec","h264"},{"audio_only",false}}).toJson();
    }
    static bool put(const QString &path, const QByteArray &data) {
        QFile file(path);
        return file.open(QIODevice::WriteOnly | QIODevice::NewOnly)
            && file.write(data) == data.size();
    }
    static QByteArray get(const QString &path) {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly)) return {};
        return file.readAll();
    }
};

void ProfileTest::immutableAndExport() {
    QVERIFY2(QFileInfo(manager()).isFile(), "build the actual Rust scrcpy-session release first");
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const auto first = dir.filePath("normal.json");
    const auto second = dir.filePath("high refresh.json");
    const auto original = draft(dir, 60);
    QVERIFY(put(first, original));
    QVERIFY(put(second, draft(dir, 120)));
    Profiles p(manager(), first);
    p.setCatalog({first, second});
    QTRY_VERIFY_WITH_TIMEOUT(!p.busy(), 7000);
    QVERIFY2(p.valid(), qPrintable(p.error()));
    QVERIFY(!p.dirty());
    QCOMPARE(p.profilePath(), first);
    p.applyPreset(1);
    QTRY_VERIFY_WITH_TIMEOUT(!p.busy(), 7000);
    QCOMPARE(p.fps(), 120);
    QCOMPARE(p.profilePath(), second);
    QVERIFY(!p.dirty());

    p.setDraft(p.binary(), p.recordDir(), 0, 8000000, "h264", false);
    QVERIFY(!p.valid());
    QVERIFY(p.dirty());
    p.setDraft(p.binary(), p.recordDir(), 55, 100000, "h265", false);
    QVERIFY(p.valid());
    p.save();
    QTRY_VERIFY_WITH_TIMEOUT(!p.busy(), 7000);
    QVERIFY2(!p.dirty(), qPrintable(p.error()));
    QVERIFY(p.profilePath() != first && p.profilePath() != second);
    QCOMPARE(get(first), original);
    QCOMPARE(get(second), draft(dir, 120));
    QVERIFY(QFileInfo(p.profilePath()).isFile());

    p.exportArgs("fixture-host:5555", false);
    QTRY_VERIFY_WITH_TIMEOUT(!p.busy(), 7000);
    const auto actual = QJsonDocument::fromJson(p.exportJson().toUtf8()).object();
    QProcess authoritative;
    authoritative.start(manager(), {"export-args",p.profilePath(),"fixture-host:5555"});
    QVERIFY(authoritative.waitForFinished(5000));
    QCOMPARE(authoritative.exitCode(), 0);
    QCOMPARE(actual, QJsonDocument::fromJson(authoritative.readAllStandardOutput()).object());
    const QJsonArray argv = actual.value("args").toArray();
    QVERIFY(argv.contains("--video-bit-rate=100000"));
    QVERIFY(argv.contains("--video-codec=h265"));
    QVERIFY(argv.contains("--max-fps=55"));
    p.exportArgs("fixture-host:5555", true);
    QTRY_VERIFY_WITH_TIMEOUT(!p.busy(), 7000);
    const auto recorded = QJsonDocument::fromJson(p.exportJson().toUtf8()).object();
    const QJsonArray recordArgs = recorded.value("args").toArray();
    QCOMPARE(recordArgs.at(recordArgs.size() - 2).toString(), "--record");
    QVERIFY(recordArgs.last().toString().contains("<NEW_UNIQUE_DIR>"));
    QCOMPARE(recordArgs.size(), argv.size()+2);
    QVERIFY(recorded.value("recording_placeholder").toBool());
}

void ProfileTest::sessionOptionsArePinnedAndRoundTrip() {
    QTemporaryDir tmp; QVERIFY(tmp.isValid());
    const auto legacy = tmp.filePath("legacy.json");
    const auto oldBytes = draft(tmp,60);
    QVERIFY(put(legacy, oldBytes));
    Profiles p(manager(), legacy);
    QTRY_VERIFY_WITH_TIMEOUT(!p.busy(), 7000);
    QVERIFY2(p.valid(), qPrintable(p.error()));
    QVERIFY(p.sessionOptions().isEmpty());
    p.setSessionOption("turn_screen_off",true);
    p.setSessionOption("no_control",true);
    QVERIFY(!p.valid());
    p.setSessionOption("no_control",false);
    p.setSessionOption("fullscreen",true);
    // Editing unrelated fields must retain every switch.
    p.setDraft(p.binary(),p.recordDir(),75,p.bitrate(),"h265",false);
    QVERIFY(p.valid() && p.dirty());
    p.save(); QTRY_VERIFY_WITH_TIMEOUT(!p.busy(),7000);
    QVERIFY2(!p.dirty(), qPrintable(p.error()));
    const auto saved = p.profilePath(); QVERIFY(saved != legacy);
    QCOMPARE(get(legacy),oldBytes);
    p.exportArgs("usb02"); QTRY_VERIFY_WITH_TIMEOUT(!p.busy(),7000);
    const auto argv=QJsonDocument::fromJson(p.exportJson().toUtf8()).object()["args"].toArray();
    QVERIFY(argv.contains("--turn-screen-off") && argv.contains("--fullscreen"));
    QVERIFY(!argv.contains("--no-control"));
    Profiles imported(manager(),legacy); QTRY_VERIFY_WITH_TIMEOUT(!imported.busy(),7000);
    imported.loadFrom(saved); QTRY_VERIFY_WITH_TIMEOUT(!imported.busy(),7000);
    QVERIFY2(imported.dirty() && imported.valid(),qPrintable(imported.error()));
    QCOMPARE(imported.sessionOptions(),p.sessionOptions());
    imported.reload(); QTRY_VERIFY_WITH_TIMEOUT(!imported.busy(),7000);
    QVERIFY(imported.sessionOptions().isEmpty());
}
void ProfileTest::importRejectsMalformed() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const auto first = dir.filePath("saved.json");
    QVERIFY(put(first, draft(dir, 60)));
    Profiles p(manager(), first);
    QTRY_VERIFY_WITH_TIMEOUT(!p.busy(), 7000);
    QVERIFY(!p.dirty());
    const auto good = dir.filePath("external.json");
    QVERIFY(put(good, draft(dir, 50)));
    p.loadFrom(good);
    QTRY_VERIFY_WITH_TIMEOUT(!p.busy(), 7000);
    QVERIFY(p.dirty());
    QCOMPARE(p.profilePath(), first);
    QCOMPARE(p.fps(), 50);
    p.reload();
    QTRY_VERIFY_WITH_TIMEOUT(!p.busy(), 7000);
    QCOMPARE(p.fps(), 60);
    QVERIFY(!p.dirty());
    const auto duplicate = dir.filePath("duplicate.json");
    auto bad = draft(dir, 50);
    bad.replace("\"fps\": 50", "\"fps\": 55,\"fps\": 50");
    QVERIFY(put(duplicate, bad));
    p.loadFrom(duplicate);
    QTRY_VERIFY_WITH_TIMEOUT(!p.busy(), 7000);
    QVERIFY(!p.error().isEmpty());
    QCOMPARE(p.profilePath(), first);
    QCOMPARE(p.fps(), 60);
    QVERIFY(!p.dirty());
    p.setDraft("relative.exe", p.recordDir(), 60, 8000000, "h264", false);
    QVERIFY(!p.valid());
    p.save();
    QVERIFY(p.dirty());
    QCOMPARE(get(first), draft(dir, 60));
}

QTEST_GUILESS_MAIN(ProfileTest)
#include "tst_profiles.moc"
