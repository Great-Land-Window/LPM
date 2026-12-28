#pragma once
#include <QJsonObject>
#include <QList>
#include <QString>

struct Feature {
    int operation;
    double x, y;
};
struct Stick {
    QString id, name, letter, profile, family, member, handing;
    double nominal = 0, measured = 0, angle1 = 0, angle2 = 0;
    int enteringEnd = 0;
    QList<Feature> extras;
    bool sample = false;
    QJsonObject loadParameters(bool includeLength = false) const;
};
struct Calculation {
    QString cycle;
    int load;
    Stick stick;
};
struct Result {
    QString cycle;
    int load;
    QList<Feature> holes;
    QString error;
};

QJsonObject defaults();
QString validateSettings(const QJsonObject &settings);
QString parseLabel(const QString &text, const QJsonObject &settings, Stick &stick);
Result testCalculation(const Calculation &input);
QString drillList(const Stick &stick, const Result &result, QList<QJsonObject> &steps);
