#include "profiles.h"
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QTemporaryDir>
#include <QtTest>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#else
#include <cerrno>
#include <unistd.h>
#endif

class ProfileTest : public QObject {
    Q_OBJECT
private slots:
    void immutableAndExport();
    void importRejectsMalformed();
    void sessionOptionsArePinnedAndRoundTrip();
    void deleteOnlyManagedUnpinnedProfile();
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
    p.setSessionOption("presentation",true);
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
    QVERIFY(argv.contains("--presentation"));
    QVERIFY(!argv.contains("--no-control"));
    p.exportArgs("usb02",true);
    QVERIFY(!p.busy());
    QVERIFY(p.exportJson().isEmpty()); // export never suggests an unmasked raw recording
    QVERIFY(!p.error().isEmpty());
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

void ProfileTest::deleteOnlyManagedUnpinnedProfile() {
    QTemporaryDir managed, external;
    QVERIFY(managed.isValid() && external.isValid());
    const auto builtin = managed.filePath("preset.json");
    const auto outside = external.filePath("profile-00000000-0000-4000-8000-000000000001.json");
    const auto arbitrary = managed.filePath("not-a-saved-profile.json");
    const auto other = managed.filePath("profile-00000000-0000-4000-8000-000000000002.json");
    const auto link = managed.filePath("profile-00000000-0000-4000-8000-000000000003.json");
    QVERIFY(put(builtin, draft(managed, 60)));
    QVERIFY(put(outside, draft(external, 90)));
    QVERIFY(put(arbitrary, draft(managed, 30)));
    QVERIFY(put(other, draft(managed, 100)));
    // A hardlink with a valid-looking app filename cannot be authorized.
#ifdef Q_OS_WIN
    const auto linkNative = QDir::toNativeSeparators(link);
    const auto outsideNative = QDir::toNativeSeparators(outside);
    const bool linked = CreateHardLinkW(reinterpret_cast<LPCWSTR>(linkNative.utf16()),
                                       reinterpret_cast<LPCWSTR>(outsideNative.utf16()), nullptr);
    const unsigned long linkError = linked ? 0 : GetLastError();
#else
    const bool linked = (::link(QFile::encodeName(outside).constData(), QFile::encodeName(link).constData()) == 0);
    const unsigned long linkError = linked ? 0 : static_cast<unsigned long>(errno);
#endif
    if (!linked)
        qWarning("Hardlink creation unavailable (OS error %lu); link-specific coverage skipped (all other deletion assertions still run).", linkError);
    Profiles p(manager(), builtin);
    p.setCatalog({builtin, outside, arbitrary, other, link});
    QTRY_VERIFY_WITH_TIMEOUT(!p.busy(), 7000);
    QVERIFY(p.savedProfiles().isEmpty());
    QVERIFY(!p.deleteSavedProfile(other)); // No managed scope was installed.
    QString pinned;
    p.setDeletionScope(managed.path(), [&](const QString &file) { return file == pinned; });
    QCOMPARE(p.savedProfiles().size(), 1);
    QCOMPARE(p.savedProfiles().first().toMap().value("path").toString(), other);
    for (const auto &path : {builtin, outside, arbitrary, link, managed.filePath("../unexpected.json")}) {
        QVERIFY(!p.deletionBlockReason(path).isEmpty());
        QVERIFY(!p.deleteSavedProfile(path));
    }
    p.setDraft(p.binary(), p.recordDir(), 75, p.bitrate(), p.codec(), p.audioOnly());
    p.save();
    QTRY_VERIFY_WITH_TIMEOUT(!p.busy(), 7000);
    QVERIFY2(!p.dirty(), qPrintable(p.error()));
    const auto saved = p.profilePath();
    QVERIFY(saved != builtin && QFileInfo(saved).isFile());
    QCOMPARE(p.savedProfiles().size(), 2);
    QVERIFY(!p.deleteSavedProfile(saved)); // The current selection is protected.

    p.applyPreset(0);
    QTRY_VERIFY_WITH_TIMEOUT(!p.busy(), 7000);
    QCOMPARE(p.profilePath(), builtin);
    p.setSessionOption("fullscreen", true); // Leave unsaved configuration intact.
    QVERIFY(p.dirty());
    const auto options = p.sessionOptions();
    pinned = saved;
    QVERIFY(!p.deletionBlockReason(saved).isEmpty());
    QVERIFY(!p.deleteSavedProfile(saved));
    QVERIFY(QFileInfo(saved).isFile());
    pinned.clear();
    QVERIFY(p.deletionBlockReason(saved).isEmpty());
    // Recheck live guard on deletion, not just when confirmation was opened.
    pinned = saved;
    QVERIFY(!p.deleteSavedProfile(saved));
    pinned.clear();
    QVERIFY2(p.deleteSavedProfile(saved), qPrintable(p.error()));
    QVERIFY(!QFileInfo::exists(saved));
    QCOMPARE(p.savedProfiles().size(), 1);
    QVERIFY(!p.presetNames().contains(QFileInfo(saved).completeBaseName()));
    QCOMPARE(p.profilePath(), builtin);
    QCOMPARE(p.sessionOptions(), options);
    QVERIFY(p.dirty());
    QVERIFY(!p.deleteSavedProfile(saved)); // No second deletion of stale path.
    QCOMPARE(get(builtin), draft(managed, 60));
    QCOMPARE(get(outside), draft(external, 90));
    QCOMPARE(get(arbitrary), draft(managed, 30));
    QCOMPARE(get(other), draft(managed, 100));
    if (linked) QVERIFY(QFileInfo(link).exists());
}

QTEST_GUILESS_MAIN(ProfileTest)
#include "tst_profiles.moc"
