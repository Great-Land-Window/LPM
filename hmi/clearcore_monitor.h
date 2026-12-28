#pragma once
#include <QTcpSocket>
#include <QTimer>
#include <QVariantMap>

// Separate from Station. No scanner, job engine, or command writer.
class ClearCoreMonitor : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantMap status READ status NOTIFY changed)
    Q_PROPERTY(QString message READ message NOTIFY changed)
public:
    ClearCoreMonitor(const QHostAddress &address, quint16 port);
    ~ClearCoreMonitor() override { socket.disconnect(this); }
    QVariantMap status() const { return snapshot; }
    QString message() const { return description; }
signals:
    void changed();
private:
    void receive();
    void stop(QString reason);
    QTcpSocket socket;
    QTimer watchdog;
    QVariantMap snapshot;
    QString description="Connecting…";
};
