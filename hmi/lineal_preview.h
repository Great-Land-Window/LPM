#pragma once
#include <QJsonObject>
#include <QVariantMap>
#include <cmath>

// A short, bounded display segment. Never feed its coordinates back into a job.
inline QVariantMap previewSegment(const QJsonObject &status, const QString &axis,
                                  QJsonValue start, const QJsonObject &motion,
                                  const QString &targetKey, qint64 ageMs) {
    if (!start.isDouble() || status["estop"].toBool() || !status["fault"].isNull() ||
        status["recoveryRequired"].toBool()) return {};
    double speed = motion["velocityMmPerSec"].toDouble();
    const auto target=motion[targetKey];
    if (status["axes"][axis]["state"]!="moving" || status["state"]=="paused"
        || std::abs(speed)>1500 || (axis=="z" && !target.isDouble())) speed=0;

    // Allow a little jitter beyond the one-second heartbeat, then hold.
    double horizon=1.15;
    if (speed && target.isDouble())
        horizon=qBound(0., (target.toDouble()-start.toDouble())/speed, horizon);
    const double elapsed=qBound(0.,ageMs/1000.,horizon);
    return {{"fromMm",start.toDouble()+speed*elapsed},
            {"toMm",start.toDouble()+speed*horizon},
            {"durationMs",speed ? qRound((horizon-elapsed)*1000) : 0}};
}

inline QVariantMap previewTravel(const QJsonObject &status, const QJsonObject &position,
                                 qint64 ageMs) {
    const auto &sample = position.isEmpty() ? status : position;
    return previewSegment(status,"x",sample["lineal"]["leadingXmm"],
                          status["linealMotion"].toObject(),"targetLeadingXmm",ageMs);
}

inline QVariantMap previewZ(const QJsonObject &status, const QJsonObject &position,
                            qint64 ageMs) {
    const auto &sample = position.isEmpty() ? status : position;
    return previewSegment(status,"z",sample["commandedMm"]["z"],
                          status["zMotion"].toObject(),"targetZmm",ageMs);
}
