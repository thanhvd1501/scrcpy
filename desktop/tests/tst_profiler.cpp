#include "profiler.h"
#include <QtTest>
#include <QJsonArray>
#include <QFile>
#include <QTemporaryDir>

namespace {
QJsonObject sample(qint64 generation,qint64 seq,qint64 elapsed,double fps=0,qint64 age=0) {
    return {{"generation",generation},{"seq",seq},{"elapsed_ms",elapsed},{"metrics",QJsonArray{
      QJsonObject{{"key","fps"},{"unit","fps"},{"status","ok"},{"value",fps},{"age_ms",age}},
      QJsonObject{{"key","fps_requested"},{"unit","fps"},{"status","ok"},{"value",60},{"age_ms",QJsonValue()}},
      QJsonObject{{"key","pc_cpu"},{"unit","%"},{"status","ok"},{"value",0},{"age_ms",0}},
      QJsonObject{{"key","pc_ram"},{"unit","MiB"},{"status","waiting"},{"value",QJsonValue()}},
      QJsonObject{{"key","android_cpu"},{"unit","%"},{"status","ok"},{"value",15},{"age_ms",9500}},
      QJsonObject{{"key","android_ram"},{"unit","MiB"},{"status","ok"},{"value",1024.5},{"age_ms",250}},
      QJsonObject{{"key","android_battery_temp"},{"unit",QString::fromUtf8("°C")},{"status","ok"},{"value",38.5},{"age_ms",1000}}
    }}};
}
QVariantMap metric(const QVariantList &metrics,const QString &key) {
    for (const auto &v:metrics) if (v.toMap().value("key")==key) return v.toMap();
    return {};
}
}
class ProfilerTest:public QObject {
    Q_OBJECT
private slots:
    void validityAndGeneration() {
        ProfilerModel model; model.setSerial("private serial");
        QVERIFY(!model.ingest("private serial","sid",1,sample(1,1,1000)));
        model.setEnabled(true);
        QVERIFY(model.ingest("private serial","sid",1,sample(1,1,1000)));
        QCOMPARE(metric(model.latest(),"fps").value("value").toDouble(),0.);
        QVERIFY(metric(model.latest(),"fps").value("value").isValid());
        QVERIFY(!metric(model.latest(),"pc_ram").value("value").isValid());
        QCOMPARE(metric(model.latest(),"android_cpu").value("status").toString(),QString("stale"));
        QCOMPARE(metric(model.latest(),"android_battery_temp").value("value").toDouble(),38.5);
        QVERIFY(!model.ingest("private serial","sid",1,sample(1,1,1000)));
        QVERIFY(!model.ingest("private serial","sid",1,sample(1,2,1000)));
        QVERIFY(!model.ingest("private serial","sid",1,sample(0,9,9000)));
        QVERIFY(!model.ingest("private serial","other",1,sample(1,2,2000)));
        QVERIFY(model.ingest("private serial","sid",1,sample(1,2,5000)));
        QCOMPARE(model.sampleCount(),3); // explicit gap row
        const auto rows=model.rows();
        QCOMPARE(metric(rows.at(1).toMap().value("metrics").toList(),"fps").value("status").toString(),QString("stale"));
        QCOMPARE(rows.at(1).toMap().value("elapsed_ms").toLongLong(),2000);
        model.sessionState("private serial","sid",2,true);
        QCOMPARE(model.sampleCount(),0);
        QVERIFY(!model.ingest("private serial","sid",1,sample(1,100,10000)));
        QVERIFY(model.ingest("private serial","sid",2,sample(2,1,250,5)));
        QVERIFY(!model.ingest("private serial","sid",1,sample(1,3,8000)));
        QCOMPARE(model.sampleCount(),1);
        model.sessionState("private serial","sid",2,false);
        QCOMPARE(metric(model.latest(),"fps").value("status").toString(),QString("inactive"));
        QVERIFY(!model.ingest("private serial","sid",2,sample(2,2,500)));
        model.sessionState("private serial","new sid",-1,false);
        QCOMPARE(model.sampleCount(),0);
    }
    void ringRangePauseExport() {
        ProfilerModel model; model.setSerial("private serial"); model.setEnabled(true);
        for(int i=0;i<=900;++i) QVERIFY(model.ingest("private serial","sid",123,sample(123,i,i*1000,i%61)));
        QCOMPARE(model.sampleCount(),900);
        model.setRangeSeconds(900);
        QCOMPARE(model.rows().size(),900);
        QCOMPARE(model.rows().first().toMap().value("elapsed_ms").toLongLong(),1000);
        model.setRangeSeconds(30);
        QVERIFY(model.rows().size()>=30 && model.rows().size()<=31);
        model.setPaused(true);
        const auto frozen=model.rows();
        const auto frozenEdge=model.nowElapsedMs();
        QVERIFY(model.ingest("private serial","sid",123,sample(123,901,901000,12.25)));
        QCOMPARE(model.rows(),frozen);
        QCOMPARE(model.nowElapsedMs(),frozenEdge);
        model.setRangeSeconds(60);
        QVERIFY(model.rows().size()>frozen.size()); // pause can still change displayed range
        QTemporaryDir tmp; QVERIFY(tmp.isValid());
        const auto csv=tmp.filePath("perf.csv");
        QVERIFY(model.exportWindow(csv));
        QFile file(csv); QVERIFY(file.open(QIODevice::ReadOnly));
        auto bytes=file.readAll(); file.close();
        QVERIFY(bytes.startsWith("session_alias,generation,elapsed_ms,metric,value,unit,status\r\n"));
        QVERIFY(bytes.contains(",fps,"));
        QVERIFY(bytes.contains(",pc_ram,,MiB,waiting"));
        QVERIFY(!bytes.contains("private serial"));
        QVERIFY(!bytes.contains(tmp.path().toUtf8()));
        QCOMPARE(bytes.count('\n'),1+7*model.rows().size());
        QVERIFY(!model.exportWindow(csv)); // existing file must never be overwritten
        QVERIFY(!model.exportWindow(tmp.filePath("does-not-exist/oops.csv")));
        QVERIFY(file.open(QIODevice::ReadOnly)); QCOMPARE(file.readAll(),bytes); file.close();
        model.setPaused(false);
        QCOMPARE(metric(model.latest(),"fps").value("value").toDouble(),12.25);
        model.setEnabled(false);
        QVERIFY(!model.ingest("private serial","sid",123,sample(123,902,902000)));
    }
    void privacyAndBackground() {
        ProfilerModel model; model.setSerial("primary"); model.setEnabled(true);
        QVERIFY(!model.ingest("other","sid",1,sample(1,1,1000)));
        model.setMonitorBackground(true);
        QVERIFY(model.ingest("primary","sid",1,sample(1,1,1000)));
        for (int i=0;i<ProfilerModel::MaxTracked*2;++i)
            QVERIFY(model.ingest(QString::number(i),"sid",1,sample(1,1,1000)));
        QCOMPARE(model.sampleCount(),1);
        auto payload=sample(1,2,2000);
        auto all=payload.value("metrics").toArray();
        all.append(QJsonObject{{"key","private serial"},{"value",1},{"unit","secret path"},{"status","ok"},{"age_ms",0}});
        all.append(QJsonObject{{"key","fps"},{"value",9},{"unit","fps"},{"status","C:/private/profile.json"},{"age_ms",0}});
        payload["metrics"]=all;
        QVERIFY(model.ingest("primary","sid",1,payload));
        QCOMPARE(metric(model.latest(),"fps").value("status").toString(),QString("unavailable"));
        QVERIFY(!metric(model.latest(),"fps").value("value").isValid());
        QVERIFY(metric(model.latest(),"private serial").isEmpty());
    }
};
QTEST_GUILESS_MAIN(ProfilerTest)
#include "tst_profiler.moc"
