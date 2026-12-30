#include "machine_draft.h"
#include "clearcore_monitor.h"
#include <QTcpServer>
#include "station.h"
#include <QtTest>
#include <QQuickWindow>
#include <QQuickItem>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQmlComponent>
#include <QQuickStyle>
#include <QTemporaryDir>
#include <QProcess>

// Repeater delegates belong to the visual item tree.
static QQuickItem *visualItem(QQuickItem *root, const QString &name) {
    if (root->objectName()==name) return root;
    for (auto *child:root->childItems())
        if (auto *found=visualItem(child,name)) return found;
    return nullptr;
}

class TouchTest : public QObject {
    Q_OBJECT
private slots:
    void operatorWorkflow() {
        QQuickStyle::setStyle("Basic");
        QTemporaryDir dir;
        QProcess sim;
        sim.setProcessChannelMode(QProcess::MergedChannels);
        sim.start("python3",{"-m","simulator","--port","0"});
        QVERIFY(sim.waitForReadyRead(5000));
        auto port=sim.readLine().trimmed().split(':').last().toInt();
        QVERIFY(port>0);
        auto settings=defaults();
        settings["simulator"]=QJsonObject{{"host","127.0.0.1"},{"port",port}};
        QFile file(dir.filePath("settings.json"));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(QJsonDocument(settings).toJson());
        file.close();
        const auto copy=dir.filePath("machine-config.jsonc");
        QVERIFY(QFile::copy(LPM_MACHINE_DRAFT,copy));
        MachineDraft machine(copy);
        Station station(dir.path(),&machine);
        QQmlApplicationEngine engine;
        engine.rootContext()->setContextProperty("machineDraft",&machine);
        engine.rootContext()->setContextProperty("station",&station);
        engine.load(QUrl("qrc:/Main.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto window=qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(QTest::qWaitForWindowExposed(window));
        auto tap=[&](int x,int y){
            QTest::mouseClick(window,Qt::LeftButton,Qt::NoModifier,QPoint(x,y));
            QTest::qWait(80);
        };
        auto capture=[&](QString name) {
            auto folder=qEnvironmentVariable("LPM_TEST_IMAGES");
            if (!folder.isEmpty()) QVERIFY(window->grabWindow().save(folder+"/"+name+".png"));
        };
        QTRY_VERIFY(station.view()["canStart"].toBool());
        QTest::qWait(100);
        tap(1130,140);
        auto headerPause=window->findChild<QQuickItem*>("headerPause");
        auto headerResume=window->findChild<QQuickItem*>("headerResume");
        QVERIFY(headerPause && headerResume);
        QTRY_VERIFY(headerPause->isEnabled() && headerPause->isVisible());
        tap(1130,140);
        QTRY_VERIFY(headerResume->isEnabled() && headerResume->isVisible());
        auto resumePoint=headerResume->mapToScene(QPointF(90,40));
        tap(resumePoint.x(),resumePoint.y());
        QTRY_VERIFY(station.view()["ready"].toBool());
        QTest::qWait(100);
        capture("qt-home");
        auto screen=QTest::createTouchDevice();
        for (QSize size:{QSize(1024,640),QSize(1366,768),QSize(1280,800)}) {
            window->resize(size);
            QTest::qWait(80);
            double scale=qMin(window->width()/1280.,window->height()/800.);
            QPoint pos(window->width()/2-360*scale,window->height()/2+150*scale);
            QTest::touchEvent(window,screen).press(0,pos,window);
            QTest::touchEvent(window,screen).release(0,pos,window);
            QTRY_COMPARE(window->property("page").toInt(),3);
            auto button=window->findChild<QQuickItem*>("commissionTab");
            QVERIFY(button);
            auto rect=button->mapRectToScene(button->boundingRect());
            QVERIFY(rect.height()>=64 && rect.right()<=window->width());
            tap(rect.center().x(),rect.center().y());
            QVERIFY(button->property("text").toString()=="Axis readings");
            if (size.width()!=1280) window->setProperty("page",0);
        }
        capture("qt-commissioning");
        tap(352,650);
        auto monitor=window->findChild<QQuickWindow*>("diagnosticsMonitor");
        QVERIFY(monitor);
        QTRY_VERIFY(monitor->isVisible());
        tap(1110,142);
        tap(280,316);
        QCOMPARE(window->property("page").toInt(),1);
        auto buttonRects=[&]() {
            QList<QRectF> rects;
            for (auto name:{"sampleRow","cycleRow"}) {
                auto row=window->findChild<QQuickItem*>(name);
                if (!row) continue;
                for (auto item:row->childItems()) {
                    if (item->isVisible() && item->property("text").isValid())
                        rects.append(item->mapRectToScene(item->boundingRect()));
                }
            }
            return rects;
        };
        const auto idleRects=buttonRects();
        QCOMPARE(idleRects.size(),7);
        auto preview=window->findChild<QQuickItem*>("linealPreview");
        auto stock=window->findChild<QQuickItem*>("stockPreview");
        QVERIFY(preview && stock && !stock->isVisible());
        auto tip=[&]{return preview->property("leadingX").toDouble();};
        tap(550,550);
        QCOMPARE(buttonRects(),idleRects);
        QTRY_VERIFY(stock->isVisible());
        QVERIFY(stock->property("leadOffset").toDouble()>0);
        QVERIFY(stock->property("tailOffset").toDouble()<0);
        const double entering=tip();
        QTRY_VERIFY(tip()>entering+100);
        QTRY_COMPARE(station.view()["stage"].toString(),"Drilling");
        QTRY_COMPARE(station.view()["s"].toMap()["state"].toString(),"drill");
        QTRY_VERIFY(station.view()["s"].toMap()["linealMotion"].toMap()["velocityMmPerSec"].toDouble()<0);
        const double reversing=tip();
        QTRY_VERIFY(tip()<reversing-120);
        capture("qt-live");
        QCOMPARE(buttonRects(),idleRects);
        QVERIFY(monitor->isVisible());
        QVERIFY(monitor->property("snapshot").toMap()["running"].toBool());
        auto folder=qEnvironmentVariable("LPM_TEST_IMAGES");
        if (!folder.isEmpty()) QVERIFY(monitor->grabWindow().save(folder+"/qt-monitor.png"));
        auto monitorPause=monitor->findChild<QQuickItem*>("monitorPause");
        QVERIFY(monitorPause && monitorPause->isEnabled());
        auto pauseButton=window->findChild<QObject*>("pauseButton");
        QVERIFY(pauseButton);
        QCOMPARE(pauseButton->property("text").toString(),"Pause");
        QTest::mouseClick(window,Qt::LeftButton,Qt::NoModifier,QPoint(145,650));
        QCOMPARE(pauseButton->property("text").toString(),"Pausing...");
        QVERIFY(!pauseButton->property("enabled").toBool());
        QCOMPARE(buttonRects(),idleRects);
        QCOMPARE(station.view()["count"].toInt(),6);
        auto spindle=window->findChild<QQuickItem*>("previewSpindle");
        QVERIFY(spindle);
        QTRY_VERIFY_WITH_TIMEOUT(preview->property("tipZ").toDouble()>14,6000);
        QVERIFY(spindle->isVisible());
        QCOMPARE(spindle->property("number").toInt(),1);
        QVERIFY(spindle->y()<preview->property("bed").toDouble());
        capture("qt-feed");
        QTRY_COMPARE_WITH_TIMEOUT(pauseButton->property("text").toString(),"Paused",7000);
        QCOMPARE(station.view()["step"].toInt(),1);
        QTRY_VERIFY(station.view()["resume"].toBool());
        QTest::qWait(60);
        QCOMPARE(buttonRects(),idleRects);
        QCOMPARE(tip(),250.);
        QCOMPARE(preview->property("tipZ").toDouble(),5.);
        const double scale=preview->property("px").toDouble();
        QCOMPARE(stock->width(),2000*scale);
        QCOMPARE(stock->x()+stock->width()-250*scale,preview->width()/2);
        capture("qt-paused");
        tap(490,650);
        QTRY_COMPARE(pauseButton->property("text").toString(),"Pause");
        QTRY_VERIFY(tip()>850);
        capture("qt-advance");
        QTRY_COMPARE_WITH_TIMEOUT(station.view()["stage"].toString(),"Finished",25000);
        QVERIFY(!spindle->isVisible());
        QVERIFY(!stock->isVisible());
        QTRY_VERIFY(station.view()["ready"].toBool());
        QCOMPARE(buttonRects(),idleRects);
        tap(1040,550);
        QTRY_COMPARE(station.view()["stage"].toString(),"Miscut");
        QTRY_VERIFY(station.view()["loaded"].toBool());
        QVERIFY(stock->property("leadOffset").toDouble()<0);
        QVERIFY(stock->property("tailOffset").toDouble()>0);
        QCOMPARE(stock->width(),2000*scale);  // Measured stock, 2010 mm label.
        QTest::qWait(160);
        capture("qt-miscut");
        QCOMPARE(buttonRects(),idleRects);
        tap(1080,650);
        QCOMPARE(buttonRects(),idleRects);
        QTRY_COMPARE(station.view()["stage"].toString(),"Ejected");
        QTRY_VERIFY(station.view()["ready"].toBool());
        QCOMPARE(buttonRects(),idleRects);
        tap(1110,142);
        tap(925,330);
        QCOMPARE(window->property("page").toInt(),2);
        auto slider=window->findChild<QQuickItem*>("jogSpeedSlider");
        QVERIFY(slider);
        auto point=slider->mapToScene(QPointF(slider->width()*.75,slider->height()/2));
        tap(point.x(),point.y());
        QVERIFY(window->property("jogSpeed").toInt()>30);
        capture("qt-manual");
        tap(400,245);
        QCOMPARE(window->property("manual").toInt(),1);
        auto rpmReadout=window->findChild<QQuickItem*>("selectedSpindleRpm");
        QVERIFY(rpmReadout);
        QCOMPARE(rpmReadout->property("text").toString(),QString("Actual — RPM"));
        station.command("spindle",{{"tool",1},{"rpm",9000},{"direction","cw"}});
        QTRY_COMPARE(rpmReadout->property("text").toString(),QString("Actual 9000 RPM"));
        auto speedEditor=window->findChild<QQuickItem*>("spindleSpeed");
        QVERIFY(speedEditor && speedEditor->isEnabled());
        const auto speedCenter=speedEditor->mapToScene(speedEditor->boundingRect().center()).toPoint();
        tap(speedCenter.x(),speedCenter.y());
        QCOMPARE(window->property("editing").toString(),QString("Speed · RPM"));
        QVERIFY(window->setProperty("keyValue","8000"));
        tap(790,650); // Apply while the selected spindle is running.
        QTRY_COMPARE(rpmReadout->property("text").toString(),QString("Actual 8000 RPM"));
        station.command("spindle",{{"tool",1},{"rpm",0}});
        QTRY_COMPARE(rpmReadout->property("text").toString(),QString("Actual — RPM"));
        QTRY_VERIFY(station.view()["idle"].toBool());
        capture("qt-spindle-test");
        tap(640,245);
        QCOMPARE(window->property("manual").toInt(),2);
        auto pulse=window->findChild<QQuickItem*>("startPulse");
        QVERIFY(pulse && pulse->isEnabled());
        capture("qt-mast");
        tap(875,245);
        QCOMPARE(window->property("manual").toInt(),3);
        capture("qt-touch-off");
        tap(1110,245);
        QCOMPARE(window->property("manual").toInt(),4);
        auto airState=[&]{return station.view()["s"].toMap()["pneumaticTest"].toList();};
        QTRY_COMPARE(airState().size(),9);
        auto toggle=[&](int output){
            auto item=visualItem(window->contentItem(),"pneumatic"+QString::number(output));
            QVERIFY(item);
            QTRY_VERIFY(item->isEnabled());
            auto center=item->mapToScene(item->boundingRect().center());
            tap(center.x(),center.y());
        };
        auto clamp3=visualItem(window->contentItem(),"pneumatic3");
        QVERIFY(clamp3);
        QTRY_VERIFY(clamp3->isEnabled());
        auto clamp3Center=clamp3->mapToScene(clamp3->boundingRect().center()).toPoint();
        QTest::touchEvent(window,screen).press(0,clamp3Center,window);
        QTest::touchEvent(window,screen).release(0,clamp3Center,window);
        QTRY_VERIFY(airState().value(2).toBool());
        QTest::qWait(3300);
        QVERIFY(airState().value(2).toBool());
        toggle(3);
        QTRY_VERIFY(!airState().value(2).toBool());
        toggle(8);
        QTRY_VERIFY(airState().value(7).toBool());
        toggle(9);
        QTRY_VERIFY(airState().value(8).toBool());
        QTest::qWait(3300); // beyond one controller lease
        QVERIFY(airState().value(7).toBool() && airState().value(8).toBool());
        capture("qt-pneumatics");
        toggle(9);
        QTRY_VERIFY(!airState().value(8).toBool());
        tap(1070,590);
        QTRY_VERIFY(!airState().contains(true));
        toggle(1);
        QTRY_VERIFY(airState().value(0).toBool());
        tap(170,245);
        QTRY_VERIFY(!airState().contains(true) && !station.view()["busy"].toBool());
        auto jogButton=visualItem(window->contentItem(),"axisJog0");
        QVERIFY(jogButton);
        const auto jogCenter=jogButton->mapToScene(QPointF(jogButton->width()/2,jogButton->height()/2)).toPoint();
        const auto outsideJog=jogButton->mapToScene(QPointF(jogButton->width()+10,jogButton->height()/2)).toPoint();
        QTest::touchEvent(window,screen).press(0,jogCenter,window);
        QTRY_COMPARE(station.view()["s"].toMap()["state"].toString(),"jogStart");
        QTest::touchEvent(window,screen).move(0,outsideJog,window);
        QTRY_VERIFY(!station.view()["busy"].toBool());
        QTest::touchEvent(window,screen).move(0,jogCenter,window);
        QTest::qWait(200);
        QVERIFY(!station.view()["busy"].toBool());
        QTest::touchEvent(window,screen).release(0,jogCenter,window);
        QTest::mousePress(window,Qt::LeftButton,Qt::NoModifier,QPoint(592,457));
        QTest::qWait(650);
        QVERIFY(station.view()["busy"].toBool());
        QVERIFY(station.view()["canPause"].toBool());
        QVERIFY(!slider->isEnabled());
        station.command("pause");
        QTest::mouseRelease(window,Qt::LeftButton,Qt::NoModifier,QPoint(592,457));
        QTRY_VERIFY(station.view()["resume"].toBool());
        station.command("resume");
        QTRY_VERIFY(!station.view()["busy"].toBool());
        tap(1110,142);
        tap(940,560);
        QCOMPARE(window->property("page").toInt(),4);
        QVERIFY(monitor->isVisible());
        monitor->close();
        capture("qt-hmi");
        tap(640,145);
        QCOMPARE(window->property("page").toInt(),5);
        capture("qt-controller");
        tap(975,297);
        tap(637,443);
        tap(790,650);
        QCOMPARE(machine.edits(),1);
        tap(448,646);
        QCOMPARE(machine.edits(),0);
        QCOMPARE(station.config()["lengthToleranceMm"].toDouble(),1.);
        tap(640,145);
        QCOMPARE(window->property("page").toInt(),4);
        tap(200,295);
        capture("qt-keypad");
        tap(637,443);  // 2
        tap(790,650);  // apply
        tap(220,390);  // toggle sash only
        tap(150,640);  // save
        QCOMPARE(station.config()["lengthToleranceMm"].toDouble(),2.);
        auto profiles=station.config()["profiles"].toMap();
        QCOMPARE(profiles["sash"].toMap()["enteringEnd"].toInt(),1);
        QCOMPARE(profiles["frame"].toMap()["enteringEnd"].toInt(),2);
        sim.terminate();
        sim.waitForFinished();
    }
    void clearcoreMonitor() {
        QTcpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost));
        ClearCoreMonitor receiver(QHostAddress::LocalHost,server.serverPort());
        MachineDraft machine(LPM_MACHINE_DRAFT);
        QQmlApplicationEngine engine;
        engine.rootContext()->setContextProperty("machineDraft",&machine);
        engine.rootContext()->setContextProperty("receiver",&receiver);
        engine.load(QUrl("qrc:/ClearCoreMonitor.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto window=qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(QTest::qWaitForWindowExposed(window));
        auto view=window->findChild<QQuickItem*>("linealPreview");
        QVERIFY(view);
        auto c1=visualItem(view,"clamp1"), b2=visualItem(view,"beam2");
        QVERIFY(c1 && b2 && b2->property("blocked").isNull());
        QTRY_VERIFY(server.hasPendingConnections());
        auto peer=server.nextPendingConnection();
        QByteArray frame=R"({"v":1,"type":"status","source":"clearcore","state":"idle","fault":null,"recoveryRequired":false,"estop":false,"clampCommandedDown":[true,false,null,true],"beamBlocked":[false,true,null]})";
        auto version=window->findChild<QObject*>("versionInfo");
        QVERIFY(version);
        auto identity=[&]{return version->property("text").toString();};
        peer->write(frame+"\n");
        QTRY_VERIFY(identity().contains("API   1"));
        QVERIFY(identity().contains("Firmware   unknown"));
        frame.replace("{\"v\":1,",R"({"v":1,"firmwareVersion":"1.2.3","firmwareBuild":"fixture-A","configSchemaVersion":2,)");
        peer->write(frame.left(43));
        QTest::qWait(50);
        QVERIFY(!identity().contains("fixture-A"));
        peer->write(frame.mid(43)+"\n");
        QTRY_VERIFY(identity().contains("fixture-A") && identity().contains("1.2.3") && identity().contains("Schema   2"));
        QTRY_COMPARE(b2->property("blocked"),QVariant(true));
        QCOMPARE(c1->y()+c1->height(),75.);
        QTest::qWait(100);
        const auto folder=qEnvironmentVariable("LPM_TEST_IMAGES");
        if (!folder.isEmpty()) QVERIFY(window->grabWindow().save(folder+"/qt-clearcore.png"));
        QTRY_VERIFY_WITH_TIMEOUT(receiver.status().isEmpty(),3500);
        QVERIFY(b2->property("blocked").isNull());
        QVERIFY(!identity().contains("fixture-A"));
        QCOMPARE(peer->bytesAvailable(),0);
        QTRY_COMPARE(peer->state(),QAbstractSocket::UnconnectedState);
        ClearCoreMonitor other(QHostAddress::LocalHost,server.serverPort());
        QTRY_VERIFY(server.hasPendingConnections());
        auto wrong=server.nextPendingConnection();
        wrong->write(frame.replace("clearcore","simulator")+"\n");
        QTRY_COMPARE(wrong->state(),QAbstractSocket::UnconnectedState);
        QVERIFY(other.status().isEmpty());
        QCOMPARE(wrong->bytesAvailable(),0);
    }
    void frontProjection() {
        QQmlEngine engine;
        QQmlComponent component(&engine,QUrl("qrc:/LinealPreview.qml"));
        MachineDraft machine(LPM_MACHINE_DRAFT);
        QVariantMap status{{"source","simulator"},{"state","idle"}};
        QVariantMap sample{{"online",true},{"running",true},{"s",status},{"profile","sash"},
            {"target",2000},{"actual",2000},{"holes",QVariantList{}},{"step",0},
            {"cuts",QVariantMap{{"leadingAngleDeg",-45},{"trailingAngleDeg",45}}},
            {"travel",QVariantMap{{"fromMm",2000},{"durationMs",0}}}};
        QQuickWindow window;
        window.resize(1128,148);
        QScopedPointer<QObject> item(component.createWithInitialProperties({
            {"width",1128},{"height",148},{"layoutData",machine.property("previewLayout")},
            {"snapshot",sample}}));
        auto view=qobject_cast<QQuickItem*>(item.data());
        QVERIFY2(view,qPrintable(component.errorString()));
        view->setParentItem(window.contentItem());
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        const double scale=view->property("px").toDouble(), bed=view->property("bed").toDouble();
        const int drives[]={-385,-131,123,376}, clamps[]={-265,-75,55,245};
        for (int i=0;i<4;++i) {
            auto drive=visualItem(view,"drive"+QString::number(i+1));
            auto wheel=visualItem(view,"clamp"+QString::number(i+1));
            QVERIFY(drive && wheel);
            QCOMPARE(drive->x()+drive->width()/2,view->width()/2+drives[i]*scale);
            QCOMPARE(drive->y()+drive->height()/2,bed+33*scale);
            QCOMPARE(wheel->mapToItem(view,QPointF(wheel->width()/2,0)).x(),view->width()/2+clamps[i]*scale);
        }
        auto c3=visualItem(view,"clamp3"), c4=visualItem(view,"clamp4");
        auto b1=visualItem(view,"beam1"), b2=visualItem(view,"beam2"), b3=visualItem(view,"beam3");
        QVERIFY(b1 && b2 && b3);
        // At a 45° trailing cut the upper beam is clear and lower beam blocked.
        QCOMPARE(b1->property("blocked"),QVariant(false));
        QCOMPARE(b2->property("blocked"),QVariant(false));
        QCOMPARE(b3->property("blocked"),QVariant(true));
        // C3 is just inside the top edge, but inside its 30 mm buffer too.
        QTRY_COMPARE(c3->y()+c3->height(),bed-75*scale);
        QTRY_COMPARE(c4->y()+c4->height(),bed-52*scale);
        QSignalSpy motion(c3,&QQuickItem::yChanged);
        sample["travel"]=QVariantMap{{"fromMm",1900},{"durationMs",0}};
        view->setProperty("snapshot",sample);
        QCOMPARE(c3->y()+c3->height(),bed-52*scale);
        QCOMPARE(motion.count(),1);
        // B2 stays above the 52 mm sash with Z zero at the roller tops.
        QCOMPARE(b2->property("blocked"),QVariant(false));
        // Reported values override the illustration, including unknown input.
        status["beamBlocked"]=QVariantList{true,QVariant(),false};
        status["clampCommandedDown"]=QVariantList{false,true,false,true};
        sample["s"]=status;
        view->setProperty("snapshot",sample);
        QCOMPARE(c3->y()+c3->height(),bed-75*scale);
        QCOMPARE(motion.count(),2);
        QCOMPARE(b1->property("blocked"),QVariant(true));
        QVERIFY(b2->property("blocked").isNull());
        QCOMPARE(b3->property("blocked"),QVariant(false));
        sample["online"]=false;
        view->setProperty("snapshot",sample);
        QVERIFY(b1->property("blocked").isNull());
    }
};
QTEST_MAIN(TouchTest)
#include "touch_test.moc"
