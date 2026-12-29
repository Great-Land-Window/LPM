#include "station.h"
#include <QJsonDocument>
#include <QSaveFile>
#include <QFile>

static QJsonObject wireRecord(QJsonObject record, bool continuousX) {
    if (continuousX && record.value("section")=="axis" && record["axis"]=="x") {
        record.remove("minPositionMm");
        record.remove("maxPositionMm");
    }
    return record;
}

bool Station::controls() const {
    if (recovering) return false;
    if (!physical() && !physicalRevision) return true;
    return configKnown && features["localStartupJog"]!=true && commissioned && !installed.isEmpty() &&
           status["configuredRevision"].toInt()==revision;
}

bool Station::localStartupJog() const {
    return physical() && live() && configKnown && features["localStartupJog"]==true &&
           !commissioned && physicalRevision==0 && revision==1 && status["configuredRevision"]==1;
}

bool Station::canJog() const {
    return (controls() || localStartupJog()) && initialized && idle(true) &&
           cycle.isEmpty() && !touch.active() && status["loadId"].isNull() &&
           status["activeTool"].isNull() && (!localStartupJog() || status["activeId"].isNull());
}

QVariantMap Station::jogLimits() const {
    if (localStartupJog()) {
        const auto limit = [&](const char *axis) {
            const double value = localJogLimits.value(axis).toDouble(QString(axis) == "x" ? 0 : 5);
            return qMax(0.0, value);
        };
        return {{"x",limit("x")},{"y",limit("y")},{"z",limit("z")}};
    }
    const double fallback=physical() || physicalRevision ? 0 : 50;
    QVariantMap limits{{"x",fallback},{"y",fallback},{"z",fallback}};
    for (const auto &entry:installed) {
        const auto r=entry.toObject();
        if (r.value("section")=="axis") limits[r["axis"].toString()]=r["maxJogVelocityMmPerSec"].toDouble();
    }
    return limits;
}

bool Station::canTestJog() const {
    int tool=status["activeTool"].toInt();
    return features["spindleTestJog"].toBool() && initialized && controls() && idle()
        && !touch.active() && status["loadId"].isNull() && tool>=1 && tool<=3
        && status["spindleRpm"].toArray().at(tool-1).toDouble()>0;
}

bool Station::canTransfer() const {
    auto state=status["state"].toString();
    if (features["localStartupJog"]==true || recovering || !machine || !configKnown || !live() || !editable() || !pending.isEmpty() ||
        !transfer.isEmpty() || status["estop"].toBool() || !status["fault"].isNull() ||
        status["recoveryRequired"].toBool() ||
        !(state=="idle" || state=="unconfigured" || state=="needsStartup")) return false;
    auto beams=status["beamBlocked"].toArray();
    if (physical() && beams.size()!=3) return false;
    for (auto beam:beams) if (!beam.isBool() || beam.toBool()) return false;
    for (auto on:status["indicator"].toObject()) if (on.toBool()) return false;
    return true;
}

QString Station::archivePath(int rev) const {
    const QString peer=physical()?address.toString():"sim-"+QString::number(settings["simulator"]["port"].toInt());
    return dir+"/controller-"+peer+"-"+QString::number(rev)+".json";
}

void Station::matchSavedImage() {
    installed={};
    if (!machine || !physicalRevision || revision!=physicalRevision || !configKnown) return;
    QFile file(archivePath(physicalRevision));
    if (!file.open(QIODevice::ReadOnly)) return;
    auto saved=machine->savedRecords();
    if (QJsonDocument::fromJson(file.readAll()).array()==saved) installed=saved;
}

void Station::startTransfer() {
    if (!canTransfer()) return notify("Transfer unavailable • check connection, outputs and stock");
    auto records=machine->savedRecords();
    if (records.isEmpty()) return notify("Save or reload the controller file before transfer");
    qint64 candidate=qMax(revision,status["configuredRevision"].toInt());
    do {
        if (++candidate>INT_MAX) return notify("No available configuration revision");
    } while (QFile::exists(archivePath(candidate)));
    for (int i=0;i<records.size();++i) {
        auto r=wireRecord(records[i].toObject(),features["continuousX"].toBool());
        if (r.value("section")=="axis" && (r["axis"]!="x" || !features["continuousX"].toBool()) &&
            (!r["minPositionMm"].isDouble() || !r["maxPositionMm"].isDouble()))
            return notify("Controller requires both travel limits for "+r["axis"].toString());
        for (auto it=r.begin();it!=r.end();++it)
            if (it.value().isNull()) return notify("Fill "+r["section"].toString()+" • "+it.key()+" before transfer");
        r["revision"]=candidate;
        r["id"]=INT_MAX;
        if (r["v"]!=1 || QJsonDocument(r).toJson(QJsonDocument::Compact).size()+1>512)
            return notify("Check format and line length at record "+QString::number(i+1));
    }
    transferError.clear();
    transfer=records;
    transferRevision=int(candidate);
    transferIndex=0;
    initialized=false;
    nextRecord();
}

void Station::nextRecord() {
    if (transfer.isEmpty()) return;
    auto record=wireRecord(transfer.at(transferIndex++).toObject(),features["continuousX"].toBool());
    message=QString("Sending revision %1   •   %2 / %3").arg(transferRevision).arg(transferIndex).arg(transfer.size());
    record["revision"]=transferRevision;
    const auto cmd=record.take("cmd").toString();
    send(cmd,record);
}

void Station::readConfig(QJsonObject reply, bool commit) {
    const int rev=reply["revision"].toInt();
    const int image=reply["physicalRevision"].toInt();
    if ((!reply["revision"].isNull() && rev<=0) || (!reply["physicalRevision"].isNull() && image<=0)
        || image>rev || !reply["commissioned"].isBool() ||
        (commit && (rev!=transferRevision || image!=rev))) {
        offline("Unexpected configuration reply");
        return;
    }
    revision=rev;
    physicalRevision=image;
    configKnown=true;
    commissioned=reply["commissioned"].toBool();
    features=reply["features"].toObject();
    localJogLimits=reply["localJogLimitsMmPerSec"].toObject();
    installed={};
    if (commit) {
        auto records=transfer;
        transfer={};
        QSaveFile file(archivePath(image));
        auto bytes=QJsonDocument(records).toJson();
        if (!file.open(QIODevice::WriteOnly) || file.write(bytes)!=bytes.size() || !file.commit())
            return notify("Committed but local archive failed • startup locked");
        status["configuredRevision"]=rev;
        status["homed"]=false;
    }
    if (!image) {
        if (localStartupJog()) notify("Local machine testing");
        else if (physical()) notify("Controller settings • transfer a reviewed configuration");
        return;
    }
    matchSavedImage();
    message=QString("Revision %1   •   ").arg(image)+(!commissioned?"Not commissioned • startup locked":
            installed.isEmpty()?"Local configuration mismatch • startup locked":"Commissioned • startup is separate");
}

// The heartbeat is a lease on the indicated action, never on arbitrary replies.
void Station::updatePending() {
    const int id=status["activeId"].toInt();
    const QString action=pending.value(id);
    const bool waiting=status["state"]=="paused" && status["phase"]=="awaitStock"
                       && action=="loadAndMeasure" && status["loadId"].isNull();
    if (!accepted.contains(id) || !(waiting || status["state"]==action)) return;
    deadlines[id]=QDeadlineTimer(4000);
    for (int other:accepted) {
        const QString name=pending.value(other);
        if ((name=="pause" && status["pausePending"].toBool()) ||
            (name=="cancel" && status["cancelPending"].toBool()))
            deadlines[other]=QDeadlineTimer(4000);
    }
    if (waiting && !pending.values().contains("resume")) {
        retry=true;
        hold=true;
        stage="Paused • no stock";
        message="Resume will restart feed wheels";
    }
}
