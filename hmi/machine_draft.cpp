#include "machine_draft.h"
#include <QFile>
#include <QSaveFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <cmath>

MachineDraft::MachineDraft(QString fileName):path(fileName) { reload(); }

bool MachineDraft::report(QString text, bool ok) {
    notice=text;
    emit changed();
    return ok;
}

// Mask comments without moving token boundaries. Match quoted strings first
// so embedded slashes, braces and escaped quotes remain ordinary string data.
bool MachineDraft::parse(const QString &text) {
    QString clean=text;
    static const QRegularExpression comments(R"rx("(?:\\.|[^"\\])*"|//[^\r\n]*|/\*[\s\S]*?\*/)rx");
    auto it=comments.globalMatch(text);
    while (it.hasNext()) {
        auto m=it.next();
        if (m.captured().startsWith('/'))
            clean.replace(m.capturedStart(),m.capturedLength(),QString(m.capturedLength(),' '));
    }
    QJsonParseError error;
    const auto records=QJsonDocument::fromJson(clean.toUtf8(),&error).array();
    if (error.error!=QJsonParseError::NoError)
        return report("Invalid JSONC at byte "+QString::number(error.offset)+" • "+error.errorString());
    const auto header=records.isEmpty() ? QJsonObject{} : records.first().toObject();
    if (records.size()<3 || header["cmd"]!="configBegin" || header["schemaVersion"].toInt()!=2 ||
        records.last().toObject()["cmd"]!="configCommit")
        return report("Expected a schema 2 machine configuration");

    // QJsonDocument validates syntax. Keep spans to rewrite only edited scalars.
    static const QRegularExpression tokens(R"rx([{}]|"(\w+)"\s*:\s*("(?:\\.|[^"\\])*"|[^,\s}\]]+))rx");
    const QStringList fixed={"v","id","cmd","revision","seq","section","axis","tool","wheel","profile","speedPointCount"};
    const QStringList flags={"enableIndicators","enableSpindleTest","alarmActiveHigh","reverseAllowed"};
    QList<Field> parsed;
    QVariantList groups, rows;
    QJsonObject record;
    QSet<QString> seen;
    QString title;
    int index=-1;
    auto match=tokens.globalMatch(clean);
    while (match.hasNext()) {
        auto m=match.next();
        if (m.captured()=="{") {
            if (++index>=records.size()) return report("Nested records are unsupported");
            record=records.at(index).toObject();
            seen.clear();
            rows.clear();
            title=record.value("section").toString();
            if (index>0 && index<records.size()-1 &&
                (record["cmd"]!="configSet" || title.isEmpty() || record["seq"].toInt()!=index))
                return report("Invalid configSet sequence at record "+QString::number(index));
            if (!title.isEmpty()) title[0]=title[0].toUpper();
            for (QString id:{"axis","wheel","tool","profile"})
                if (record.contains(id)) title+="  "+record[id].toVariant().toString().toUpper();
            if (title=="PressurePoint") title="Pressure  "+QString::number(record["inputMv"].toInt())+" mV";
        } else if (m.captured()=="}") {
            if (seen.size()!=record.size()) return report("Unsupported record structure");
            if (!rows.isEmpty()) groups.append(QVariantMap{{"title",title},{"rows",rows}});
        } else {
            const auto key=m.captured(1);
            if (seen.contains(key) || !record.contains(key)) return report("Invalid or duplicate key • "+key);
            seen.insert(key);
            if (index==0 || index==records.size()-1 || fixed.contains(key)) continue;
            const auto val=record.value(key);
            bool flag=flags.contains(key) || val.isBool();
            if (!val.isNull() && !(flag ? val.isBool() : val.isDouble()))
                return report("Unexpected field type • "+key);
            int end=m.capturedEnd(2);
            auto line=text.mid(end).section('\n',0,0);
            QString hint=line.contains("//") ? line.section("//",1).trimmed() : "";
            rows.append(QVariantMap{{"key",key},{"token",m.captured(2)},{"flag",flag},
                {"hint",hint},{"changed",false},{"index",parsed.size()}});
            parsed.append(Field{int(groups.size()),int(rows.size()-1),int(m.capturedStart(2)),
                                int(m.capturedLength(2)),key,flag});
        }
    }
    if (groups.size()!=records.size()-2) return report("Missing settings records");
    // The front view uses saved dimensions only. Editing a field does
    // not change the drawing until the draft is saved or reloaded.
    QVariantMap heights,geometry;
    QVariantList clamps;
    for (const auto &item:records) {
        const auto r=item.toObject();
        if (r["section"]=="layout" && r["heightMm"].toDouble()>0)
            heights.insert(r["profile"].toString(),r["heightMm"].toDouble());
        if (r["section"]=="geometry") geometry=r.toVariantMap();
        if (r["section"]=="wheel" && r["xMm"].isDouble())
            clamps.append(QVariantMap{{"number",r["wheel"].toInt()},{"xMm",r["xMm"].toDouble()},
                                     {"marginMm",r["safetyMarginMm"].toDouble(30)}});
    }
    previewLayout={{"heights",heights},{"geometry",geometry},{"clamps",clamps}};
    saved=records;
    source=text;
    sections=groups;
    fields=parsed;
    changes.clear();
    return true;
}

QJsonArray MachineDraft::savedRecords() const {
    QFile file(path);
    if (edits() || !file.open(QIODevice::ReadOnly) || file.readAll()!=source.toUtf8()) return {};
    return saved;
}

bool MachineDraft::reload() {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return report("Cannot open "+path);
    auto bytes=file.readAll();
    if (file.error()!=QFileDevice::NoError || !bytes.isValidUtf8()) return report("Cannot read UTF-8 draft");
    if (!parse(QString::fromUtf8(bytes))) return false;
    return report("Local draft only • No transfer to controller",true);
}

static bool validNumber(const QString &key,double n) {
    if (!std::isfinite(n)) return false;
    if (key=="linealDirection") return n==1 || n==-1;
    if (key=="requiredDrillMask") return n>=1 && n<=15 && n==std::floor(n);
    if (key=="lengthToleranceMm") return n>=0 && n<=100;
    if (key.endsWith("Ms")) {
        double min=key=="startupTimeoutMs"?2001:key=="homingTimeoutMs"?501:
                   (key=="spinupTimeoutMs" || key=="feedbackTimeoutMs")?101:1;
        double max=key=="spindleIdleMs"?600000:key=="loadingTimeoutMs"?60000:2147483647;
        return n==std::floor(n) && n>=min && n<=max;
    }
    if (key.endsWith("Deg")) return std::abs(n)<=89.999;
    if (key.endsWith("TorquePct")) return std::abs(n)<=100;
    if (key=="rpmTolerancePct") return n>=1 && n<=99;
    if (key=="minimumPressureMv") return n>=1 && n<=9999;
    if (key=="inputMv") return n>=0 && n<=10000;
    if (key.endsWith("Ma")) return n>=(key=="outputMa"?0:0.001) && n<=20;
    if (key.endsWith("Psi")) return n>=0;
    if (key.endsWith("Rpm") || key=="rpm") return n==std::floor(n) && n>=(key=="rpm"?0:1) && n<=24000;
    if (key.contains("MmPerSec")) return (key=="maxJogVelocityMmPerSec" && n==0) || n>=0.001;
    if (key=="countsPerMm") return n>0;
    if (key=="backoffMm" && n>=0) return false;
    if ((key.endsWith("LengthMm") || key=="heightMm" || key=="halfFootprintMm" || key=="uncertaintyMm") && n<=0) return false;
    if (((key.startsWith("lead") && key.size()==7) || key.startsWith("tail") || key.endsWith("BeamOffsetMm") ||
         key=="safetyMarginMm") && n<0) return false;
    return std::abs(n)<=1000000;
}

bool MachineDraft::setValue(int index,QString token) {
    if (index<0 || index>=fields.size()) return false;
    const auto &f=fields[index];
    const auto val=QJsonDocument::fromJson("["+token.toUtf8()+"]").array();
    if (token!="null" && (val.size()!=1 || (f.boolean ? !val.first().isBool() :
        !val.first().isDouble() || !validNumber(f.key,val.first().toDouble()))))
        return report("Invalid value or range for "+f.key);
    if (source.mid(f.start,f.length)==token) changes.remove(index);
    else changes[index]=token;
    auto group=sections[f.section].toMap();
    auto rows=group["rows"].toList();
    auto row=rows[f.row].toMap();
    row["token"]=token;
    row["changed"]=changes.contains(index);
    rows[f.row]=row;
    group["rows"]=rows;
    sections[f.section]=group;
    return report(edits()?"Unsaved draft edits":"Local draft only",true);
}

bool MachineDraft::save() {
    if (changes.isEmpty()) return false;
    QFile old(path);
    if (!old.open(QIODevice::ReadOnly) || old.readAll()!=source.toUtf8())
        return report("File changed outside the HMI. Reload before editing.");
    old.close();
    QString output=source;
    auto it=changes.constEnd();
    while (it!=changes.constBegin()) {
        --it;
        const auto &f=fields[it.key()];
        output.replace(f.start,f.length,it.value());
    }
    QSaveFile file(path);
    auto bytes=output.toUtf8();
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes)!=bytes.size() || !file.commit())
        return report("Could not save • "+file.errorString());
    if (!parse(output)) return false;
    return report("Saved locally • No transfer to controller",true);
}
