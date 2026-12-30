#pragma once
#include "job.h"
#include "machine_draft.h"
#include "touch_off.h"
#include <QObject>
#include <QElapsedTimer>
#include <QDeadlineTimer>
#include <QTcpSocket>
#include <QSerialPort>
#include <QTimer>
#include <QVariantMap>

class Station : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantMap view READ view NOTIFY changed)
    Q_PROPERTY(QVariantMap config READ config NOTIFY configured)
    Q_PROPERTY(QString path READ path CONSTANT)
public:
    explicit Station(QString directory, MachineDraft *machine=nullptr,
                     QHostAddress address={}, quint16 port=5000);
    ~Station() override;
    QVariantMap view() const;
    QVariantMap config() const { return settings.toVariantMap(); }
    QString path() const { return dir+"/settings.json"; }
    Q_INVOKABLE bool save(QVariantMap values);
    Q_INVOKABLE bool reload();
    Q_INVOKABLE void scan(QString label, bool sample=false);
    Q_INVOKABLE void command(QString name, QVariantMap fields={});
    Q_INVOKABLE QStringList ports() const;
    Q_INVOKABLE void stopJog();
    Q_INVOKABLE void stopPneumatics();
    Q_INVOKABLE void togglePneumatic(int output);
    Q_INVOKABLE void setPage(int index);
    Q_INVOKABLE void setActive(bool active);
    void serialData(QByteArray data);
signals:
    void changed();
    void configured();
    void production();
private:
    MachineDraft *machine;
    QHostAddress address;
    quint16 port;
    bool physical() const { return !address.isNull(); }
    bool recovering=false, retry=false, configKnown=false, commissioned=false;
    int physicalRevision=0, transferRevision=0, transferIndex=0;
    QJsonArray transfer, installed;
    QString transferError;
    void matchSavedImage();
    QJsonObject features, localJogLimits;
    QSet<int> accepted;
    TouchOff touch;
    int captureId=0;
    QString touchMove;
    double touchDelta=0;
    bool controls() const;
    bool localStartupJog() const;
    bool canJog() const;
    bool canRetuneSpindle() const;
    bool canTransfer() const;
    bool canTestJog() const;
    QVariantMap jogLimits() const;
    void startTransfer();
    void nextRecord();
    void readConfig(QJsonObject reply, bool commit);
    QString archivePath(int rev) const;
    void updatePending();
    void touchCommand(QString name,QJsonObject data);
    QString dir, message, error, readerError, cycle, stage="Waiting", beforePause;
    QJsonObject settings=defaults(), status, positions;
    QTcpSocket socket;
    QSerialPort reader;
    QTimer jogTimer, watchdog, scanTimer, calculationTimer;
    QElapsedTimer age, positionAge;
    bool airPageActive=false;
    bool canTestAir() const;
    QHash<int,QString> pending;
    QHash<int,QDeadlineTimer> deadlines;
    QJsonObject jog;
    QString spindleMessage;
    bool jogStopConfirmed=false;
    QByteArray buffer;
    bool discard=false, active=true, initialized=false, hold=false, matched=false;
    int page=0, nextId=0, revision=0, load=0, step=0;
    Stick stick;
    QList<QJsonObject> steps;
    bool live() const;
    bool idle(bool allowStoppedJog=false) const;
    bool ready() const;
    bool busy() const;
    bool editable() const;
    bool apply(QJsonObject data, bool write);
    void connectServer();
    void offline(QString reason);
    void receive();
    void eventLine(QJsonObject data);
    void finish(QString name, QJsonObject reply);
    void send(QString name, QJsonObject data={});
    void notify(QString text);
    void advance();
    void calculate();
    void failCycle(QString reason);
    bool log(QString outcome);
};
