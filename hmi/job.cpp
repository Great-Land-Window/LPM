#include "job.h"
#include "job_validation.h"
#include <QJsonDocument>
#include <QRegularExpression>

QJsonObject defaults() {
    auto config=QJsonDocument::fromJson(R"({
      "version":1, "lengthToleranceMm":1, "spindleIdleMs":10000,
      "profiles":{"frame":{"enteringEnd":2},"sash":{"enteringEnd":2}},
      "scanner":{"device":"","baud":9600,"terminator":"CRLF"},
      "spreadsheet":{"source":"test","path":"hmi/LPMDrillData.xlsx","timeoutMs":5000},
      "simulator":{"host":"127.0.0.1","port":5000}
    })").object();
#ifdef Q_OS_MACOS
    // macOS Control Center commonly listens on the API default of 5000.
    config["simulator"]=QJsonObject{{"host","127.0.0.1"},{"port",5050}};
#endif
    return config;
}

QString validateSettings(const QJsonObject &s) {
    if (s["version"].toInt()!=1) return "Unsupported settings version";
    const double t=s["lengthToleranceMm"].toDouble(-1);
    const int idle=s["spindleIdleMs"].toInt();
    if (t<0 || t>100) return "Tolerance must be 0–100 mm";
    if (idle<1 || idle>600000) return "Idle timeout must be 1–600000 ms";
    for (QString p : {"frame","sash"}) {
        int end=s["profiles"][p]["enteringEnd"].toInt();
        if (end!=1 && end!=2) return p+" entering end must be 1 or 2";
    }
    auto sim=s["simulator"];
    if (sim["host"]!="127.0.0.1" || sim["port"].toInt()<1 || sim["port"].toInt()>65535)
        return "Use simulator 127.0.0.1 and port 1–65535";
    auto reader=s["scanner"];
    if (!reader["device"].isString() || reader["baud"].toInt()<1 ||
        !QStringList{"CRLF","LF","CR"}.contains(reader["terminator"].toString()))
        return "Check scanner device, baud rate and terminator";
    auto sheet=s["spreadsheet"];
    if (sheet["source"]!="test" || !sheet["path"].isString() ||
        sheet["timeoutMs"].toInt()<1 || sheet["timeoutMs"].toInt()>60000)
        return "Use test source, workbook path and timeout 1–60000 ms";
    return {};
}

static bool decimal(const QString &value, double &out) {
    static const QRegularExpression syntax(R"(^-?[0-9]+(?:\.[0-9]+)?$)");
    bool ok;
    out=value.toDouble(&ok);
    return ok && std::isfinite(out) && syntax.match(value).hasMatch();
}

QString parseLabel(const QString &text, const QJsonObject &settings, Stick &j) {
    j={};
    if (text.size()>2048 || !text.endsWith(';') || text.contains('\n') || text.contains('\r'))
        return "Incomplete or oversized label";
    auto records=text.chopped(1).split(';');
    auto fields=records.takeFirst().split(',');
    for (auto &f:fields) f=f.trimmed();
    if (fields.size()!=11 || fields[0]!="LPM1" || fields.contains("") ||
        !QStringList{"frame","sash"}.contains(fields[4]) || fields[5]!="TT" ||
        !QStringList{"L","R","T","B"}.contains(fields[6]) ||
        !QStringList{"LH","RH"}.contains(fields[7]))
        return "Expected a complete LPM1 tilt-turn sash or frame label";
    j.id=fields[1]; j.name=fields[2]; j.letter=fields[3]; j.profile=fields[4];
    j.family=fields[5]; j.member=fields[6]; j.handing=fields[7];
    j.enteringEnd=settings["profiles"][j.profile]["enteringEnd"].toInt();
    auto profile=j.profile=="sash" ? LinealProfile::Sash : LinealProfile::Frame;
    if (!decimal(fields[8],j.nominal) || j.nominal>8000 ||
        checkJobLengthMm(profile,j.nominal,false)!=LengthCheck::Accepted)
        return "Length outside simulator profile limits";
    if (!decimal(fields[9],j.angle1) || !decimal(fields[10],j.angle2) ||
        (j.angle1!=0 && j.angle1!=45) || (j.angle2!=0 && j.angle2!=45))
        return "Simulator cuts must be 0 or 45 degrees";
    for (auto record:records) {
        auto f=record.split(',');
        Feature h{};
        if (f.size()!=3 || (h.operation=f[0].toInt())<1 || h.operation>5 ||
            !decimal(f[1],h.x) || !decimal(f[2],h.y) ||
            h.x<0 || h.x>j.nominal || h.y < -150 || h.y>250)
            return "Invalid extra hole or unsupported operation";
        j.extras.append(h);
    }
    return {};
}

QJsonObject Stick::loadParameters(bool includeLength) const {
    const int sign=profile=="frame"?1:-1;
    QJsonObject request{{"profile",profile},{"leadingAngleDeg",sign*(enteringEnd==1?angle1:angle2)},
            {"trailingAngleDeg",-sign*(enteringEnd==1?angle2:angle1)}};
    if (includeLength && nominal > 0) request["expectedLengthMm"]=nominal;
    return request;
}

// Synthetic coordinates only. A workbook adapter must return final X values.
Result testCalculation(const Calculation &in) {
    const bool sash=in.stick.profile=="sash";
    Result result{in.cycle,in.load,{},{}};
    const int count=in.stick.sample ? 6 : 2;
    for (int i=0; i<count; ++i) {
        const double x=250+(in.stick.measured-350)*i/(count-1);
        // Demonstrate a spindle change on the sample sash's final countersink.
        const int operation=sash ? (in.stick.sample && i==count-1 ? 4 : 3) : 1;
        result.holes.append({operation,x,sash?18.2:32.5});
    }
    return result;
}

QString drillList(const Stick &stick, const Result &result, QList<QJsonObject> &steps) {
    steps.clear();
    if (!result.error.isEmpty()) return result.error;
    if (result.holes.isEmpty() || result.holes.size()>1024) return "Missing or oversized calculation";
    QList<QJsonObject> checked;
    for (auto h: result.holes + stick.extras) {
        if (!(h.x>=0 && h.x<=stick.measured && h.y>=-150 && h.y<=250))
            return "Hole outside measured stock or simulator limits";
        if (h.operation<1 || h.operation>5) return "Unsupported operation";
        // Provisional test recipes use the simulator's zero tool offsets.
        auto add=[&](int spindle, double depth) {
            checked.append(QJsonObject{{"loadId",result.load},{"expectedLengthMm",stick.nominal},
                {"tool",spindle},{"xMm",h.x},{"yMm",h.y},{"zStartMm",5},{"zStopMm",depth},
                {"spindleRpm",9000},{"feedMmPerSec",15}});
        };
        add(1,22);
        if (h.operation==4) add(3,8);
    }
    steps=checked;
    return {};
}
