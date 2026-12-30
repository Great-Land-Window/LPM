#include "station.h"
#include "job_validation.h"
#include "lineal_preview.h"
#include <QDir>
#include <QSerialPortInfo>
#include <QSaveFile>
#include <QJsonDocument>
#include <QJsonArray>
#include <QDateTime>
#include <QUuid>

static void tracePneumatics(const char *direction, const QJsonObject &message) {
    if (qEnvironmentVariableIntValue("LPM_TRACE_PNEUMATICS") == 1)
        qInfo().noquote() << "Pneumatics" << direction
                          << QJsonDocument(message).toJson(QJsonDocument::Compact);
}

Station::Station(QString directory, MachineDraft *draft, QHostAddress host, quint16 tcpPort)
    :machine(draft),address(host),port(tcpPort),dir(directory) {
    if (machine) connect(machine,&MachineDraft::changed,this,[this]{
        if (page==5) message=machine->property("notice").toString();
        if (physicalRevision && configKnown) {
            matchSavedImage();
            if (installed.isEmpty()) {
                initialized=false;
                message+=" • Startup locked until the saved configuration matches";
            }
        }
        emit changed();
    });
    QDir().mkpath(dir);
    socket.setReadBufferSize(32768);
    connect(&socket,&QTcpSocket::readyRead,this,&Station::receive);
    connect(&socket,&QTcpSocket::disconnected,this,[this]{ offline("Disconnected"); });
    connect(&socket,&QTcpSocket::connected,this,[this]{ nextId=0; age.start(); });
    connect(&reader,&QSerialPort::readyRead,this,[this]{serialData(reader.readAll());});
    connect(&reader,&QSerialPort::errorOccurred,this,[this](auto e){
        if(e==QSerialPort::ResourceError) {
            readerError=reader.errorString(); reader.close(); buffer.clear(); emit changed();
        }
    });
    scanTimer.setSingleShot(true);
    connect(&scanTimer,&QTimer::timeout,this,[this]{
        buffer.clear(); discard=true; notify("Incomplete scan • scan again");
    });
    calculationTimer.setSingleShot(true);
    connect(&calculationTimer,&QTimer::timeout,this,[this]{failCycle("Calculation timed out");});
    connect(&jogTimer,&QTimer::timeout,this,[this]{
        const bool localInvalid=features["localStartupJog"]==true &&
            (!localStartupJog() || recovering || !status["homed"].toBool() ||
             status["estop"].toBool() || !status["fault"].isNull() ||
             status["recoveryRequired"].toBool() || status["ejectRequired"].toBool() ||
             !status["loadId"].isNull() || !status["activeTool"].isNull() ||
             (status["state"]!="idle" && status["state"]!="jogStart"));
        if (!live() || page!=2 || !active || localInvalid) stopJog();
        else if (!pending.values().contains("jogStart")) send("jogStart",jog);
    });
    connect(&watchdog,&QTimer::timeout,this,[this]{
        if (socket.state()==QTcpSocket::UnconnectedState) connectServer();
        else if (age.isValid() && age.elapsed()>2500) offline("Stale connection");
        else {
            bool expired=false;
            for (const auto &deadline: deadlines) expired |= deadline.hasExpired();
            if (expired) offline("Command timed out");
            else if (airPageActive && live() && active && page==2 &&
                     status["pneumaticTest"].toArray().contains(true) && !busy() && !pending.values().contains("airRenew"))
                send("pneumaticTest",{{"output",0},{"on",true}});
        }
    });
    reload();
    watchdog.start(750);
}

Station::~Station() {
    // A socket destructor can emit disconnected after the session fields are gone.
    socket.disconnect(this);
    reader.disconnect(this);
    socket.abort();
}

void Station::notify(QString text) {message=text; emit changed();}
bool Station::live() const {
    return !status.isEmpty() && age.isValid() && age.elapsed()<=2500 && socket.state()==QTcpSocket::ConnectedState;
}
bool Station::busy() const {
    for (const auto &name:pending)
        if (name!="getPosition" && name!="indicator" && name!="airRenew") return true;
    return !jog.isEmpty();
}
bool Station::idle(bool allowStoppedJog) const {
    // A completed jogStop ends the jog before the next periodic status arrives.
    const bool idleState=status["state"]=="idle" ||
        (allowStoppedJog && jogStopConfirmed && status["state"]=="jogStart");
    return !status["pneumaticTest"].toArray().contains(true) && live() && !recovering && !status["ejectRequired"].toBool() && !hold && !busy() && idleState && status["homed"].toBool()
        && !status["estop"].toBool() && status["fault"].isNull() && !status["recoveryRequired"].toBool();
}
bool Station::ready() const {
    return !physical() && !physicalRevision && !touch.active() && active && page<=1 && idle() && initialized && error.isEmpty() && cycle.isEmpty()
        && status["loadId"].isNull() && status["activeTool"].isNull();
}
bool Station::editable() const {
    return !status["pneumaticTest"].toArray().contains(true) && !recovering && !touch.active() && transfer.isEmpty() && cycle.isEmpty() && !hold && !busy() && (!live() || (status["loadId"].isNull()
        && status["activeTool"].isNull() && status["activeId"].isNull()));
}

QVariantMap Station::view() const {
    auto data=live()?status:QJsonObject{};
    static const QStringList motion={"startup","loadAndMeasure","drill","eject","move","findEnd","jogStart","spindle"};
    bool moving=!jog.isEmpty() || data["state"]=="awaitSpindleStatus"
        || motion.contains(data["state"].toString()) || data["activeTool"].toInt()>0;
    for (const auto &name:pending) moving |= motion.contains(name);
    for (const auto &axis:data["axes"].toObject()) moving |= axis.toObject()["state"]=="moving";
    const bool verified=matched && load>0 && data["loadId"].toInt()==load && !steps.isEmpty();
    // A new request (including Eject from a held load) can precede its status.
    const bool canPause=live() && !recovering && !data["cancelPending"].toBool() && moving && !hold && !pending.values().contains("pause")
        && data["fault"].isNull() && !data["estop"].toBool();
    QVariantMap travel, vertical;
    if (!cycle.isEmpty() && !data.isEmpty() && data["loadId"].toInt()==load) {
        auto elapsed=positions.isEmpty()?age.elapsed():positionAge.elapsed();
        travel=previewTravel(data,positions,elapsed);
        vertical=previewZ(data,positions,elapsed);
    }
    QVariantList holes;
    for (const auto &hole : steps) holes.append(hole["xMm"].toDouble());
    const bool permitted=controls();
    const bool local=localStartupJog();
    return {{"physical",physical()},{"peer",physical()?address.toString():"Simulator"},
        {"retry",retry},{"recovering",recovering},{"cancelling",pending.values().contains("cancel") || data["cancelPending"].toBool()},{"machineMode",physical() || physicalRevision>0},
        {"physicalRevision",physicalRevision},{"configKnown",configKnown},{"commissioned",commissioned},
        {"canTransfer",canTransfer()},{"transfer",!transfer.isEmpty()},
        {"canRetuneSpindle",canRetuneSpindle()},{"spindleMessage",spindleMessage},{"localStartupJog",local},{"canJog",canJog()},{"jogLimits",jogLimits()},{"features",features.toVariantMap()},
        {"canTestAir",canTestAir()},{"testJog",canTestJog()},{"controls",permitted},{"touch",touch.view()},
        {"online",live()},{"s",data.toVariantMap()},{"pos",positions.toVariantMap()},
        {"message",message},{"error",error},{"reader",physical()?"Scanner disabled":reader.isOpen()?"USB serial":readerError.isEmpty()?"Sample scans":readerError},
        {"ready",ready()},{"idle",idle()},{"busy",busy()},{"editable",editable()},
        {"initialized",initialized},{"stage",stage},{"running",!cycle.isEmpty()},
        {"hold",hold},{"matched",matched},{"holes",holes},{"step",step},{"count",steps.size()},
        {"id",stick.id},{"name",stick.name},{"profile",stick.profile},{"end",stick.enteringEnd},
        {"travel",travel},{"vertical",vertical},{"cuts",stick.loadParameters().toVariantMap()},
        {"target",stick.nominal},{"actual",stick.measured},{"loaded",data["loadId"].toInt()>0},
        {"canPause",canPause},{"pausing",pending.values().contains("pause")},
        {"resume",live() && (permitted || local) && hold && !data["ejectRequired"].toBool() && !data["cancelPending"].toBool() && data["state"]=="paused"
            && !data["estop"].toBool() && data["fault"].isNull() && !data["recoveryRequired"].toBool()
            && (retry ? pending.size()==1 && pending.values().contains("loadAndMeasure")
                      : !busy()
            && !data["lengthRejected"].toBool() && (cycle.isEmpty() || verified))},
        {"canStart",live() && (permitted || (local &&
            (data["state"]=="idle" || data["state"]=="needsStartup"))) && editable() && !data["recoveryRequired"].toBool() && error.isEmpty() && data["fault"].isNull() && !data["estop"].toBool()}};
}

bool Station::save(QVariantMap values) {return apply(QJsonObject::fromVariantMap(values),true);}
bool Station::reload() {
    if (!editable()) return false;
    QFile file(path());
    if (!file.exists()) return apply(defaults(),true);
    if (!file.open(QIODevice::ReadOnly) || file.size()>65536) {
        error="Cannot read settings file"; emit changed(); return false;
    }
    return apply(QJsonDocument::fromJson(file.readAll()).object(),false);
}
bool Station::apply(QJsonObject data,bool write) {
    if (!editable()) return false;
    error=validateSettings(data);
    if (!error.isEmpty()) {emit changed(); return false;}
    if (write) {
        QSaveFile file(path());
        auto json=QJsonDocument(data).toJson();
        if (!file.open(QIODevice::WriteOnly) || file.write(json)!=json.size() || !file.commit()) {
            error="Cannot save settings"; emit changed(); return false;
        }
    }
    bool reconnect=settings["simulator"]!=data["simulator"];
    initialized=false; settings=data;
    if (reader.isOpen()) reader.close();
    buffer.clear(); discard=false; scanTimer.stop(); readerError.clear();
    auto cfg=settings["scanner"].toObject();
    if (!physical() && !cfg["device"].toString().isEmpty()) {
        reader.setPortName(cfg["device"].toString());
        reader.setBaudRate(cfg["baud"].toInt());
        reader.setReadBufferSize(4096);
        if (!reader.open(QIODevice::ReadOnly)) readerError=reader.errorString();
    }
    if (reconnect) socket.abort();
    connectServer();
    emit configured(); notify(physical()?"Checking ClearCore configuration":readerError.isEmpty() ? "Settings loaded • press Start simulator" : readerError);
    return true;
}

void Station::serialData(QByteArray data) {
    const auto term=settings["scanner"].toObject()["terminator"].toString();
    const QByteArray suffix=term=="CR"?"\r":term=="LF"?"\n":"\r\n";
    for (char c:data) {
        if (!ready()) discard=true;
        buffer+=c;
        if (buffer.endsWith(suffix)) {
            scanTimer.stop();
            auto line=buffer.chopped(suffix.size()); buffer.clear();
            if (!discard) scan(QString::fromUtf8(line));
            discard=false;
        } else {
            if (buffer.size()>2050) {discard=true; buffer=buffer.right(1); notify("Scan too long");}
            scanTimer.start(1500);
        }
    }
}
void Station::setPage(int index) {
    if (page!=index) {stopJog(); stopPneumatics(); if (!buffer.isEmpty()) discard=true;}
    page=index; emit changed();
}
void Station::setActive(bool value) {
    active=value;
    if (!active) {stopJog(); stopPneumatics(); if (!buffer.isEmpty()) discard=true;}
    emit changed();
}
void Station::connectServer() {
    if (socket.state()==QTcpSocket::UnconnectedState)
        socket.connectToHost(physical()?address:QHostAddress(QHostAddress::LocalHost),
                             physical()?port:settings["simulator"].toObject()["port"].toInt());
}
void Station::offline(QString reason) {
    airPageActive=false; recovering=false; retry=false; accepted.clear(); transfer={}; features={}; configKnown=false; commissioned=false;
    touch={}; captureId=0; touchMove.clear();
    if (physical() || physicalRevision) initialized=false;
    spindleMessage.clear();
    status={}; positions={}; age.invalidate(); pending.clear(); deadlines.clear();
    jogTimer.stop(); jog={}; jogStopConfirmed=false; calculationTimer.stop();
    if (cycle.isEmpty()) {hold=false; stage="Waiting";}
    if (!cycle.isEmpty()) {
        if (matched && !steps.isEmpty() && stage!="Ejecting") {hold=true;stage="Connection lost";}
        else failCycle("Connection lost");
    }
    if (socket.state()!=QTcpSocket::UnconnectedState) socket.abort();
    notify(reason);
}
void Station::send(QString name,QJsonObject data) {
    if (pending.size()>=24 || !live() || nextId==INT_MAX) {offline("Session unavailable");return;}
    data["id"]=++nextId; data["v"]=1; data["cmd"]=name;
    if (name=="spindle")
        spindleMessage=data["rpm"].toInt()>0 ? "Starting spindle…" : "Stopping spindle…";
    auto line=QJsonDocument(data).toJson(QJsonDocument::Compact)+'\n';
    if (line.size()>512 || socket.write(line)!=line.size()) {offline("Send failed");return;}
    if (name=="pneumaticTest") tracePneumatics("TX",data);
    // A lease renewal never changes the output selection or disables the buttons.
    if (name=="pneumaticTest" && data["output"]==0 && data["on"]==true) name="airRenew";
    pending[nextId]=name; deadlines.insert(nextId,QDeadlineTimer(3000)); emit changed();
}
void Station::receive() {
    while (socket.canReadLine()) {
        const auto line=socket.readLine(4097);
        const auto data=QJsonDocument::fromJson(line).object();
        if (!line.endsWith('\n') || data["v"].toInt()!=1) {offline("Invalid API data");return;}
        eventLine(data);
    }
    if (socket.bytesAvailable()>=4096) offline("Oversized reply");
}

void Station::eventLine(QJsonObject data) {
    if (data["type"]=="status") {
        if (data["source"]!=(physical()?"clearcore":"simulator") || (data.contains("readOnly") && data["readOnly"]!=false) ||
            !data["state"].isString() || !data["estop"].isBool() || !data["homed"].isBool() ||
            !data["recoveryRequired"].isBool() || !data.contains("fault") ||
            !data.contains("activeTool") || !data.contains("loadId") || !data.contains("configuredRevision")) {
            offline(physical()?"Expected ClearCore machine v1":"Expected writable simulator v1"); return;
        }
        if (data.contains("pneumaticTest"))
            tracePneumatics("RX status",{{"pneumaticTest",data["pneumaticTest"]},
                {"beamBlocked",data["beamBlocked"]},{"estop",data["estop"]},{"fault",data["fault"]}});
        bool first=status.isEmpty();
        jogStopConfirmed=false;
        if (status["state"]=="awaitSpindleStatus") spindleMessage.clear();
        status=data; age.restart(); positions={};
        bool fault=data["estop"].toBool() || !data["fault"].isNull() || data["recoveryRequired"].toBool();
        if (first && machine) send("configStatus");
        bool wasRecovering=recovering;
        recovering=data["recovering"].toBool();
        if (recovering) {
            hold=false; retry=false; initialized=false; touch={}; captureId=0;
            if (!cycle.isEmpty()) failCycle("Recovery interrupted cycle");
            stage="Servo recovery";
        } else if (wasRecovering && !fault) {
            stage=data["state"]=="paused"?"Paused":"Waiting";
            hold=data["state"]=="paused";
            message="Verify references before resuming";
        }
        if (!fault && data["ejectRequired"].toBool() && !pending.values().contains("cancel") &&
            !pending.values().contains("eject")) {
            if (!cycle.isEmpty()) failCycle("Job cancelled");
            hold=false; stage="Eject required"; message="Cancelled • eject the remaining stock";
        }
        if (!fault) updatePending();
        if (touch.active() && (fault || !data["activeTool"].isNull() ||
            (touch.load && (data["loadId"].toInt()!=touch.load ||
              data["lineal"].toObject()["measuredLengthMm"].toDouble()!=touch.length ||
              !data["lineal"].toObject()["leadingXmm"].isDouble())))) {
            touch={}; captureId=0; touchMove.clear(); message="Calibration interrupted • captures discarded";
        }
        if (fault || (initialized && data["configuredRevision"].toInt()!=revision)) {
            initialized=false; retry=false; touch={}; captureId=0; stopJog();
            if (hold) {hold=false; stage="Stopped";}
            if (!cycle.isEmpty()) failCycle("Recovery required");
        }
        if (first && !recovering && !data["ejectRequired"].toBool() && cycle.isEmpty() && data["state"]=="paused") {
            hold=true; stage="Paused"; beforePause="Waiting";
        }
        if (hold && !retry && !data["cancelPending"].toBool() && !pending.values().contains("cancel") && !cycle.isEmpty() && matched && (first || data["state"]=="paused")) {
            if (data["loadId"].toInt()!=load || data["lineal"].toObject()["measuredLengthMm"].toDouble()!=stick.measured ||
                !initialized || (data["state"]!="paused" && data["state"]!="drill"))
                failCycle("Cannot verify paused load");
            else if (data["state"]=="drill") stage="Pausing...";
            else if (stage!="Miscut") stage=first ? "Paused • verify stick" : "Paused";
        }
        emit changed(); return;
    }
    const int id=data["id"].toInt();
    if (!pending.contains(id)) {offline("Unmatched response");return;}
    if (pending.value(id)=="pneumaticTest" || pending.value(id)=="airRenew")
        tracePneumatics("RX reply",data);
    if (data["result"]=="accepted") {
        accepted.insert(id);
        deadlines.insert(id,QDeadlineTimer(4000));
        return;
    }
    accepted.remove(id); deadlines.remove(id);
    auto name=pending.take(id);
    if (data["result"]!="complete") {
        QString why=name+" • "+data["reason"].toString("Invalid response");
        if (name=="spindle") {
            if (data["reason"]=="SPINDLE_ACTIVE" && status["activeTool"].isNull())
                spindleMessage="Spindle coast delay. Wait, then tap Start again.";
            else if (data["reason"]=="BUSY")
                spindleMessage="Controller busy. Wait for it to settle, then try again.";
            else spindleMessage=why;
        }
        if (name=="jogStart") stopJog();
        if (name=="configAbort" && !transferError.isEmpty()) {
            notify(transferError+" • "+data["reason"].toString());return;
        }
        if (name.startsWith("config") && !transfer.isEmpty()) {
            transferError=QString("Record %1 • ").arg(transferIndex)+why;
            why=transferError;
            transfer={};
            if (name!="configBegin") send("configAbort",{{"revision",transferRevision}});
        }
        if (captureId==id) captureId=0;
        if (name=="move") {
            touchMove.clear();
            if (touch.active() && data["result"]!="rejected") {touch={};captureId=0;}
        }
        if (name=="loadAndMeasure") {retry=false; touch={}; if (cycle.isEmpty()) stage="Stopped";}
        if (name=="resume" && retry) {notify("Resume will restart feed wheels • "+why);return;}
        if (name=="cancel" && retry) {notify(why);return;}
        if (name=="pause") {
            hold=false;
            if (stage=="Pausing...") stage=beforePause;
            notify(why); return;
        }
        if (name=="cancel") {
            hold=status["state"]=="paused";
            stage=hold?"Paused":"Stopped";
            notify(why);return;
        }
        if (!cycle.isEmpty() && name!="getPosition" && name!="indicator") failCycle(why);
        notify(why); return;
    }
    finish(name,data); emit changed();
}

void Station::command(QString name,QVariantMap fields) {
    if (!live()) return;
    auto data=QJsonObject::fromVariantMap(fields);
    if (name=="spindleSpeed") {
        const double rpm=data["rpm"].toDouble();
        if (!canRetuneSpindle() || data["tool"]!=status["activeTool"] ||
            !(rpm>0 && rpm<=INT_MAX) || rpm!=int(rpm)) return;
        send("spindle",{{"tool",status["activeTool"]},{"rpm",int(rpm)},{"direction",status["direction"]}});
        return;
    }
    if (name=="transfer" && page==5) {startTransfer();return;}
    if (name=="abortTransfer" && !transfer.isEmpty()) {
        if (transferIndex==transfer.size()) return notify("Waiting for commit result");
        transfer={}; send("configAbort",{{"revision",transferRevision}});return;
    }
    if (!transfer.isEmpty() || (recovering && name!="getPosition")) return;
    if (status["ejectRequired"].toBool() && name!="eject" && name!="getPosition" && name!="indicator" && name!="acknowledge" && name!="pause") return;
    const bool local=localStartupJog();
    if (!controls() && name!="getPosition" && name!="pause" && name!="acknowledge" &&
        !(local && (name=="start" || name=="jogStart" || name=="resume" || name=="cancel" ||
                     (name=="spindle" && features["localSpindleTest"]==true)))) return;
    if (name.startsWith("touch")) {touchCommand(name,data);return;}
    if (name=="start" && view()["canStart"].toBool()) {
        initialized=false;
        if (physical() || physicalRevision) {send("startup");return;}
        revision=status["configuredRevision"].toInt()+1;
        send("configure",{{"revision",revision},{"lengthToleranceMm",settings["lengthToleranceMm"]},
                          {"spindleIdleMs",settings["spindleIdleMs"]}});
    } else if (name=="getPosition" && !pending.values().contains(name)) send(name);
    else if (name=="acknowledge" && !busy() && !status["estop"].toBool()) send(name);
    else if (name=="cancel" && !pending.values().contains(name)) {
        stopJog(); touch={}; captureId=0; touchMove.clear(); hold=true; stage="Cancelling…"; send(name);
    } else if (name=="pause" && view()["canPause"].toBool()) {
        jogTimer.stop(); jog={};
        beforePause=stage;
        hold=true; stage="Pausing..."; send(name);
    } else if (name=="resume" && view()["resume"].toBool()) send(name);
    else if (name=="eject" && !touch.active() && !busy() && status["loadId"].toInt()>0 &&
             (cycle.isEmpty() || stage=="Miscut" || hold)) {
        touch={}; captureId=0; hold=false; stage="Ejecting";send(name,{{"loadId",status["loadId"]}});
    } else if (page==2 && active && cycle.isEmpty() && !touch.active()) {
        if (name=="indicator") {
            if ((data.contains("pulse") || data.contains("stopPulse")) && !features["mastPulse"].toBool()) return;
            send(name,data);
        }
        else if ((idle() && initialized) || (name=="jogStart" && canJog())) {
            if (name=="jogStart" || name=="testJog") {
                const bool test=name=="testJog";
                const QString axis=data["axis"].toString();
                const double velocity=data["velocityMmPerSec"].toDouble();
                if ((!test && !canJog()) || !status["loadId"].isNull() || !velocity ||
                    qAbs(velocity)>jogLimits().value(axis).toDouble() ||
                    (test ? !canTestJog() : !status["activeTool"].isNull())) return;
                jog={{"axis",axis},{"velocityMmPerSec",velocity}};
                if (test) jog["spindleTest"]=true;
                jogStopConfirmed=false;
                jogTimer.start(150); send("jogStart",jog);
            } else if (name=="spindle" && status["loadId"].isNull()) send(name,data);
            else if (status["activeTool"].isNull()) {
                if (name=="move" && status["loadId"].isNull() && !data.contains("loadId") && !data.contains("tool")) send(name,data);
                else if (name=="findEnd") send(name,data);
            }
        } else if (name=="spindle" && data["rpm"].toInt(-1)==0) send(name,data);
    }
}

bool Station::canRetuneSpindle() const {
    const int tool=status["activeTool"].toInt();
    const auto direction=status["direction"];
    return (controls() || (localStartupJog() && features["localSpindleTest"]==true)) &&
           initialized && idle() && page==2 && active && transfer.isEmpty() && cycle.isEmpty() &&
           !touch.active() && !status["cancelPending"].toBool() && status["activeId"].isNull() &&
           status["loadId"].isNull() && tool>=1 && tool<=3 && (direction=="cw" || direction=="ccw");
}

bool Station::canTestAir() const {
    return live() && active && page==2 && features["pneumaticTest"].toBool()
        && status["pneumaticTest"].toArray().size()==9 && !busy() && !hold
        && !recovering && !touch.active() && transfer.isEmpty() && cycle.isEmpty()
        && status["estop"]==false && status["fault"].isNull() && !status["recoveryRequired"].toBool()
        && status["loadId"].isNull() && status["activeTool"].isNull()
        && (status["state"]=="idle" || status["state"]=="unconfigured" || status["state"]=="needsStartup");
}

void Station::togglePneumatic(int output) {
    if (!canTestAir() || output<1 || output>9) return;
    auto current=status["pneumaticTest"].toArray().at(output-1);
    if (!current.isBool()) return;
    airPageActive=true;
    send("pneumaticTest",{{"output",output},{"on",!current.toBool()}});
}

void Station::stopPneumatics() {
    airPageActive=false;
    if (live() && features["pneumaticTest"].toBool() &&
        (status["pneumaticTest"].toArray().contains(true) || pending.values().contains("pneumaticTest")))
        send("pneumaticTest",{{"output",0},{"on",false}});
}

void Station::stopJog() {
    if (jog.isEmpty()) return;
    jogTimer.stop(); jog={};
    if (live()) send("jogStop");
}

void Station::scan(QString text, bool sample) {
    if (!ready()) return;
    Stick candidate;
    auto reason=parseLabel(text,settings,candidate);
    if (!reason.isEmpty()) {notify(reason);return;}
    candidate.sample=sample;
    stick=candidate; cycle=QUuid::createUuid().toString(QUuid::WithoutBraces);
    steps.clear(); step=0; load=0; matched=false; hold=false;
    stage="Measuring"; message.clear(); emit production();
    send("loadAndMeasure",stick.loadParameters(features["expectedLoadLength"].toBool()));
}

bool Station::log(QString outcome) {
    QFile file(dir+"/history.jsonl");
    QJsonObject record{{"cycle",cycle},{"stickId",stick.id},{"profile",stick.profile},
        {"targetMm",stick.nominal},{"measuredMm",stick.measured},{"toleranceMm",settings["lengthToleranceMm"]},
        {"timestamp",QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs)},
        {"event",outcome},{"source","simulator"}};
    auto line=QJsonDocument(record).toJson(QJsonDocument::Compact)+'\n';
    return file.open(QIODevice::Append) && file.write(line)==line.size() && file.flush();
}
void Station::failCycle(QString why) {
    calculationTimer.stop();
    if (!cycle.isEmpty() && stick.measured>0 && !log("interrupted")) why+=" • Log failed";
    cycle.clear(); hold=false; matched=false; stage="Stopped"; notify(why);
}
void Station::calculate() {
    if (!hold) stage="Calculating";
    Calculation input{cycle,load,stick};
    calculationTimer.start(settings["spreadsheet"].toObject()["timeoutMs"].toInt());
    // Queued test response exercises the interface without a spreadsheet engine.
    QTimer::singleShot(0,this,[this,input]{
        Result result=testCalculation(input);
        if (cycle!=result.cycle || load!=result.load || !calculationTimer.isActive()) return;
        calculationTimer.stop();
        auto issue=drillList(stick,result,steps);
        if (!issue.isEmpty()) {failCycle(issue);return;}
        advance();
    });
}
void Station::advance() {
    if (hold || recovering || status["cancelPending"].toBool() || status["ejectRequired"].toBool() || cycle.isEmpty() || !matched) return;
    if (!live() || !initialized || status["estop"].toBool() || !status["fault"].isNull()) {
        failCycle("Check simulator state"); return;
    }
    if (step<steps.size()) {
        stage="Drilling"; send("drill",steps.at(step));
    } else {
        stage="Ejecting"; send("eject",{{"loadId",load}});
    }
}

void Station::finish(QString name,QJsonObject reply) {
    if (name=="jogStop") jogStopConfirmed=true;
    else if (name=="configStatus" || name=="configCommit") readConfig(reply,name=="configCommit");
    else if (name=="configBegin" || name=="configSet") nextRecord();
    else if (name=="configAbort") message=transferError.isEmpty()?"Transfer aborted":transferError;
    else if (name=="loadAndMeasure" && touch.active()) {
        retry=false;
        touch.load=reply["loadId"].toInt();
        touch.length=reply["measuredLengthMm"].toDouble();
        if (touch.load<=0 || touch.length<=0) {touch={};message="Invalid calibration load";}
        else message="Check length and seating before each step";
    } else if (name=="move" && touch.active()) {
        touch.moved(touchMove,touchDelta);
        touchMove.clear();
    } else if (name=="spindle") {
        status["state"]="awaitSpindleStatus";
        spindleMessage="Waiting for spindle status…";
    }
    else if (name=="configure") {
        if (reply["revision"].toInt()!=revision) {offline("Wrong configuration revision");return;}
        send("startup");
    } else if (name=="startup") {
        initialized=true; message.clear(); stage="Waiting";
    } else if (name=="getPosition") {
        positions=reply; positionAge.restart();
        if (captureId==reply["id"].toInt() && captureId>0) {
            captureId=0;
            if (touch.active() && idle() && status["loadId"].toInt()==touch.load)
                message=touch.capture(reply);
        }
    }
    else if (name=="loadAndMeasure" && !cycle.isEmpty()) {
        load=reply["loadId"].toInt(); stick.measured=reply["measuredLengthMm"].toDouble();
        auto profile=stick.profile=="sash"?LinealProfile::Sash:LinealProfile::Frame;
        if (load<=0 || checkJobLengthMm(profile,stick.measured,false)!=LengthCheck::Accepted ||
            stick.measured>8000) {failCycle("Invalid measurement");return;}
        matched=qAbs(stick.nominal-stick.measured)<=settings["lengthToleranceMm"].toDouble()+1e-10;
        if (!log(matched?"measured-pass":"measured-reject")) {failCycle("Cannot log measurement");return;}
        if (!matched) {stage="Miscut";message="Outside tolerance • no holes drilled";return;}
        calculate();
    } else if (name=="drill" && !cycle.isEmpty()) {
        ++step; advance();
    } else if (name=="pause") {
        hold=true;
        if (stage!="Miscut") {
            if (cycle.isEmpty() && stage!="Pausing...") beforePause=stage;
            stage="Paused";
        }
    } else if (name=="resume") {
        hold=false; message.clear();
        if (retry) {retry=false; stage=touch.active()?"Loading test stick":"Measuring";status["state"]="awaitStatus";return;}
        if (cycle.isEmpty()) stage=beforePause;
        else advance();
    } else if (name=="eject") {
        bool completed=matched && step==steps.size();
        message.clear();
        if (!cycle.isEmpty() && !log(completed?"finished":"ejected")) message="History write failed";
        cycle.clear(); stage=completed?"Finished":"Ejected"; hold=false; matched=false;
        status["loadId"]=QJsonValue::Null;
        status["state"]="awaitStatus";
    } else if (name=="cancel" || name=="acknowledge") {
        if (!cycle.isEmpty()) failCycle("Cancelled");
        if (name=="cancel" && status["loadId"].toInt()>0) {
            stage="Eject required";hold=false;message="Cancelled • eject the remaining stock";return;
        }
        if (hold) stage="Stopped";
        if (name=="acknowledge" && physical()) recovering=true;
        retry=false; hold=false; message="Check references and controller status";
    }
}

QStringList Station::ports() const {
    QStringList result;
    for (const auto &port:QSerialPortInfo::availablePorts()) result<<port.systemLocation();
    return result;
}
