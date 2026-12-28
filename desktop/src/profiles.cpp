#include "profiles.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSet>
#include <QUuid>
#include <utility>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#include <tlhelp32.h>
#else
#include <sys/stat.h>
#endif

namespace {
bool localAbsolute(const QString &s) {
    return !s.isEmpty() && !s.contains(QChar(0)) && !s.startsWith(':')
        && QFileInfo(s).isAbsolute();
}
bool executable(const QString &path) {
    const QFileInfo info(path);
    if (!localAbsolute(path) || !info.isFile()) return false;
#ifdef Q_OS_WIN
    return info.suffix().compare("exe", Qt::CaseInsensitive) == 0;
#else
    return info.isExecutable();
#endif
}
bool integer(const QJsonValue &v, int lo, int hi) {
    return v.isDouble() && v.toInt(lo - 1) >= lo && v.toInt(lo - 1) <= hi;
}
bool samePath(const QString &a, const QString &b) {
#ifdef Q_OS_WIN
    return QDir::fromNativeSeparators(a).compare(QDir::fromNativeSeparators(b), Qt::CaseInsensitive) == 0;
#else
    return a == b;
#endif
}
bool plainDirectory(const QString &dir) {
    if (!localAbsolute(dir) || !samePath(QDir::cleanPath(dir), dir)) return false;
    const QFileInfo info(dir);
    if (!info.isDir() || info.isSymLink() || info.isJunction() || !samePath(info.canonicalFilePath(), dir))
        return false;
#ifdef Q_OS_WIN
    const auto native = QDir::toNativeSeparators(dir);
    const DWORD attrs = GetFileAttributesW(reinterpret_cast<LPCWSTR>(native.utf16()));
    return attrs != INVALID_FILE_ATTRIBUTES && !(attrs & FILE_ATTRIBUTE_REPARSE_POINT);
#else
    return true;
#endif
}
bool savedFilename(const QString &name) {
    // Exactly the immutable filenames produced by Profiles::save(), not arbitrary JSON.
    static const QRegularExpression generated(QStringLiteral(
        "^profile-[0-9a-fA-F]{8}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{12}\\.json$"));
    return generated.match(name).hasMatch();
}
bool safeRegularFile(const QString &path, bool remove) {
    const QFileInfo info(path);
    if (!info.isFile() || info.isSymLink() || info.isJunction() || info.isShortcut()
        || !samePath(info.canonicalFilePath(), path)) return false;
#ifdef Q_OS_WIN
    // Open without following a final reparse point; verify file identity and
    // resolved path. When deleting, mark the verified HANDLE for deletion,
    // rather than resolving an untrusted path again via DeleteFile.
    const auto native = QDir::toNativeSeparators(path);
    const HANDLE h = CreateFileW(reinterpret_cast<LPCWSTR>(native.utf16()),
        FILE_READ_ATTRIBUTES | (remove ? DELETE : 0),
        FILE_SHARE_READ | FILE_SHARE_WRITE | (remove ? 0 : FILE_SHARE_DELETE),
        nullptr, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    BY_HANDLE_FILE_INFORMATION attrs{};
    bool ok = GetFileType(h) == FILE_TYPE_DISK && GetFileInformationByHandle(h, &attrs)
        && !(attrs.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DEVICE))
        && attrs.nNumberOfLinks == 1;
    if (ok) {
        // VOLUME_NAME_DOS | FILE_NAME_NORMALIZED (both zero).
        wchar_t resolved[32768];
        const auto size = GetFinalPathNameByHandleW(h, resolved, DWORD(sizeof(resolved) / sizeof(resolved[0])), 0);
        ok = size > 0 && size < sizeof(resolved) / sizeof(resolved[0]);
        if (ok) {
            QString finalPath = QDir::fromNativeSeparators(QString::fromWCharArray(resolved, int(size)));
            if (finalPath.startsWith(QStringLiteral("//?/UNC/"), Qt::CaseInsensitive)) finalPath = QStringLiteral("//") + finalPath.mid(8);
            else if (finalPath.startsWith(QStringLiteral("//?/"))) finalPath = finalPath.mid(4);
            ok = samePath(finalPath, path);
        }
    }
    if (ok && remove) {
        FILE_DISPOSITION_INFO disposition{};
        disposition.DeleteFile = TRUE;
        ok = SetFileInformationByHandle(h, FileDispositionInfo, &disposition, sizeof(disposition));
    }
    CloseHandle(h);
    return ok;
#else
    struct stat attrs{};
    const auto native = QFile::encodeName(path);
    if (::lstat(native.constData(), &attrs) || !S_ISREG(attrs.st_mode) || attrs.st_nlink != 1) return false;
    return !remove || QFile::remove(path);
#endif
}
#ifdef Q_OS_WIN
bool anotherDashboardOpen() {
    // The supplied dashboard executable is the only program that manages
    // these shared profiles. Older copies may not use an interprocess lock,
    // so conservatively protect files whenever another dashboard is open.
    // Do not open, inspect command lines, or terminate any other process.
    if (QFileInfo(QCoreApplication::applicationFilePath()).fileName().compare(
            QStringLiteral("scrcpy-dashboard.exe"), Qt::CaseInsensitive) != 0)
        return false; // Synthetic tst_profiles executable uses isolated dirs.
    const HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE) return true; // Fail closed.
    PROCESSENTRY32W entry{};
    entry.dwSize = sizeof(entry);
    bool ok = Process32FirstW(snapshot, &entry);
    bool blocked = !ok;
    while (ok) {
        if (entry.th32ProcessID != GetCurrentProcessId()
            && QString::fromWCharArray(entry.szExeFile).compare(
                QStringLiteral("scrcpy-dashboard.exe"), Qt::CaseInsensitive) == 0) {
            blocked = true;
            break;
        }
        ok = Process32NextW(snapshot, &entry);
        if (!ok && GetLastError() != ERROR_NO_MORE_FILES) blocked = true;
    }
    CloseHandle(snapshot);
    return blocked;
}
#endif
const QSet<QString> deviceOptions{"turn_screen_off", "stay_awake", "power_off_on_close", "show_touches"};
const QSet<QString> sessionKeys = deviceOptions | QSet<QString>{"no_control", "fullscreen", "always_on_top", "presentation", "software_decode"};
const QStringList builtins{"Tương tác · H.264", "Tần số cao · H.264",
                           "Chất lượng · H.265", "Chỉ âm thanh"};
}

Profiles::Profiles(QString managerPath, QString initialProfilePath, QObject *parent)
    : QObject(parent), m_managerPath(std::move(managerPath)),
      m_profilePath(std::move(initialProfilePath)),
      m_saveDir(QFileInfo(m_profilePath).absolutePath()) {
    m_timeout.setSingleShot(true);
    m_timeout.setInterval(5000);
    connect(&m_timeout, &QTimer::timeout, this, [this] {
        m_failure = tr("Quản lý profile quá thời gian.");
        m_process.kill();
    });
    connect(&m_process, &QProcess::readyReadStandardOutput, this, &Profiles::collect);
    connect(&m_process, &QProcess::readyReadStandardError, this, &Profiles::collect);
    connect(&m_process, &QProcess::finished, this, &Profiles::completed);
    connect(&m_process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError err) {
        if (err == QProcess::FailedToStart) {
            m_timeout.stop();
            m_op = Op::None;
            m_temp.reset();
            fail(tr("Không thể mở trình quản lý profile."));
        }
    });
    reload();
}

Profiles::~Profiles() {
    m_timeout.stop();
    disconnect(&m_process, nullptr, this, nullptr);
    if (m_process.state() != QProcess::NotRunning) {
        m_process.kill(); // only the owned, non-session profile helper process
        m_process.waitForFinished(1000);
    }
}

QString Profiles::issue(const QJsonObject &o) {
    const QSet<QString> fields{"version", "binary", "record_dir", "fps", "bitrate", "codec", "audio_only", "session_options"};
    for (const auto &k : o.keys()) {
        if (!fields.contains(k)) return tr("Profile có trường không được hỗ trợ.");
    }
    const auto raw = o.value("session_options");
    if (!raw.isUndefined() && !raw.isObject()) return tr("Tùy chọn phiên phải là một đối tượng JSON.");
    const auto options = raw.toObject();
    for (auto it = options.begin(); it != options.end(); ++it) {
        if (!sessionKeys.contains(it.key()) || !it.value().isBool())
            return tr("Tùy chọn phiên không được hỗ trợ hoặc không phải giá trị bật/tắt.");
        if (options.value("no_control").toBool() && deviceOptions.contains(it.key()) && it.value().toBool())
            return tr("Chế độ chỉ xem không cho phép điều khiển màn hình, nguồn hoặc điểm chạm.");
    }
    if (!integer(o.value("version"), 1, 1)
        || !integer(o.value("fps"), 1, 240)
        || !integer(o.value("bitrate"), 100000, 200000000)
        || !QStringList{"h264", "h265", "av1"}.contains(o.value("codec").toString())
        || !o.value("audio_only").isBool()) {
        return tr("Profile v1: FPS 1–240, bitrate 100000–200000000 bit/s, codec AVC/HEVC/AV1.");
    }
    if (!executable(o.value("binary").toString())
        || !localAbsolute(o.value("record_dir").toString())
        || !QFileInfo(o.value("record_dir").toString()).isDir()) {
        return tr("Cần đường dẫn tuyệt đối tới scrcpy và thư mục ghi hiện có.");
    }
    return {};
}
bool Profiles::valid() const { return issue(m_doc).isEmpty(); }

QStringList Profiles::presetNames() const {
    if (m_catalog.isEmpty()) return builtins;
    QStringList labels;
    for (const auto &p : m_catalog) labels.append(QFileInfo(p).completeBaseName());
    return labels;
}
void Profiles::setCatalog(const QStringList &paths) {
    m_catalog.clear();
    for (const auto &p : paths) {
        if (localAbsolute(p) && !m_catalog.contains(p)) m_catalog.append(p);
    }
    emit changed();
}
void Profiles::setDeletionScope(QString directory, std::function<bool(const QString &)> profileInUse) {
    directory = QDir::fromNativeSeparators(directory);
    m_managedDir = plainDirectory(directory) ? directory : QString();
    m_profileInUse = std::move(profileInUse);
    emit changed();
}
bool Profiles::managedFile(const QString &path) const {
    if (m_managedDir.isEmpty() || !m_profileInUse || !m_catalog.contains(path)
        || !localAbsolute(path) || !samePath(QDir::cleanPath(path), path)
        || !plainDirectory(m_managedDir)) return false;
    const QFileInfo info(path);
    if (!samePath(info.absolutePath(), m_managedDir) || !savedFilename(info.fileName())) return false;
    return safeRegularFile(path, false);
}
QVariantList Profiles::savedProfiles() const {
    QVariantList result;
    for (const auto &path : m_catalog) {
        if (!managedFile(path)) continue;
        result.append(QVariantMap{{"name", QFileInfo(path).completeBaseName()}, {"path", path}});
    }
    return result;
}
QString Profiles::deletionBlockReason(const QString &path) const {
    if (busy()) return tr("Đang xử lý profile khác, vui lòng đợi.");
    if (!managedFile(path)) return tr("Chỉ có thể xóa profile đã lưu trong thư mục của ứng dụng, không xóa mẫu có sẵn hoặc tệp bên ngoài.");
    if (samePath(path, m_profilePath) || samePath(QFileInfo(path).canonicalFilePath(), QFileInfo(m_profilePath).canonicalFilePath()))
        return tr("Hãy chọn mẫu thiết lập khác trước khi xóa profile đang chọn.");
    if (m_profileInUse(path))
        return tr("Profile đang được bộ quản lý phiên sử dụng. Hãy dừng phiên, chọn mẫu khác và mở lại ứng dụng trước khi xóa.");
    return {};
}
bool Profiles::deleteSavedProfile(const QString &path) {
    const auto reason = deletionBlockReason(path);
    if (!reason.isEmpty()) { fail(reason); return false; }
#ifdef Q_OS_WIN
    // Only snapshot process names at actual confirmation, never from a QML
    // binding reevaluated on every published session/metrics update.
    if (anotherDashboardOpen()) {
        fail(tr("Đóng các cửa sổ scrcpy Studio khác trước khi xóa để không làm ảnh hưởng đến phiên của chúng."));
        return false;
    }
#endif
    // Synchronous, revalidated on confirmation; no manager command or change
    // to the currently selected/edited profile, recordings or device settings.
    if (!safeRegularFile(path, true)) {
        fail(tr("Không thể xóa profile đã chọn. Tệp có thể đã thay đổi hoặc đang được chương trình khác sử dụng."));
        return false;
    }
    m_catalog.removeAll(path);
    m_error.clear();
    emit changed();
    return true;
}
QByteArray Profiles::read(const QString &path, QString *error) {
    QFile file(path);
    if (!localAbsolute(path) || !QFileInfo(path).isFile() || !file.open(QIODevice::ReadOnly)) {
        *error = tr("Không thể đọc profile tại đường dẫn đã chọn.");
        return {};
    }
    QByteArray bytes = file.read(MaxBytes + 1);
    if (bytes.isEmpty() || bytes.size() > MaxBytes || file.error() != QFileDevice::NoError) {
        *error = tr("Profile rỗng, lỗi đọc hoặc quá 32 KiB.");
        return {};
    }
    return bytes;
}
QJsonObject Profiles::parse(const QByteArray &bytes, QString *error) {
    QJsonParseError parseError;
    const auto parsed = QJsonDocument::fromJson(bytes, &parseError);
    if (parseError.error != QJsonParseError::NoError || !parsed.isObject()) {
        *error = tr("Profile JSON không hợp lệ.");
        return {};
    }
    auto obj = parsed.object();
    // Rust export/save has already verified the exact bytes; defaults still
    // matter for valid existing v1 profiles created before the GUI.
    if (!obj.contains("fps")) obj.insert("fps", 60);
    if (!obj.contains("bitrate")) obj.insert("bitrate", 8000000);
    if (!obj.contains("codec")) obj.insert("codec", "h264");
    if (!obj.contains("audio_only")) obj.insert("audio_only", false);
    *error = issue(obj);
    return obj;
}
bool Profiles::write(const QString &path, const QByteArray &bytes) {
    QFile file(path);
    return file.open(QIODevice::WriteOnly | QIODevice::NewOnly)
        && file.write(bytes) == bytes.size() && file.flush();
}
void Profiles::fail(QString message) {
    m_error = std::move(message);
    m_exportJson.clear();
    emit changed();
}
bool Profiles::prepare() {
    if (busy()) return false;
    if (!executable(m_managerPath)) {
        fail(tr("Đường dẫn tuyệt đối tới scrcpy-session không hợp lệ."));
        return false;
    }
    m_temp = std::make_unique<QTemporaryDir>();
    if (!m_temp->isValid()) {
        m_temp.reset();
        fail(tr("Không thể tạo vùng tạm kiểm tra profile."));
        return false;
    }
    return true;
}
void Profiles::stage(const QString &path, Op op) {
    if (busy()) return;
    QString error;
    const auto bytes = read(path, &error);
    if (!error.isEmpty()) { fail(error); return; }
    if (!prepare()) return;

    // Validate the exact selected bytes with the Rust parser (including
    // duplicate keys, noninteger JSON, unknown fields and path constraints).
    // The operation cannot launch the profile's binary.
    const auto source = m_temp->filePath("source.json");
    m_normalized = m_temp->filePath("validated.json");
    if (!write(source, bytes)) {
        m_temp.reset();
        fail(tr("Không thể ghi hồ sơ kiểm tra tạm."));
        return;
    }
    m_target = path;
    run(op, {"save-profile", source, m_normalized});
}
void Profiles::reload() {
    stage(m_profilePath, Op::Select);
}
void Profiles::applyPreset(int index) {
    if (busy()) return;
    if (!m_catalog.isEmpty()) {
        if (index >= 0 && index < m_catalog.size()) stage(m_catalog[index], Op::Select);
        else fail(tr("Mẫu profile không tồn tại."));
        return;
    }
    if (index < 0 || index >= builtins.size()) { fail(tr("Mẫu profile không tồn tại.")); return; }
    setDraft(binary(), recordDir(), index == 1 ? 120 : 60,
             index == 1 || index == 2 ? 12000000 : 8000000,
             index == 2 ? "h265" : "h264", index == 3);
}
void Profiles::setDraft(QString bin, QString record, int fpsValue, int rate,
                        QString codecValue, bool audio) {
    if (busy()) return;
    const auto session = m_doc.value("session_options");
    m_doc = {{"version", 1}, {"binary", bin}, {"record_dir", record}, {"fps", fpsValue},
             {"bitrate", rate}, {"codec", codecValue}, {"audio_only", audio}};
    if (session.isObject()) m_doc.insert("session_options", session);
    m_error = issue(m_doc);
    m_exportJson.clear();
    emit changed();
}
void Profiles::setSessionOption(QString key, bool enabled) {
    if (busy() || !sessionKeys.contains(key)) return;
    auto options = m_doc.value("session_options").toObject();
    if (enabled) options.insert(key, true); else options.remove(key);
    if (options.isEmpty()) m_doc.remove("session_options");
    else m_doc.insert("session_options", options);
    m_error = issue(m_doc);
    m_exportJson.clear();
    emit changed();
}
void Profiles::loadFrom(QString path) {
    stage(path, Op::Import);
}
void Profiles::save() {
    if (busy() || !dirty()) return;
    if (!valid()) { fail(issue(m_doc)); return; }
    if (!prepare()) return;
    const auto source = m_temp->filePath("draft.json");
    if (!write(source, QJsonDocument(m_doc).toJson())) {
        m_temp.reset();
        fail(tr("Không thể tạo profile tạm."));
        return;
    }
    // Never rewrite an existing path; old running or retrying managers see
    // their pinned immutable file. The new file becomes the selection only
    // after the authoritative engine reports success.
    m_target = QDir(m_saveDir).filePath("profile-" + QUuid::createUuid().toString(QUuid::WithoutBraces) + ".json");
    if (QFileInfo::exists(m_target)) {
        m_temp.reset();
        fail(tr("Tên file profile mới đã tồn tại, hãy thử lại."));
        return;
    }
    run(Op::Save, {"save-profile", source, m_target});
}
void Profiles::exportArgs(QString serial, bool recording) {
    if (busy()) return;
    if (recording && !audioOnly() && sessionOptions().value("presentation").toBool()) {
        fail(tr("Không thể ghi hình gốc cùng chế độ trình chiếu. Tắt ghi hoặc chọn profile khác."));
        return;
    }
    if (!valid() || dirty() || serial.isEmpty() || serial.size() > 1024) {
        fail(tr("Chọn thiết bị và lưu profile hợp lệ trước khi xuất argv."));
        return;
    }
    for (const auto c : serial) if (c.isSpace() || c == QChar(0)) {
        fail(tr("Serial không hợp lệ."));
        return;
    }
    if (!prepare()) return;
    m_exportRecording = recording;
    run(Op::Export, {"export-args", m_profilePath, serial});
}
void Profiles::run(Op op, QStringList args) {
    m_op = op;
    m_stdout.clear();
    m_stderr.clear();
    m_failure.clear();
    m_error.clear();
    m_exportJson.clear();
    m_process.setProgram(m_managerPath);
    m_process.setArguments(args);
    m_process.setProcessChannelMode(QProcess::SeparateChannels);
    m_timeout.start();
    m_process.start(QIODevice::ReadOnly);
    emit changed();
}
void Profiles::collect() {
    m_stdout += m_process.readAllStandardOutput();
    m_stderr += m_process.readAllStandardError();
    if (m_stdout.size() > MaxBytes || m_stderr.size() > MaxBytes) {
        m_failure = tr("Phản hồi profile quá lớn.");
        m_process.kill();
    }
}
void Profiles::completed(int code, QProcess::ExitStatus status) {
    m_timeout.stop();
    collect();
    const auto op = m_op;
    m_op = Op::None;
    if (op == Op::None) return;
    if (!m_failure.isEmpty() || code != 0 || status != QProcess::NormalExit) {
        const auto message = !m_failure.isEmpty() ? m_failure
                            : tr("Trình quản lý từ chối profile: %1").arg(QString::fromUtf8(m_stderr).trimmed().left(512));
        m_temp.reset();
        fail(message);
        return;
    }

    if (op == Op::Export) {
        QJsonParseError error;
        auto result = QJsonDocument::fromJson(m_stdout, &error);
        auto obj = result.object();
        if (error.error != QJsonParseError::NoError || obj.value("binary").toString() != binary()
            || !obj.value("args").isArray()) {
            m_temp.reset(); fail(tr("Phản hồi argv không khớp profile đang chọn.")); return;
        }
        auto args = obj.value("args").toArray();
        for (auto v : args) {
            if (!v.isString()) { m_temp.reset(); fail(tr("Phản hồi argv không hợp lệ.")); return; }
        }
        if (m_exportRecording) {
            args.append("--record");
            args.append(QDir(recordDir()).filePath("scrcpy-take-<NEW_UNIQUE_DIR>/capture.mkv"));
            obj.insert("args", args);
            obj.insert("recording_placeholder", true);
        }
        m_exportJson = QString::fromUtf8(QJsonDocument(obj).toJson());
    } else {
        QString error;
        const auto bytes = read(op == Op::Save ? m_target : m_normalized, &error);
        if (!error.isEmpty()) { m_temp.reset(); fail(error); return; }
        auto doc = parse(bytes, &error);
        if (!error.isEmpty()) { m_temp.reset(); fail(error); return; }
        m_doc = doc;
        if (op == Op::Import) {
            m_imported = true;
        } else {
            m_saved = doc;
            m_profilePath = m_target;
            m_loaded = true;
            m_imported = false;
            if (op == Op::Save && !m_catalog.contains(m_profilePath))
                m_catalog.append(m_profilePath);
        }
    }
    m_temp.reset();
    m_error.clear();
    emit changed();
}
