#pragma once

#include <QObject>
#include <QJsonObject>
#include <QVariantMap>
#include <QProcess>
#include <QStringList>
#include <QTemporaryDir>
#include <QTimer>
#include <functional>
#include <memory>

class Profiles final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString binary READ binary NOTIFY changed)
    Q_PROPERTY(QString recordDir READ recordDir NOTIFY changed)
    Q_PROPERTY(QString profilePath READ profilePath NOTIFY changed)
    Q_PROPERTY(int fps READ fps NOTIFY changed)
    Q_PROPERTY(int bitrate READ bitrate NOTIFY changed)
    Q_PROPERTY(QString codec READ codec NOTIFY changed)
    Q_PROPERTY(bool audioOnly READ audioOnly NOTIFY changed)
    Q_PROPERTY(QVariantMap sessionOptions READ sessionOptions NOTIFY changed)
    Q_PROPERTY(bool valid READ valid NOTIFY changed)
    Q_PROPERTY(bool dirty READ dirty NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    Q_PROPERTY(QString exportJson READ exportJson NOTIFY changed)
    Q_PROPERTY(QStringList presetNames READ presetNames NOTIFY changed)
    Q_PROPERTY(QVariantList savedProfiles READ savedProfiles NOTIFY changed)
public:
    explicit Profiles(QString managerPath, QString initialProfilePath,
                      QObject *parent = nullptr);
    ~Profiles() override;

    QString binary() const { return m_doc.value("binary").toString(); }
    QString recordDir() const { return m_doc.value("record_dir").toString(); }
    QString profilePath() const { return m_profilePath; }
    int fps() const { return m_doc.value("fps").toInt(60); }
    int bitrate() const { return m_doc.value("bitrate").toInt(8000000); }
    QString codec() const { return m_doc.value("codec").toString("h264"); }
    bool audioOnly() const { return m_doc.value("audio_only").toBool(false); }
    QVariantMap sessionOptions() const { return m_doc.value("session_options").toObject().toVariantMap(); }
    bool valid() const;
    bool dirty() const { return !m_loaded || m_imported || m_doc != m_saved; }
    bool busy() const { return m_op != Op::None; }
    QString error() const { return m_error; }
    QString exportJson() const { return m_exportJson; }
    QStringList presetNames() const;
    QVariantList savedProfiles() const;

    void setCatalog(const QStringList &paths);
    // Only an explicitly managed directory is deletable; --profile imports
    // outside the application's normal data directory are never eligible.
    void setDeletionScope(QString directory, std::function<bool(const QString &)> profileInUse);
    Q_INVOKABLE QString deletionBlockReason(const QString &path) const;
    Q_INVOKABLE bool deleteSavedProfile(const QString &path);
    Q_INVOKABLE void applyPreset(int index);
    Q_INVOKABLE void setDraft(QString binary, QString recordDir, int fps, int bitrate,
                              QString codec, bool audioOnly);
    Q_INVOKABLE void setSessionOption(QString key, bool enabled);
    Q_INVOKABLE void loadFrom(QString path);
    Q_INVOKABLE void save();
    Q_INVOKABLE void exportArgs(QString serial, bool recording = false);
    Q_INVOKABLE void reload();

signals:
    void changed();

private:
    enum class Op { None, Select, Import, Save, Export };
    static constexpr int MaxBytes = 32768;
    QString m_managerPath;
    QString m_profilePath;
    QString m_saveDir;
    QString m_managedDir;
    std::function<bool(const QString &)> m_profileInUse;
    QStringList m_catalog;
    QJsonObject m_doc, m_saved;
    bool m_loaded = false;
    bool m_imported = false;
    QString m_error, m_exportJson, m_target, m_normalized;
    bool m_exportRecording = false;
    Op m_op = Op::None;
    QProcess m_process;
    QTimer m_timeout;
    std::unique_ptr<QTemporaryDir> m_temp;
    QByteArray m_stdout, m_stderr;
    QString m_failure;

    static QString issue(const QJsonObject &obj);
    bool managedFile(const QString &path) const;
    static QByteArray read(const QString &path, QString *error);
    static QJsonObject parse(const QByteArray &bytes, QString *error);
    static bool write(const QString &path, const QByteArray &bytes);
    bool prepare();
    void stage(const QString &path, Op op);
    void run(Op op, QStringList args);
    void collect();
    void completed(int code, QProcess::ExitStatus status);
    void fail(QString message);
};
