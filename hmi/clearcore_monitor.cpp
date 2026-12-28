#include "clearcore_monitor.h"
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>

ClearCoreMonitor::ClearCoreMonitor(const QHostAddress &address, quint16 port) {
    socket.setReadBufferSize(32768);
    watchdog.setSingleShot(true);
    connect(&socket,&QTcpSocket::readyRead,this,&ClearCoreMonitor::receive);
    connect(&socket,&QTcpSocket::disconnected,this,[this]{stop("Disconnected");});
    connect(&socket,&QTcpSocket::errorOccurred,this,[this]{stop(socket.errorString());});
    connect(&watchdog,&QTimer::timeout,this,[this]{stop("Status timed out");});
    watchdog.start(3000);
    socket.connectToHost(address,port);
}

void ClearCoreMonitor::stop(QString reason) {
    watchdog.stop();
    snapshot.clear();
    if (socket.state()!=QAbstractSocket::UnconnectedState) socket.abort();
    description=reason;
    emit changed();
}

static bool validChannels(QJsonValue channels, int count) {
    if (channels.isUndefined()) return true; // Older builds have no I/O fields.
    auto values=channels.toArray();
    if (values.size()!=count) return false;
    for (auto value:values)
        if (!value.isBool() && !value.isNull()) return false;
    return true;
}

void ClearCoreMonitor::receive() {
    while (socket.canReadLine()) {
        auto line=socket.readLine(4097);
        auto data=QJsonDocument::fromJson(line).object();
        if (data["reason"]=="BUSY") return stop("Controller already in use");
        if (!line.endsWith('\n') || data["v"]!=1 || data["type"]!="status" ||
            data["source"]!="clearcore" || !data["state"].isString() ||
            !data["estop"].isBool() || !data["recoveryRequired"].isBool() ||
            !(data["fault"].isNull() || data["fault"].isString()) ||
            !validChannels(data["clampCommandedDown"],4) || !validChannels(data["beamBlocked"],3))
            return stop("Expected ClearCore v1 status");
        snapshot=data.toVariantMap();
        description=data["estop"].toBool() ? "E-stop active" :
            data["fault"].toString(data["recoveryRequired"].toBool() ? "Recovery required" :
                                   data["state"].toString());
        watchdog.start(2500);
        emit changed();
    }
    if (socket.bytesAvailable()>=4096) stop("Oversized status");
}
