#include "station.h"
#include <QDateTime>
#include <QJsonDocument>
#include <QSaveFile>
#include <QUuid>
#include <cmath>

QString TouchOff::axis() const { return QString("xyz").mid(contacts.size()/2,1); }

bool TouchOff::begin(const QJsonObject &options) {
    for (auto key:{"diameter","faceY","correction","tolerance","speed"}) {
        auto v=options[key];
        if (!v.isDouble() || qAbs(v.toDouble())>1e6 ||
            std::abs(v.toDouble()*1000-std::round(v.toDouble()*1000))>1e-6) return false;
    }
    for (auto key:{"leading","positive","mount","confirmed"}) if (!options[key].isBool()) return false;
    if (!options["confirmed"].toBool() || options["tool"].toInt()<1 || options["tool"].toInt()>3 ||
        (options["profile"]!="sash" && options["profile"]!="frame") ||
        options["diameter"].toDouble()<=0 || options["tolerance"].toDouble()<0 ||
        options["speed"].toDouble()<=0 || options["speed"].toDouble()>1) return false;
    *this={};
    setup=options;
    return true;
}

void TouchOff::moved(QString direction,double delta) {
    if (direction==axis()) directions |= delta>0?1:2;
}

QVariantMap TouchOff::view() const {
    return {{"active",active()},{"setup",setup.toVariantMap()},{"load",load},{"length",length},
        {"axis",axis()},{"contacts",contacts.toVariantList()},{"proposal",proposal.toVariantMap()},
        {"canCapture",active() && load && !axis().isEmpty() &&
             (contacts.size()%2?directions==3:directions!=0)}};
}

QString TouchOff::capture(const QJsonObject &sample) {
    if (!view()["canCapture"].toBool()) return "Step away and approach again";
    auto key=setup["leading"].toBool()?"leadingXmm":"trailingXmm";
    auto point=axis()=="x"?sample["lineal"].toObject()[key]:sample["commandedMm"][axis()];
    if (!sample["sampleTimeMs"].isDouble() || !point.isDouble() ||
        sample["lineal"].toObject()["measuredLengthMm"].toDouble()!=length) {
        *this={};return "Lost calibration reference • readings discarded";
    }
    const double tolerance=setup["tolerance"].toDouble();
    directions=0;
    if (contacts.size()%2 && qAbs(contacts.last().toDouble()-point.toDouble())>tolerance+1e-9) {
        contacts.removeLast();return "Outside tolerance • repeat both touches on this axis";
    }
    contacts.append(point);
    if (contacts.size()!=6) return contacts.size()%2?"Back off and approach again":"Pair recorded • check next face";
    auto mean=[&](int i){return (contacts.at(i).toDouble()+contacts.at(i+1).toDouble())/2;};
    auto mm=[](double d){return std::round(d*1000)/1000;};
    const double radius=setup["diameter"].toDouble()/2;
    const double x=mean(0)+(setup["leading"].toBool()?radius:-radius);
    const double y=mean(2)-setup["faceY"].toDouble()-(setup["positive"].toBool()?radius:-radius);
    const bool reference=setup["tool"]==2, mount=setup["mount"].toBool();
    const double known=setup["correction"].toDouble(), other=mm(mm(mean(4))-known);
    if (reference && qAbs(x)>tolerance+1e-9) {
        contacts={};return "Spindle 2 disagrees with X zero • check reference and repeat";
    }
    proposal={{"offsetXmm",reference?0:mm(x)},{"offsetYmm",mm(y)},
              {"offsetZmm",mount?known:other},{"toolLengthOffsetMm",mount?other:known}};
    return "Review only • withdraw the tool before ejecting";
}

void Station::touchCommand(QString name,QJsonObject data) {
    if (page!=2 || !active || !cycle.isEmpty() || !features["touchOff"].toBool() ||
        !initialized || !idle() || !pending.isEmpty() || !status["activeTool"].isNull()) return;
    if (name=="touchLoad" && !touch.active() && status["loadId"].isNull()) {
        if (!touch.begin(data)) return notify("Check square stock, tool, dimensions, tolerance and speed");
        stage="Loading test stick";
        send("loadAndMeasure",{{"profile",data["profile"]},{"leadingAngleDeg",0},{"trailingAngleDeg",0}});
        return;
    }
    if (!touch.load || status["loadId"].toInt()!=touch.load ||
        status["lineal"].toObject()["measuredLengthMm"].toDouble()!=touch.length) return;
    if (name=="touchEject") {
        touch={};captureId=0;stage="Ejecting";
        send("eject",{{"loadId",status["loadId"]}});
    } else if (name=="touchStep") {
        auto axis=data["axis"].toString();
        auto delta=data["deltaMm"].toDouble();
        auto speed=touch.setup["speed"].toDouble();
        if (qAbs(delta)<.001 || qAbs(delta)>1 || speed>jogLimits().value(axis).toDouble())
            return notify("Check increment and configured axis limit");
        touchMove=axis; touchDelta=delta;
        send("move",{{"axis",axis},{"deltaMm",delta},{"speedMmPerSec",speed},
                     {"loadId",touch.load},{"tool",touch.setup["tool"]}});
    } else if (name=="touchCapture" && touch.view()["canCapture"].toBool()) {
        captureId=nextId+1;
        send("getPosition");
    } else if (name=="touchSave" && !touch.proposal.isEmpty()) {
        const auto fileName="touch-"+QUuid::createUuid().toString(QUuid::WithoutBraces)+".json";
        QSaveFile file(dir+"/"+fileName);
        auto review=QJsonObject::fromVariantMap(touch.view());
        review["reviewOnly"]=true;
        review["revision"]=revision;
        review["source"]=status["source"];
        review["timestamp"]=QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
        const auto bytes=QJsonDocument(review).toJson();
        if (!file.open(QIODevice::WriteOnly) || file.write(bytes)!=bytes.size() || !file.commit())
            return notify("Could not save calibration review");
        notify("Saved review • "+fileName);
    }
}
