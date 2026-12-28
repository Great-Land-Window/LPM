#include "machine_draft.h"
#include "clearcore_monitor.h"
#include "station.h"
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickWindow>
#include <QQuickStyle>
#include <QDir>
#include <QTemporaryDir>
#include <QElapsedTimer>
#include <QLocalServer>
#include <QLocalSocket>
#include <QLockFile>
#include <QStandardPaths>
#include <QThread>
#include <memory>

int main(int argc,char **argv) {
    QGuiApplication app(argc,argv);
    app.setApplicationVersion(QStringLiteral(LPM_REV));
    QQuickStyle::setStyle("Basic");
    const auto args=app.arguments();
    const int preview=args.indexOf("--preview");
    MachineDraft machine(QDir::cleanPath(qEnvironmentVariable("LPM_MACHINE_CONFIG", LPM_MACHINE_DRAFT)));
    const int monitor=args.indexOf("--clearcore-monitor");
    const int physical=args.indexOf("--clearcore");
    const bool activateOnly=args.contains("--activate-simulator");
    QString mode;
    if (monitor>0) mode="monitor";
    else if (physical>0) mode="machine";
    else if (preview<0) mode="simulator";
    std::unique_ptr<QLockFile> instanceLock;
    QLocalServer activationServer;
    if (!mode.isEmpty()) {
        const auto runtime=QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
        if (runtime.isEmpty() || !QDir().mkpath(runtime)) {
            qWarning("Cannot access the LPM instance directory");
            return 1;
        }
        const auto socketPath=QDir(runtime).filePath("lpm-"+mode);
        instanceLock=std::make_unique<QLockFile>(socketPath+".lock");
        instanceLock->setStaleLockTime(0);
        QElapsedTimer startup;
        startup.start();
        while (activateOnly || !instanceLock->tryLock()) {
            if ((!activateOnly && instanceLock->error()!=QLockFile::LockFailedError) || startup.elapsed()>=5000) {
                qWarning("Cannot reach the running LPM instance");
                return 1;
            }
            QLocalSocket activation;
            activation.connectToServer(socketPath);
            if (activation.waitForConnected(100)) return 0;
            QThread::msleep(25);
        }
        // Only the lock owner can remove a socket left by an interrupted run.
        QLocalServer::removeServer(socketPath);
        activationServer.setSocketOptions(QLocalServer::UserAccessOption);
        if (!activationServer.listen(socketPath)) {
            qWarning() << "Cannot listen for LPM activation:" << activationServer.errorString();
            return 1;
        }
    }
    auto bindActivation=[&](QQuickWindow *window){
        QObject::connect(&activationServer,&QLocalServer::newConnection,window,[&activationServer,window]{
            while (auto *request=activationServer.nextPendingConnection()) {
                request->deleteLater();
                window->raise();
                window->requestActivate();
            }
        });
    };
    if (monitor>0) {
        QHostAddress address(args.value(monitor+1));
        if (address.protocol()!=QAbstractSocket::IPv4Protocol) {
            qWarning("Expected --clearcore-monitor <IPv4 address>");
            return 2;
        }
        ClearCoreMonitor receiver(address,5000);
        QQmlApplicationEngine engine;
        engine.rootContext()->setContextProperty("machineDraft",&machine);
        engine.rootContext()->setContextProperty("receiver",&receiver);
        engine.load(QUrl("qrc:/ClearCoreMonitor.qml"));
        if (engine.rootObjects().isEmpty()) return 1;
        auto window=qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        if (args.contains("--fullscreen")) window->showFullScreen();
        bindActivation(window);
        return app.exec();
    }
    QTemporaryDir tmp;
    QString dir=qEnvironmentVariable("XDG_CONFIG_HOME",QDir::homePath()+"/.config")+"/lpm";
    QHostAddress endpoint;
    if (physical>0) {
        if (!endpoint.setAddress(args.value(physical+1)) ||
            endpoint.protocol()!=QAbstractSocket::IPv4Protocol || preview>0) {
            qWarning("Expected --clearcore <IPv4 address>");
            return 2;
        }
    }
    Station station(preview>0?tmp.path():dir,&machine,endpoint);
    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty("machineDraft",&machine);
    engine.rootContext()->setContextProperty("station",&station);
    engine.load(QUrl("qrc:/Main.qml"));
    if (engine.rootObjects().isEmpty()) return 1;
    auto window=qobject_cast<QQuickWindow*>(engine.rootObjects().first());
    if (args.contains("--fullscreen")) window->showFullScreen();
    bindActivation(window);
    QObject::connect(&app,&QGuiApplication::applicationStateChanged,&station,
        [&](auto state){station.setActive(state==Qt::ApplicationActive);});
    QObject::connect(&app,&QGuiApplication::aboutToQuit,&station,&Station::stopJog);
    if (preview>0) {
        window->setProperty("page",args.value(preview+2).toInt());
        QTimer::singleShot(700,window,[&]{
            app.exit(window->grabWindow().save(args.value(preview+1))?0:1);
        });
    }
    return app.exec();
}
