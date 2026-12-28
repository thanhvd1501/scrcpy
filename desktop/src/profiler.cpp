#include "profiler.h"

#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QTemporaryFile>
#include <QSet>
#include <QUrl>
#include <algorithm>
#include <cmath>

namespace {
const QString Keys[] = {"fps","fps_requested","pc_cpu","pc_ram","android_cpu","android_ram","android_battery_temp"};
const QString Units[] = {"fps","fps","%","MiB","%","MiB",QString::fromUtf8("°C")};
constexpr qint64 Freshness[] = {3000,3000,3000,3000,9000,9000,15000};
const QSet<QString> Statuses = {
    "ok","waiting","inactive","stale","unavailable","offline","unsupported_audio_only",
    "unsupported","timeout","permission_denied","invalid_data","missing","missing_field",
    "first_sample","counter_reset","zero_elapsed","process_exited","process_reused",
    "io_error","parse_error","not_available","backoff","disabled","invalid_unit",
    "pid_reused","denied","warmup","wrong_units","process_gone","not_supported","cancelled","invalid_counter","invalid_elapsed","access_denied","output_limit","invalid_format","wrong_unit","identity_changed"
};
qint64 integer(const QJsonValue &v) { const auto n=v.toInteger(-1); return n>=0 && n<=9007199254740991LL?n:-1; }
bool validNumber(int index,double value) {
    if (!std::isfinite(value)) return false;
    if (index==6) return value>=-100 && value<=200;
    if (index==2 || index==4) return value>=0 && value<=100;
    if (index<=1) return value>=0 && value<=1000;
    return value>=0 && value<=1000000000;
}
QByteArray csvNumber(const QVariant &v) {
    return v.isValid() && !v.isNull() ? QByteArray::number(v.toDouble(),'g',17) : QByteArray();
}
}

ProfilerModel::ProfilerModel(QObject *parent) : QObject(parent) {
    m_clock.start();
    m_timer.setInterval(1000);
    connect(&m_timer,&QTimer::timeout,this,[this] {
        if (selected() && !m_paused) emit dataChanged();
    });
}

void ProfilerModel::changed() { if (!m_paused) emit dataChanged(); }
void ProfilerModel::clearPause() {
    m_frozenRows.clear(); m_frozenLatest.clear(); m_frozenCount=0; m_frozenEdge=0;
    if (m_paused) { m_paused=false; emit pausedChanged(); }
}
void ProfilerModel::setEnabled(bool v) {
    if (v==m_enabled) return;
    m_enabled=v;
    if (v) m_timer.start(); else m_timer.stop();
    emit enabledChanged(); changed();
}
void ProfilerModel::setMonitorBackground(bool v) {
    if (v==m_background) return;
    m_background=v; emit monitorBackgroundChanged();
}
void ProfilerModel::setSerial(const QString &v) {
    if (v==m_serial) return;
    m_serial=v;
    if (auto it=m_histories.find(v);it!=m_histories.end()) it->used=m_clock.elapsed();
    clearPause(); emit serialChanged(); emit dataChanged();
}
void ProfilerModel::setAvailable(bool v) {
    if (v==m_available) return;
    m_available=v; emit availableChanged();
}
void ProfilerModel::setPaused(bool v) {
    if (v==m_paused) return;
    if (v) {
        m_frozenEdge=nowElapsedMs();
        m_frozenLatest=latest();
        m_frozenCount=sampleCount();
        auto oldRange=m_range;
        m_range=900;
        m_frozenRows=rows();
        m_range=oldRange;
        m_paused=true;
    } else clearPause();
    if (v) emit pausedChanged();
    emit dataChanged();
}
void ProfilerModel::setRangeSeconds(int v) {
    if (v!=30 && v!=60 && v!=120 && v!=300 && v!=900) return;
    if (v==m_range) return;
    m_range=v; emit rangeSecondsChanged(); emit dataChanged();
}
bool ProfilerModel::wants(const QString &serial) const {
    return m_enabled && !serial.isEmpty() && (serial==m_serial || m_background);
}

const ProfilerModel::History *ProfilerModel::selected() const {
    auto it=m_histories.constFind(m_serial);
    return it==m_histories.cend()?nullptr:&it.value();
}
void ProfilerModel::sessionState(const QString &serial,const QString &id,qint64 generation,bool streaming) {
    auto it=m_histories.find(serial);
    if (it==m_histories.end()) return;
    auto &h=it.value();
    if (h.id!=id || (generation>=0 && generation>h.generation)) {
        // Retain the new identity/generation watermark even while there are no samples,
        // so delayed points cannot repopulate the chart after reconnect.
        h=History{};
        h.id=id; h.generation=generation; h.streaming=streaming; h.used=m_clock.elapsed();
        if (serial==m_serial) { clearPause(); emit dataChanged(); }
    } else if (generation==h.generation && h.streaming!=streaming) {
        h.streaming=streaming;
        if (serial==m_serial) changed();
    }
}

ProfilerModel::Sample ProfilerModel::gap(qint64 generation,qint64 time) const {
    Sample sample;
    sample.generation=generation; sample.elapsed=time;
    for(auto &metric:sample.metrics) metric.status=QStringLiteral("stale");
    return sample;
}
void ProfilerModel::append(History &h,Sample sample) {
    while (h.points.size()>=MaxSamples) h.points.pop_front();
    h.points.push_back(std::move(sample));
}

bool ProfilerModel::ingest(const QString &serial,const QString &id,qint64 generation,const QJsonObject &snapshot) {
    if (!wants(serial) || id.isEmpty() || generation<0 || integer(snapshot.value("generation"))!=generation) return false;
    const auto seq=integer(snapshot.value("seq")), elapsed=integer(snapshot.value("elapsed_ms"));
    if (seq<0 || elapsed<0 || !snapshot.value("metrics").isArray()) return false;
    auto it=m_histories.find(serial);
    if (it!=m_histories.end()) {
        const auto &old=it.value();
        // A logical id change must be explicitly observed by sessionState before accepting.
        if (old.id!=id || generation<old.generation) return false;
        if (generation>old.generation) {
            m_histories.erase(it);
            if (serial==m_serial) clearPause();
        } else if (!old.streaming || seq<=old.lastSeq || elapsed<=old.lastElapsed) return false;
    }
    if (!m_histories.contains(serial)) {
        if (m_histories.size()>=MaxTracked) {
            auto oldest=m_histories.end();
            for (auto i=m_histories.begin();i!=m_histories.end();++i) {
                if (i.key()==m_serial) continue;
                if (oldest==m_histories.end() || i->used<oldest->used) oldest=i;
            }
            if (oldest==m_histories.end()) return false;
            m_histories.erase(oldest);
        }
        History h; h.id=id; h.generation=generation;
        m_histories.insert(serial,std::move(h));
    }
    auto &h=m_histories[serial];
    Sample sample; sample.generation=generation; sample.seq=seq; sample.elapsed=elapsed;
    std::array<bool,7> seen{};
    for (const auto &v:snapshot.value("metrics").toArray()) {
        const auto obj=v.toObject();
        const auto key=obj.value("key").toString();
        int i=0; for (;i<7 && Keys[i]!=key;++i) {}
        if (i==7) continue; // unknown future keys cannot appear in CSV
        auto &metric=sample.metrics[size_t(i)];
        if (seen[size_t(i)]) { metric=Metric{}; continue; }
        seen[size_t(i)]=true;
        auto status=obj.value("status").toString();
        if (!Statuses.contains(status)) status="unavailable";
        auto age=integer(obj.value("age_ms"));
        metric.age=age; metric.status=status;
        const auto value=obj.value("value");
        if (obj.value("unit").toString()!=Units[i]) { metric.status="invalid_unit"; continue; }
        if (status!="ok") continue;
        if (!value.isDouble() || !validNumber(i,value.toDouble()) || (age<0 && i!=1)) {
            metric.status="unavailable"; continue;
        }
        if (i!=1 && age>Freshness[i]) { metric.status="stale"; continue; }
        metric.value=value.toDouble();
    }
    // Missing intervals get an explicit null row, not an interpolated connection.
    if (h.lastElapsed>=0 && elapsed-h.lastElapsed>3000)
        append(h,gap(generation,h.lastElapsed+1000));
    append(h,std::move(sample));
    h.lastSeq=seq; h.lastElapsed=elapsed; h.received=h.used=m_clock.elapsed(); h.streaming=true;
    if (serial==m_serial) changed();
    return true;
}

qint64 ProfilerModel::now(const History *h) const {
    if (!h || h->lastElapsed<0) return 0;
    return h->lastElapsed+(h->streaming && m_enabled? qMax<qint64>(0,m_clock.elapsed()-h->received):0);
}
qint64 ProfilerModel::nowElapsedMs() const { return m_paused?m_frozenEdge:now(selected()); }
int ProfilerModel::sampleCount() const {
    if (m_paused) return m_frozenCount;
    const auto *h=selected(); return h?int(h->points.size()):0;
}
QVariantList ProfilerModel::metricRows(const Sample &s,qint64 extraAge) const {
    QVariantList list;
    for (int i=0;i<7;++i) {
        auto metric=s.metrics[size_t(i)];
        if (metric.age>=0) metric.age+=extraAge;
        if (i!=1 && metric.status=="ok" && metric.age>Freshness[i]) {
            metric.status="stale"; metric.value={};
        }
        list.append(QVariantMap{{"key",Keys[i]},{"value",metric.value},{"unit",Units[i]},
                    {"age_ms",metric.age<0?QVariant():QVariant(metric.age)},{"status",metric.status}});
    }
    return list;
}
QVariantList ProfilerModel::windowRows(const History *h,qint64 edge) const {
    QVariantList result;
    if (!h) return result;
    const qint64 left=qMax<qint64>(0,edge-qint64(m_range)*1000);
    auto row=[this](const Sample &s) {
        return QVariantMap{{"generation",s.generation},{"elapsed_ms",s.elapsed},{"metrics",metricRows(s)}};
    };
    for (const auto &s:h->points) if (s.elapsed>=left && s.elapsed<=edge) result.append(row(s));
    if (h->streaming && m_enabled && h->lastElapsed>=0 && edge-h->lastElapsed>3000 && edge>=left) {
        if (result.size()>=MaxSamples) result.removeFirst();
        result.append(row(gap(h->generation,edge)));
    }
    return result;
}
QVariantList ProfilerModel::rows() const {
    if (!m_paused) return windowRows(selected(),nowElapsedMs());
    QVariantList result;
    const qint64 left=qMax<qint64>(0,m_frozenEdge-qint64(m_range)*1000);
    for (const auto &v:m_frozenRows) if (v.toMap().value("elapsed_ms").toLongLong()>=left) result.append(v);
    return result;
}
QVariantList ProfilerModel::latest() const {
    if (m_paused) return m_frozenLatest;
    const auto *h=selected();
    if (!h || h->points.empty()) return {};
    auto sample=h->points.back();
    if (!h->streaming) {
        for(auto &m:sample.metrics) { m.value={}; m.status="inactive"; }
    }
    return metricRows(sample,now(h)-sample.elapsed);
}
void ProfilerModel::setExportError(const QString &error) {
    if (m_exportError==error) return;
    m_exportError=error; emit exportErrorChanged();
}
bool ProfilerModel::exportWindow(const QString &path) {
    auto local=path;
    if (path.startsWith("file:",Qt::CaseInsensitive)) local=QUrl(path).toLocalFile();
    if (!QDir::isAbsolutePath(local) || !local.endsWith(".csv",Qt::CaseInsensitive)) {
        setExportError("invalid_csv_path"); return false;
    }
    const auto view=rows();
    if (view.isEmpty()) { setExportError("no_samples"); return false; }
    if (QFileInfo::exists(local)) { setExportError("csv_exists"); return false; }
    // The temporary is on the destination filesystem; QTemporaryFile::rename is
    // an atomic rename and, unlike QSaveFile::commit, refuses an existing target.
    QTemporaryFile file(QFileInfo(local).absolutePath()+"/.profiler-XXXXXX.tmp");
    if (!file.open()) { setExportError("csv_write_failed"); return false; }
    QByteArray data="session_alias,generation,elapsed_ms,metric,value,unit,status\r\n";
    for(const auto &v:view) {
        const auto row=v.toMap();
        const auto prefix=QByteArray("session-1,")+QByteArray::number(row.value("generation").toLongLong())+","
            +QByteArray::number(row.value("elapsed_ms").toLongLong())+",";
        for (const auto &m:row.value("metrics").toList()) {
            const auto metric=m.toMap();
            data+=prefix+metric.value("key").toString().toUtf8()+","+csvNumber(metric.value("value"))+","
                +metric.value("unit").toString().toUtf8()+","+metric.value("status").toString().toUtf8()+"\r\n";
        }
    }
    if (file.write(data)!=data.size() || !file.flush()) { setExportError("csv_write_failed"); return false; }
    file.close();
    if (!file.rename(local)) { setExportError("csv_write_failed"); return false; }
    file.setAutoRemove(false);
    setExportError({}); return true;
}
