#pragma once
#include <QJsonArray>
#include <QJsonObject>
#include <QVariantMap>

// A single, operator-directed square-stock session. No automatic motion.
struct TouchOff {
    QJsonObject setup, proposal;
    QJsonArray contacts;
    int load=0, directions=0;
    double length=0;
    bool active() const { return !setup.isEmpty(); }
    QString axis() const;
    bool begin(const QJsonObject &options);
    void moved(QString axis, double delta);
    QString capture(const QJsonObject &sample);
    QVariantMap view() const;
};
