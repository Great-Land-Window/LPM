#include "machine_draft.h"
#include "station.h"
#include "lineal_preview.h"
#include <QtTest>
#include <QTcpServer>
#include <QTemporaryDir>
#include <QProcess>
#ifdef Q_OS_UNIX
#include <fcntl.h>
#include <stdlib.h>
#include <unistd.h>
#endif

class Tests : public QObject {
    Q_OBJECT
    const QByteArray label="LPM1,0007,Smith,E,sash,TT,L,RH,1274.2,45,0;";
    static void writeSettings(QString dir, int port) {
        auto config=defaults();
        config["simulator"]=QJsonObject{{"host","127.0.0.1"},{"port",port}};
        QFile file(dir+"/settings.json");
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(QJsonDocument(config).toJson());
    }
private slots:
    void motionPreview() {
        auto status=QJsonDocument::fromJson(R"({
          "fault":null,"state":"drill","axes":{"x":{"state":"moving"}},
          "lineal":{"leadingXmm":800},"linealMotion":{"velocityMmPerSec":-1000,"targetLeadingXmm":250}
        })").object();
        auto t=previewTravel(status,{},100);
        QCOMPARE(t["fromMm"].toDouble(),700.);
        QCOMPARE(t["toMm"].toDouble(),250.);
        QCOMPARE(t["durationMs"].toInt(),450);
        QCOMPARE(previewTravel(status,{},800)["fromMm"].toDouble(),250.);
        QJsonObject sample{{"lineal",QJsonObject{{"leadingXmm",350}}}};
        QCOMPARE(previewTravel(status,sample,50)["fromMm"].toDouble(),300.);
        status["linealMotion"]=QJsonObject{{"velocityMmPerSec",1000}};
        QCOMPARE(previewTravel(status,{},2000)["fromMm"].toDouble(),1950.);
        status["state"]="paused";
        QCOMPARE(previewTravel(status,{},400)["fromMm"].toDouble(),800.);
        status["state"]="drill";
        status.remove("linealMotion");
        QCOMPARE(previewTravel(status,{},200)["durationMs"].toInt(),0);
        status["estop"]=true;
        QVERIFY(previewTravel(status,{},0).isEmpty());
        status["estop"]=false;
        status.remove("lineal");
        QVERIFY(previewTravel(status,{},0).isEmpty());
    }
    void sampleSash() {
        Stick job;
        QVERIFY(parseLabel(label,defaults(),job).isEmpty());
        job.sample=true;
        job.measured=2000;
        auto result=testCalculation({"ABC",4,job});
        QCOMPARE(result.holes.size(),6);
        QList<QJsonObject> steps;
        QVERIFY(drillList(job,result,steps).isEmpty());
        QCOMPARE(steps.size(),7);
        for (int i=0;i<6;++i) {
            QCOMPARE(steps[i]["xMm"].toDouble(),250.+330*i);
            QCOMPARE(steps[i]["tool"].toInt(),1);
        }
        QCOMPARE(steps.last()["tool"].toInt(),3);
        QCOMPARE(steps.last()["xMm"].toDouble(),1900.);
    }
    void labels() {
        Stick job;
        QVERIFY(parseLabel(label,defaults(),job).isEmpty());
        QCOMPARE(job.id,"0007");
        QVERIFY(!job.loadParameters().contains("expectedLengthMm"));
        QCOMPARE(job.loadParameters(true)["expectedLengthMm"].toDouble(),job.nominal);
        QCOMPARE(job.loadParameters()["leadingAngleDeg"].toInt(),0);
        QCOMPARE(job.loadParameters()["trailingAngleDeg"].toInt(),45);
        job.enteringEnd=1;
        QCOMPARE(job.loadParameters()["leadingAngleDeg"].toInt(),-45);
        QVERIFY(!parseLabel(label+"3,nan,1;",defaults(),job).isEmpty());
        QVERIFY(!parseLabel(label.chopped(1),defaults(),job).isEmpty());
        QVERIFY(parseLabel(label+"4,122,30;",defaults(),job).isEmpty());
        job.measured=1273.8;
        auto result=testCalculation({"ABC",4,job});
        QList<QJsonObject> steps;
        QVERIFY(drillList(job,result,steps).isEmpty());
        QCOMPARE(steps.size(),4);
        QCOMPARE(steps[1]["xMm"].toDouble(),1173.8);
        QCOMPARE(steps[1]["expectedLengthMm"].toDouble(),1274.2);
        QCOMPARE(steps.last()["tool"].toInt(),3);
        result.holes.append({3,1274,20});
        QVERIFY(!drillList(job,result,steps).isEmpty());
        QVERIFY(steps.isEmpty());
    }
    void draftRoundTrip() {
        QTemporaryDir dir;
        auto path=dir.filePath("draft.jsonc");
        QVERIFY(QFile::copy(LPM_MACHINE_DRAFT,path));
        auto read=[&] {
            QFile f(path);
            if (!f.open(QIODevice::ReadOnly)) return QByteArray();
            return f.readAll();
        };
        auto original=read();
        MachineDraft machine(path);
        auto sections=machine.property("sections").toList();
        QVERIFY2(sections.size()>=24,qPrintable(machine.property("notice").toString()));
        QCOMPARE(sections[0].toMap()["title"].toString(),"General");
        int polarity=-1;
        for (const auto &section:sections) {
            for (const auto &row:section.toMap()["rows"].toList()) {
                auto f=row.toMap();
                if (f["key"]=="alarmActiveHigh") polarity=f["index"].toInt();
            }
        }
        QVERIFY(polarity>=0);
        QVERIFY(!machine.setValue(polarity,"1"));
        QVERIFY(machine.setValue(polarity,"false"));
        QVERIFY(machine.setValue(polarity,"null"));
        QCOMPARE(machine.edits(),0);
        QVERIFY(!machine.setValue(0,"-1"));
        QVERIFY(!machine.setValue(1,"2.5"));
        QVERIFY(machine.setValue(0,"0.25"));
        QVERIFY(machine.setValue(2,"45200"));
        QVERIFY(machine.save());
        QByteArray expected=original;
        expected.replace(R"("lengthToleranceMm": 1,)",R"("lengthToleranceMm": 0.25,)");
        expected.replace(R"("motionTimeoutMs": 60000,)",R"("motionTimeoutMs": 45200,)");
        QCOMPARE(read(),expected);
        QVERIFY(machine.setValue(0,"1"));
        QVERIFY(machine.setValue(2,"60000"));
        QVERIFY(machine.save());
        QCOMPARE(read(),original);
        QVERIFY(machine.setValue(0,"2"));
        QFile external(path);
        QVERIFY(external.open(QIODevice::Append));
        external.write("// External edit");
        external.close();
        QVERIFY(!machine.save());
        QCOMPARE(read(),original+"// External edit");
        QVERIFY(machine.reload());
        QCOMPARE(machine.edits(),0);
        QVERIFY(external.open(QIODevice::WriteOnly));
        external.write("[{]");
        external.close();
        QVERIFY(!machine.reload());
        QVERIFY(!machine.save());
        QCOMPARE(read(),QByteArray("[{]"));
    }
    void settings() {
        QTemporaryDir dir;
        writeSettings(dir.path(),59421);
        Station station(dir.path());
        auto c=station.config();
        c["lengthToleranceMm"]=-1;
        QVERIFY(!station.save(c));
        QVERIFY(station.reload());
        QCOMPARE(station.config()["lengthToleranceMm"].toDouble(),1.);
        c["lengthToleranceMm"]=0.5;
        QVERIFY(station.save(c));
        Station reopened(dir.path());
        QCOMPARE(reopened.config()["lengthToleranceMm"].toDouble(),0.5);
    }
    void fragmentedAndStale() {
        QTcpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost,0));
        QTemporaryDir dir;
        writeSettings(dir.path(),server.serverPort());
        Station station(dir.path());
        QTRY_VERIFY(server.hasPendingConnections());
        auto client=server.nextPendingConnection();
        QByteArray status=R"({"v":1,"type":"status","source":"simulator","state":"idle","estop":false,"fault":null,"homed":true,"recoveryRequired":false,"activeTool":null,"loadId":null,"configuredRevision":2})";
        client->write(status.left(16));
        QTest::qWait(80);
        QVERIFY(!station.view()["online"].toBool());
        client->write(status.mid(16)+"\n");
        QTRY_VERIFY(station.view()["online"].toBool());
        QVERIFY(!station.view()["ready"].toBool());
        QCOMPARE(client->bytesAvailable(),0);
        QTRY_VERIFY(!station.view()["online"].toBool());
        QTRY_VERIFY(server.hasPendingConnections());
        client=server.nextPendingConnection();
        client->write(status.replace("simulator","clearcore")+"\n");
        QTRY_COMPARE(client->state(),QAbstractSocket::UnconnectedState);
        QCOMPARE(client->bytesAvailable(),0);
    }
    void recovery() {
        QTcpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost,0));
        QTemporaryDir dir;
        writeSettings(dir.path(),server.serverPort());
        Station station(dir.path());
        QTRY_VERIFY(server.hasPendingConnections());
        auto peer=server.nextPendingConnection();
        QJsonObject status{{"v",1},{"type","status"},{"source","simulator"},
            {"state","unconfigured"},{"estop",false},{"fault",QJsonValue::Null},
            {"homed",false},{"activeTool",QJsonValue::Null},{"loadId",QJsonValue::Null},
            {"activeId",QJsonValue::Null},{"configuredRevision",QJsonValue::Null},
            {"recoveryRequired",false}};
        auto push=[&](QJsonObject obj) {
            peer->write(QJsonDocument(obj).toJson(QJsonDocument::Compact)+'\n');
        };
        auto complete=[&](QString cmd,QJsonObject fields={}) {
            QTRY_VERIFY(peer->canReadLine());
            auto request=QJsonDocument::fromJson(peer->readLine()).object();
            QCOMPARE(request["cmd"].toString(),cmd);
            fields["v"]=1; fields["id"]=request["id"]; fields["result"]="complete";
            push(fields);
        };
        push(status);
        QTRY_VERIFY(station.view()["canStart"].toBool());
        station.command("start");
        complete("configure",{{"revision",1}});
        complete("startup");
        status["homed"]=true; status["state"]="idle"; status["configuredRevision"]=1;
        push(status);
        QTRY_VERIFY(station.view()["ready"].toBool());
        station.scan(label);
        complete("loadAndMeasure",{{"loadId",17},{"measuredLengthMm",1275.2}});
        QTRY_VERIFY(peer->canReadLine());
        QCOMPARE(QJsonDocument::fromJson(peer->readLine()).object()["cmd"].toString(),"drill");
        peer->disconnectFromHost();
        QTRY_VERIFY(server.hasPendingConnections());
        peer=server.nextPendingConnection();
        status["state"]="paused"; status["loadId"]=17;
        status["lineal"]=QJsonObject{{"measuredLengthMm",1275.2}};
        push(status);
        QTRY_VERIFY(station.view()["resume"].toBool());
        QCOMPARE(peer->bytesAvailable(),0);
        station.command("resume");
        complete("resume");
        QTRY_VERIFY(peer->canReadLine());
        QCOMPARE(QJsonDocument::fromJson(peer->readLine()).object()["cmd"].toString(),"drill");
        status["state"]="fault"; status["fault"]="ESTOP"; status["estop"]=true;
        status["recoveryRequired"]=true; status["loadId"]=QJsonValue::Null;
        push({{"id",2},{"v",1},{"result","failed"},{"reason","ESTOP"}});
        push(status);
        QTRY_VERIFY(station.view()["s"].toMap()["estop"].toBool());
        QVERIFY(!station.view()["running"].toBool());
        station.command("acknowledge");
        QVERIFY(!peer->bytesAvailable());
        status["estop"]=false; push(status);
        QTRY_VERIFY(!station.view()["s"].toMap()["estop"].toBool());
        station.command("acknowledge"); complete("acknowledge");
        QTRY_VERIFY(!station.view()["busy"].toBool());
        QVERIFY(!station.view()["ready"].toBool());
        QCOMPARE(peer->bytesAvailable(),0);
    }
    void simulator() {
        // The simulator accepts paired sash mitres. labels() covers mixed ends.
        const QByteArray scanLabel="LPM1,0007,Smith,E,sash,TT,L,RH,1274.2,45,45;";
        QProcess python;
        python.setProcessChannelMode(QProcess::MergedChannels);
        python.start("python3",{"-m","simulator","--port","0","--length-mm","1273.8"});
        QVERIFY(python.waitForReadyRead(5000));
        QByteArray line=python.readLine();
        int port=line.trimmed().split(':').last().toInt();
        QVERIFY2(port>0,line.constData());
        QTemporaryDir dir;
        writeSettings(dir.path(),port);
#ifdef Q_OS_UNIX
        QFile master;
        int fd=posix_openpt(O_RDWR|O_NOCTTY);
        QVERIFY(fd>=0 && grantpt(fd)==0 && unlockpt(fd)==0);
        QVERIFY(master.open(fd,QIODevice::ReadWrite|QIODevice::Unbuffered,QFileDevice::AutoCloseHandle));
        auto cfg=defaults();
        cfg["scanner"]=QJsonObject{{"device",QString::fromLocal8Bit(ptsname(fd))},{"baud",9600},{"terminator","CRLF"}};
        cfg["simulator"]=QJsonObject{{"host","127.0.0.1"},{"port",port}};
        QFile settings(dir.filePath("settings.json"));
        QVERIFY(settings.open(QIODevice::WriteOnly));
        settings.write(QJsonDocument(cfg).toJson());
        settings.close();
#endif
        Station station(dir.path());
        auto get=[&](QString k){return station.view().value(k);};
        QTRY_VERIFY(get("canStart").toBool());
        station.command("start");
        QTRY_VERIFY(get("ready").toBool());
        station.setPage(2);
        station.serialData(scanLabel+"\r\n");
        QVERIFY(!get("running").toBool());
        station.command("jogStart",{{"axis","x"},{"velocityMmPerSec",10}});
        QTest::qWait(750);
        station.setActive(false);
        station.setActive(true);
        QTRY_VERIFY(!get("busy").toBool());
        station.command("getPosition");
        QTRY_VERIFY(get("pos").toMap().contains("commandedMm"));
        QVERIFY(get("pos").toMap()["commandedMm"].toMap()["x"].toDouble()>5);
        station.setPage(0);
        QTRY_VERIFY(get("ready").toBool());
#ifdef Q_OS_UNIX
        QCOMPARE(get("reader").toString(),"USB serial");
        QCOMPARE(master.write(scanLabel.left(10)),10);
        QTest::qWait(60);
        QVERIFY(!get("running").toBool());
        QByteArray rest=scanLabel.mid(10)+"\r\n"+scanLabel+"\r\n";
        QCOMPARE(master.write(rest),rest.size());
        QTRY_VERIFY(get("running").toBool());
#else
        station.serialData(scanLabel.left(10));
        QVERIFY(!get("running").toBool());
        station.serialData(scanLabel.mid(10)+"\r\n"+scanLabel+"\r\n");
#endif
        QVERIFY(get("canPause").toBool());
        station.command("pause");
        QTRY_VERIFY(get("resume").toBool());
        QVERIFY(!get("canPause").toBool());
        QCOMPARE(get("step").toInt(),0);
        station.command("resume");
        QTRY_COMPARE(get("stage").toString(),"Drilling");
        station.command("pause");
        QTRY_VERIFY_WITH_TIMEOUT(get("resume").toBool(),7000);
        QCOMPARE(get("step").toInt(),1);
        station.command("resume");
        QTRY_COMPARE_WITH_TIMEOUT(get("stage").toString(),"Finished",10000);
        QCOMPARE(get("step").toInt(),2);
        QTRY_VERIFY(get("ready").toBool());
        station.setPage(1);
        station.scan("LPM1,2,Reject,B,frame,TT,B,LH,1280,45,45;");
        QTRY_COMPARE(get("stage").toString(),"Miscut");
        QCOMPARE(get("count").toInt(),0);
        QTRY_VERIFY(get("loaded").toBool());
        station.command("eject");
        QVERIFY(get("canPause").toBool());
        station.command("pause");
        QTRY_VERIFY(get("resume").toBool());
        station.command("resume");
        QTRY_COMPARE(get("stage").toString(),"Ejected");
        QFile file(dir.path()+"/history.jsonl");
        QVERIFY(file.open(QIODevice::ReadOnly));
        auto history=file.readAll();
        QCOMPARE(history.count("measured-pass"),1);
        QCOMPARE(history.count("measured-reject"),1);
        QCOMPARE(history.count("finished"),1);
        python.terminate();
        python.waitForFinished();
    }
};
QTEST_GUILESS_MAIN(Tests)
#include "tests.moc"
