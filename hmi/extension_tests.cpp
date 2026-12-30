#include "station.h"
#include <QtTest>
#include <QTcpServer>
#include <QProcess>
#include <QTemporaryDir>

class Extensions : public QObject {
    Q_OBJECT
    QTemporaryDir dir;
    void settings(int port) {
        auto cfg=defaults();
        cfg["simulator"]=QJsonObject{{"host","127.0.0.1"},{"port",port}};
        QFile file(dir.filePath("settings.json"));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(QJsonDocument(cfg).toJson());
    }
    void launch(QProcess &sim,bool locked=false) {
        QStringList args={"-m","simulator","--port","0","--length-mm","500"};
        if (locked) args<<"--locked";
        sim.start("python3",args);
        QVERIFY(sim.waitForReadyRead(5000));
        int port=sim.readLine().trimmed().split(':').last().toInt();
        QVERIFY(port>0);
        settings(port);
    }
    QJsonObject status{{"v",1},{"type","status"},{"source","simulator"},
        {"state","unconfigured"},{"estop",false},{"fault",QJsonValue::Null},
        {"homed",false},{"activeTool",QJsonValue::Null},{"loadId",QJsonValue::Null},
        {"activeId",QJsonValue::Null},{"configuredRevision",QJsonValue::Null},
        {"recoveryRequired",false}};
    static void push(QTcpSocket *peer,QJsonObject frame) {
        peer->write(QJsonDocument(frame).toJson(QJsonDocument::Compact)+'\n');
    }
private slots:
    void transfer_data() {
        QTest::addColumn<bool>("locked");
        QTest::newRow("approved")<<false;
        QTest::newRow("locked")<<true;
    }
    void transfer() {
        QFETCH(bool,locked);
        QProcess sim;
        launch(sim,locked);
        QFile wire("simulator/tests/schema2.ndjson");
        QVERIFY(wire.open(QIODevice::ReadOnly));
        QJsonArray records;
        while (!wire.atEnd()) records.append(QJsonDocument::fromJson(wire.readLine()).object());
        QFile draft(dir.filePath("synthetic.jsonc"));
        QVERIFY(draft.open(QIODevice::WriteOnly));
        draft.write(QJsonDocument(records).toJson());
        draft.close();
        MachineDraft machine(draft.fileName());
        QVERIFY2(!machine.savedRecords().isEmpty(),qPrintable(machine.property("notice").toString()));
        Station st(dir.path(),&machine);
        st.setPage(5);
        QTRY_VERIFY(st.view()["canTransfer"].toBool());
        st.command("transfer");
        QTRY_VERIFY(!st.view()["transfer"].toBool());
        QVERIFY2(st.view()["physicalRevision"].toInt()>0,qPrintable(st.view()["message"].toString()));
        QCOMPARE(st.view()["commissioned"].toBool(),!locked);
        QCOMPARE(st.view()["canStart"].toBool(),!locked);
        QVERIFY(!st.view()["initialized"].toBool());
        st.command("start");
        if (locked) QVERIFY(!st.view()["busy"].toBool());
        else {
            QTRY_VERIFY(st.view()["idle"].toBool() && st.view()["initialized"].toBool());
            QCOMPARE(st.view()["jogLimits"].toMap()["x"].toDouble(),10.);
        }
        st.setPage(0);
        QVERIFY(!st.view()["ready"].toBool());
        sim.terminate();sim.waitForFinished();
    }
    void physicalLock() {
        QTcpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost));
        MachineDraft machine(LPM_MACHINE_DRAFT);
        Station st(dir.path(),&machine,QHostAddress::LocalHost,server.serverPort());
        QTRY_VERIFY(server.hasPendingConnections());
        auto peer=server.nextPendingConnection();
        auto frame=status;
        frame["source"]="clearcore";
        frame["beamBlocked"]=QJsonArray{false,false,false};
        push(peer,frame);
        QTRY_VERIFY(peer->canReadLine());
        auto query=QJsonDocument::fromJson(peer->readLine()).object();
        QCOMPARE(query["cmd"].toString(),"configStatus");
        push(peer,{{"v",1},{"id",query["id"]},{"result","complete"},{"commissioned",false},
                   {"features",QJsonObject{{"continuousX",true},{"expectedLoadLength",true}}},
                   {"physicalRevision",QJsonValue::Null},{"revision",QJsonValue::Null}});
        QTRY_VERIFY(st.view()["canTransfer"].toBool());
        st.setPage(5); st.command("transfer");
        QVERIFY(st.view()["message"].toString().startsWith("Fill "));
        frame["recovering"]=true;frame["state"]="paused";push(peer,frame);
        QTRY_VERIFY(st.view()["recovering"].toBool());
        st.command("start");st.command("resume");
        st.setPage(2);st.command("jogStart",{{"axis","x"},{"velocityMmPerSec",1}});
        QTest::qWait(100);
        QCOMPARE(peer->bytesAvailable(),0);
    }
    void localStartupJog_data() {
        QTest::addColumn<int>("xLimit");
        QTest::newRow("YZ only") << 0;
        QTest::newRow("XYZ at 25 mm/s") << 25;
    }
    void localStartupJog() {
        QFETCH(int,xLimit);
        QTcpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost));
        MachineDraft machine(LPM_MACHINE_DRAFT);
        Station st(dir.path(),&machine,QHostAddress::LocalHost,server.serverPort());
        auto frame=status;
        frame["source"]="clearcore";
        frame["state"]="needsStartup";
        frame["configuredRevision"]=1;
        frame["beamBlocked"]=QJsonArray{false,false,false};
        const auto get=[&](QString key){return st.view().value(key);};
        QTRY_VERIFY(server.hasPendingConnections());
        auto peer=server.nextPendingConnection();
        auto read=[&]{return QJsonDocument::fromJson(peer->readLine()).object();};
        auto config=[&](bool enabled){
            push(peer,{{"v",1},{"id",read()["id"]},{"result","complete"},{"commissioned",false},
                {"physicalRevision",QJsonValue::Null},{"revision",1},
                {"features",QJsonObject{{"localStartupJog",enabled},{"localSpindleTest",enabled && xLimit>0}}},
                {"localJogLimitsMmPerSec",QJsonObject{{"x",xLimit},{"y",25},{"z",25}}}});
        };
        push(peer,frame);
        QTRY_VERIFY(peer->canReadLine());
        config(true);
        QTRY_VERIFY(get("localStartupJog").toBool() && get("canStart").toBool());
        QVERIFY(!get("controls").toBool() && !get("canJog").toBool() && !get("canTransfer").toBool());
        st.setPage(2);
        st.command("jogStart",{{"axis","y"},{"velocityMmPerSec",5}});
        st.command("start");
        QTRY_VERIFY(peer->canReadLine());
        auto startup=read();
        QCOMPARE(startup["cmd"].toString(),"startup");
        push(peer,{{"v",1},{"id",startup["id"]},{"result","accepted"}});
        frame["state"]="startup";
        frame["activeId"]=startup["id"];
        push(peer,frame);
        QTRY_VERIFY(get("busy").toBool());
        QVERIFY(!get("canJog").toBool() && !get("canStart").toBool());
        frame["state"]="idle";
        frame["activeId"]=QJsonValue::Null;
        frame["homed"]=true;
        push(peer,{{"v",1},{"id",startup["id"]},{"result","complete"}});
        push(peer,frame);
        QTRY_VERIFY(get("canJog").toBool());
        const auto limits=get("jogLimits").toMap();
        QCOMPARE(limits["x"].toInt(),xLimit);
        QCOMPARE(limits["y"].toInt(),25);
        QCOMPARE(limits["z"].toInt(),25);
        for (QString cmd:{"move","eject","drill","loadAndMeasure","testJog","indicator","touchLoad"})
            st.command(cmd,{{"axis","y"},{"velocityMmPerSec",5},{"positionMm",1},{"rpm",0}});
        if (!xLimit) st.command("spindle",{{"tool",1},{"rpm",9000},{"direction","cw"}});
        st.setPage(5);
        st.command("transfer");
        st.setPage(2);
        st.command("jogStart",{{"axis","x"},{"velocityMmPerSec",xLimit+0.1}});
        st.command("jogStart",{{"axis","y"},{"velocityMmPerSec",25.1}});
        QTest::qWait(100);
        QCOMPARE(peer->bytesAvailable(),0);
        const QStringList axes=xLimit>0 ? QStringList{"x","y","z"} : QStringList{"y","z"};
        for (const auto &axis:axes) {
            st.command("jogStart",{{"axis",axis},{"velocityMmPerSec",-25}});
            QTRY_VERIFY(peer->canReadLine());
            auto jog=read();
            QCOMPARE(jog["cmd"].toString(),"jogStart");
            QCOMPARE(jog["axis"].toString(),axis);
            QCOMPARE(jog["velocityMmPerSec"].toInt(),-25);
            push(peer,{{"v",1},{"id",jog["id"]},{"result","complete"}});
            if (axis=="y") {
                QTRY_VERIFY(peer->canReadLine());
                jog=read();
                QCOMPARE(jog["cmd"].toString(),"jogStart");
                QCOMPARE(jog["axis"].toString(),axis);
                push(peer,{{"v",1},{"id",jog["id"]},{"result","complete"}});
            }
            frame["state"]="jogStart";
            push(peer,frame);
            QTRY_COMPARE(get("s").toMap()["state"].toString(),"jogStart");
            st.stopJog();
            QTRY_VERIFY(peer->canReadLine());
            auto stop=read();
            QCOMPARE(stop["cmd"].toString(),"jogStop");
            QVERIFY(!get("canJog").toBool());
            push(peer,{{"v",1},{"id",stop["id"]},{"result","complete"}});
            QTRY_VERIFY(get("canJog").toBool());
            QVERIFY(!get("idle").toBool()); // Other controls still use actual status.
        }
        if (xLimit>0) {
            frame["state"]="idle";
            push(peer,frame);
            QTRY_VERIFY(get("idle").toBool());
            const QVariantMap start{{"tool",1},{"rpm",9000},{"direction","ccw"}};
            st.command("spindle",start);
            QTRY_VERIFY(peer->canReadLine());
            auto request=read();
            QCOMPARE(request["cmd"].toString(),"spindle");
            QCOMPARE(request["rpm"].toInt(),9000);
            frame["activeTool"]=1;
            frame["direction"]="ccw";
            push(peer,{{"v",1},{"id",request["id"]},{"result","complete"}});
            push(peer,frame);
            QTRY_VERIFY(get("canRetuneSpindle").toBool());
            st.command("spindleSpeed",{{"tool",2},{"rpm",8000}});
            st.command("spindleSpeed",{{"tool",1},{"rpm",0}});
            QTest::qWait(50);
            QCOMPARE(peer->bytesAvailable(),0);
            st.command("spindleSpeed",{{"tool",1},{"rpm",8000}});
            QTRY_VERIFY(peer->canReadLine());
            request=read();
            QCOMPARE(request["cmd"].toString(),"spindle");
            QCOMPARE(request["tool"].toInt(),1);
            QCOMPARE(request["direction"].toString(),"ccw");
            QCOMPARE(request["rpm"].toInt(),8000);
            push(peer,{{"v",1},{"id",request["id"]},{"result","complete"}});
            push(peer,frame);
            QTRY_VERIFY(get("canRetuneSpindle").toBool());
            st.command("spindle",{{"tool",1},{"rpm",0}});
            QTRY_VERIFY(peer->canReadLine());
            request=read();
            QCOMPARE(request["rpm"].toInt(),0);
            frame["activeTool"]=QJsonValue::Null;
            push(peer,{{"v",1},{"id",request["id"]},{"result","complete"}});
            push(peer,frame);
            QTRY_VERIFY(get("canJog").toBool());
            st.command("spindleSpeed",{{"tool",1},{"rpm",8000}});
            QTest::qWait(50);
            QCOMPARE(peer->bytesAvailable(),0);

            st.command("spindle",start);
            QTRY_VERIFY(peer->canReadLine());
            request=read();
            push(peer,{{"v",1},{"id",request["id"]},{"result","rejected"},{"reason","SPINDLE_ACTIVE"}});
            QTRY_VERIFY(get("spindleMessage").toString().contains("coast delay"));
            QTest::qWait(100);
            QCOMPARE(peer->bytesAvailable(),0); // A new press is required.
            st.command("spindle",start);
            QTRY_VERIFY(peer->canReadLine());
            request=read();
            QCOMPARE(request["tool"].toInt(),1);
            QCOMPARE(request["rpm"].toInt(),9000);
            push(peer,{{"v",1},{"id",request["id"]},{"result","complete"}});
            frame["activeTool"]=1;
            push(peer,frame);
            QTRY_COMPARE(get("s").toMap()["activeTool"].toInt(),1);
            QVERIFY(get("spindleMessage").toString().isEmpty());
            frame["activeTool"]=QJsonValue::Null;
        }
        peer->disconnectFromHost();
        QTRY_VERIFY(!get("online").toBool());
        QVERIFY(!get("localStartupJog").toBool() && !get("canJog").toBool() && !get("canStart").toBool());
        QTRY_VERIFY(server.hasPendingConnections());
        peer=server.nextPendingConnection();
        frame["state"]="idle";
        push(peer,frame);
        QTRY_VERIFY(peer->canReadLine());
        QVERIFY(!get("localStartupJog").toBool() && !get("canJog").toBool());
        config(false);
        QTRY_VERIFY(get("configKnown").toBool());
        QVERIFY(!get("localStartupJog").toBool() && !get("canJog").toBool() && !get("canStart").toBool());
    }
    void retry() {
        QTcpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost));
        settings(server.serverPort());
        Station st(dir.path());
        QTRY_VERIFY(server.hasPendingConnections());
        auto peer=server.nextPendingConnection();
        auto frame=status;
        auto respond=[&](QString cmd,QString result,QJsonObject fields={}) {
            QTRY_VERIFY(peer->canReadLine());
            auto request=QJsonDocument::fromJson(peer->readLine()).object();
            QCOMPARE(request["cmd"].toString(),cmd);
            fields["v"]=1;fields["id"]=request["id"];fields["result"]=result;push(peer,fields);
        };
        push(peer,frame);
        QTRY_VERIFY(st.view()["canStart"].toBool());
        st.command("start");
        respond("configure","complete",{{"revision",1}});
        respond("startup","complete");
        frame["state"]="idle";frame["configuredRevision"]=1;frame["homed"]=true;
        push(peer,frame);
        QTRY_VERIFY(st.view()["ready"].toBool());
        st.scan("LPM1,2,Test,B,frame,TT,B,LH,2000,45,45;");
        respond("loadAndMeasure","accepted");
        frame["activeId"]=3;frame["state"]="paused";frame["phase"]="awaitStock";
        push(peer,frame);
        QTRY_VERIFY(st.view()["resume"].toBool());
        QVERIFY(st.view()["message"].toString().contains("restart feed wheels"));
        for(int i=0;i<6;++i) {push(peer,frame);QTest::qWait(900);}
        QVERIFY(st.view()["retry"].toBool());
        QCOMPARE(peer->bytesAvailable(),0);
        st.command("resume");respond("resume","rejected",{{"reason","CAUSE_ACTIVE"}});
        QTRY_VERIFY(st.view()["resume"].toBool());
        st.command("resume");respond("resume","complete");
        frame["state"]="loadAndMeasure";push(peer,frame);
        QTRY_VERIFY(!st.view()["retry"].toBool());
        frame["state"]="paused";push(peer,frame);
        QTRY_VERIFY(st.view()["retry"].toBool());
        st.command("cancel");
        push(peer,{{"v",1},{"id",3},{"result","cancelled"},{"reason","CANCEL"}});
        respond("cancel","complete");
        frame["state"]="idle";frame["activeId"]=QJsonValue::Null;push(peer,frame);
        QTRY_VERIFY(st.view()["ready"].toBool());
        st.scan("LPM1,2,Test,B,frame,TT,B,LH,2000,45,45;");
        respond("loadAndMeasure","accepted");
        for (int i=0;i<7 && peer->state()==QTcpSocket::ConnectedState;++i) {
            push(peer,frame);QTest::qWait(850);
        }
        QCOMPARE(peer->state(),QAbstractSocket::UnconnectedState);
    }
    void cancelDuringFeed() {
        QProcess sim;launch(sim);
        MachineDraft machine(LPM_MACHINE_DRAFT);
        Station st(dir.path(),&machine);
        QTRY_VERIFY(st.view()["canStart"].toBool());
        st.command("start");
        QTRY_VERIFY(st.view()["ready"].toBool());
        st.scan("LPM1,2,Test,B,frame,TT,B,LH,500,45,45;");
        QTRY_COMPARE(st.view()["s"].toMap()["phase"].toString(),"feed");
        st.command("cancel");
        QVERIFY(st.view()["cancelling"].toBool());
        QTRY_COMPARE(st.view()["stage"].toString(),"Eject required");
        QCOMPARE(st.view()["step"].toInt(),1);
        QVERIFY(!st.view()["resume"].toBool());
        QVERIFY(st.view()["loaded"].toBool());
        st.command("eject");
        QTRY_COMPARE(st.view()["stage"].toString(),"Ejected");
        sim.terminate();sim.waitForFinished();
    }
    void manual() {
        QProcess sim;launch(sim);
        MachineDraft machine(LPM_MACHINE_DRAFT);
        Station st(dir.path(),&machine);
        st.setPage(2);
        QTRY_VERIFY(st.view()["canStart"].toBool());
        st.command("start");
        QTRY_VERIFY(st.view()["initialized"].toBool() && st.view()["idle"].toBool());
        st.command("indicator",{{"pulse","yellow"},{"onMs",5000},{"offMs",250},{"count",2}});
        auto state=[&]{return st.view()["s"].toMap();};
        QTRY_VERIFY(state()["indicator"].toMap()["yellow"].toBool());
        st.command("indicator",{{"stopPulse","yellow"}});
        QTRY_VERIFY(!state()["indicator"].toMap()["yellow"].toBool());
        st.command("spindle",{{"tool",1},{"direction","cw"},{"rpm",9000}});
        QTRY_VERIFY(st.view()["testJog"].toBool());
        QTest::qWait(300);
        QVariantMap jog{{"axis","x"},{"velocityMmPerSec",1}};
        st.command("jogStart",jog);
        QVERIFY(!st.view()["busy"].toBool());
        st.command("testJog",jog);
        QTest::qWait(750);
        QVERIFY(st.view()["busy"].toBool());
        st.stopJog();
        QTRY_VERIFY(st.view()["idle"].toBool() && !state()["activeTool"].toInt());
        st.command("touchLoad",{{"tool",1},{"profile","sash"},{"diameter",4},{"faceY",0},
            {"leading",true},{"positive",true},{"mount",true},{"correction",2},{"speed",1},
            {"tolerance",.01},{"confirmed",true}});
        auto touch=[&]{return st.view()["touch"].toMap();};
        QTRY_VERIFY(st.view()["idle"].toBool() && st.view()["loaded"].toBool());
        QVERIFY(touch()["active"].toBool());
        const auto leading=state()["lineal"].toMap()["leadingXmm"];
        QVERIFY(leading.isValid() && !leading.isNull());
        st.command("spindle",{{"tool",1},{"direction","cw"},{"rpm",9000}});
        QVERIFY(!st.view()["busy"].toBool());
        int count=0;
        for (QString axis:{"x","y","z"}) {
            for (double d:{-.1,.1,-.1}) {
                st.command("touchStep",{{"axis",axis},{"deltaMm",d}});
                QVERIFY(st.view()["busy"].toBool());
                QTRY_VERIFY(st.view()["idle"].toBool());
                if (d>0) {QVERIFY(!touch()["canCapture"].toBool());continue;}
                st.command("touchCapture");
                ++count;
                QTRY_COMPARE(touch()["contacts"].toList().size(),count);
            }
        }
        auto result=touch()["proposal"].toMap();
        // Both touches are 0.1 mm back from the measured start. Add tool radius.
        QCOMPARE(result["offsetXmm"].toDouble(),leading.toDouble() - 0.1 + 2.0);
        QCOMPARE(result["offsetYmm"].toDouble(),-2.1);
        QCOMPARE(result["toolLengthOffsetMm"].toDouble(),-7.1);
        st.command("touchSave");
        QVERIFY(!QDir(dir.path()).entryList({"touch-*.json"}).isEmpty());
        st.command("touchEject");
        QTRY_VERIFY(!st.view()["loaded"].toBool());
        sim.terminate();sim.waitForFinished();
    }
};
QTEST_GUILESS_MAIN(Extensions)
#include "extension_tests.moc"
