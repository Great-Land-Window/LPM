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

int main(int argc,char **argv) {
    QGuiApplication app(argc,argv);
    app.setApplicationVersion(QStringLiteral(LPM_REV));
    QQuickStyle::setStyle("Basic");
    const auto args=app.arguments();
    const int preview=args.indexOf("--preview");
    MachineDraft machine(QDir::cleanPath(qEnvironmentVariable("LPM_MACHINE_CONFIG", LPM_MACHINE_DRAFT)));
    const int monitor=args.indexOf("--clearcore-monitor");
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
        if (args.contains("--fullscreen")) qobject_cast<QQuickWindow*>(engine.rootObjects().first())->showFullScreen();
        return app.exec();
    }
    QTemporaryDir tmp;
    QString dir=qEnvironmentVariable("XDG_CONFIG_HOME",QDir::homePath()+"/.config")+"/lpm";
    const int physical=args.indexOf("--clearcore");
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
