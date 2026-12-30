import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ApplicationWindow {
    component JogHoldButton: TapButton {
        id: holdButton
        property bool canStart: false
        signal jogPressed()
        signal jogReleased()
        enabled: holdArea.pressed || canStart
        down: holdArea.pressed && !holdArea.ended
        MouseArea {
            id: holdArea
            anchors.fill: parent
            preventStealing: true
            property bool ended: true

            function endHold() {
                if (ended) return
                ended = true
                holdButton.jogReleased()
            }

            onPressed: {
                if (!holdButton.canStart) return
                ended = false
                holdButton.jogPressed()
            }
            onPositionChanged: point => {
                if (point.x < 0 || point.y < 0 || point.x >= width || point.y >= height)
                    endHold()
            }
            onReleased: endHold()
            onCanceled: endHold()
            onVisibleChanged: if (!visible) endHold()
        }
    }

    id: root
    visible: true
    width: 1280
    height: 800
    title: "LPM • "+v.peer
    color: "#edf3f4"
    Monitor {
        id: monitor
        snapshot: root.v
        transientParent: root
    }
    onClosing: { station.stopJog(); station.stopPneumatics(); monitor.close() }
    function askForAction(name) {
        if (!v.physical) {station.command(name);return}
        confirmAction.action=name
        confirmAction.open()
    }
    Popup {
        id:confirmAction
        property string action
        modal:true; anchors.centerIn:Overlay.overlay
        width:680; height:228; padding:24
        Column {
            spacing:16
            Display {text:confirmAction.action==="start"?"Start the controller?":"Acknowledge and recover?";font.bold:true}
            Display {text:"Servos may move. Verify clearance and the cause of any fault.";font.pixelSize:20}
            Row {
                spacing:20
                TapButton {text:"Back";onClicked:confirmAction.close()}
                TapButton {
                    text:"Confirm";warning:true
                    enabled:v.online && !v.recovering && (confirmAction.action==="start"?v.canStart:fault&&!s.estop&&!v.busy)
                    onClicked:{confirmAction.close();station.command(confirmAction.action)}
                }
            }
        }
    }
    onActiveChanged: if (!active) { station.stopJog(); station.stopPneumatics() }
    property int page: 0
    property var v: station.view
    property var s: v.s
    onVChanged: {
        if (pad && pad.visible && (pad.spindleSpeedEdit ? !v.canRetuneSpindle : v.canPause))
            pad.close()
        if (v.localStartupJog) {
            if (axis==="x" && !v.jogLimits.x) axis="y"
            if (!manualTabAvailable(manual)) manual=0
        }
    }
    property var cfg: station.config
    property bool fault: v.online && (s.estop || !!s.fault || !!s.recoveryRequired)
    property bool startNeeded: v.online && (!v.initialized || !s.homed) && !v.loaded
    function manualTabAvailable(index) {
        return !v.localStartupJog || index===0 ||
               (index===1 && !!v.features.localSpindleTest) ||
               (index===4 && !!v.features.pneumaticTest)
    }
    property string axis: "x"
    property int tool: 1
    property int manual: 0
    property real moveMm: 10
    property real rpm: 9000
    property real beep: 250
    property real jogSpeed: 10
    readonly property real jogMax: v.jogLimits[axis] || 0
    property string channel:"yellow"
    property int pulseOn:250
    property int pulseOff:750
    property int pulseCount:3
    onJogMaxChanged: if (jogMax>0 && jogSpeed>jogMax) jogSpeed=jogMax
    property var draft: JSON.parse(JSON.stringify(cfg))
    property string editing
    property string keyValue
    property var setter
    function edit(label, value, fn, spindleSpeedEdit=false) {
        if (v.pausing || (spindleSpeedEdit ? !v.canRetuneSpindle : v.canPause)) return
        pad.spindleSpeedEdit=spindleSpeedEdit
        editing=label; keyValue=String(value); setter=fn; pad.open()
    }
    function phaseText(value) {
        if (!value) return "Waiting"
        let spaced=String(value).replace(/([a-z])([A-Z])/g,"$1 $2")
        return spaced.charAt(0).toUpperCase()+spaced.slice(1)
    }
    function mm(value) { return value==null ? "—" : Number(value).toFixed(1) }
    function resetDraft() { draft=JSON.parse(JSON.stringify(station.config)) }
    function changeDraft(section,key,value) {
        let obj=JSON.parse(JSON.stringify(draft))
        if(section) obj[section][key]=value
        else obj[key]=value
        draft=obj
    }
    property bool switchingSettings: false
    onPageChanged: {
        station.setPage(page)
        if(page===4 && !switchingSettings) resetDraft()
        if(page===5 && !machineDraft.edits) machineDraft.reload()
        switchingSettings=false
    }
    Connections {
        target: station
        function onProduction() { root.page=1 }
        function onConfigured() { root.resetDraft() }
    }
    Item {
        id: panel
        width: 1280; height: 800
        anchors.centerIn: parent
        scale: Math.min(root.width/width,root.height/height)
        Rectangle {
            width: 1280; height: 82
            color: fault ? "#8b2f22" : "#102f3c"
            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 46; anchors.rightMargin: 46
                spacing: 38
                Display { text: "LPM"; color:"white"; font.bold:true; font.letterSpacing:3; font.pixelSize:31 }
                Display {
                    text: (v.online?"●  ":"○  ")+(v.physical?"ClearCore · ":"")+v.peer+(v.online?" online":" offline")
                    color: v.online ? "#92f1d7" : "#ffd18e"
                    font.bold:true; Layout.fillWidth:true
                }
                Display { text: !v.online ? "E-stop unknown" : s.estop ? "E-STOP ACTIVE" : "E-stop clear"; color:"white" }
                Display { text: !v.online ? "No data" : s.fault || "No faults"; color:"white"; Layout.maximumWidth:290 }
                Display { text: !v.online ? "Spindles —" : s.activeTool ? "Spindle "+s.activeTool+" on" : "Spindles off"; color:"white" }
            }
        }
        RowLayout {
            x:46; y:99; width:1188; height:86; spacing:18
            Display {
                text:["Choose a mode","Production","Manual","Diagnostics","HMI settings","Controller settings"][page]
                font.bold:true; font.pixelSize:44; Layout.fillWidth:true
            }
            Item {
                visible:page!==1
                Layout.preferredWidth:180; Layout.preferredHeight:82
                TapButton {
                    anchors.fill:parent
                    objectName:"headerResume"
                    visible:v.resume || v.stage.startsWith("Paused")
                    enabled:v.resume; primary:true; text:"Resume"
                    onClicked:station.command("resume")
                }
            }
            TapButton {
                visible: page>=4
                Layout.preferredWidth: 260
                text: page===4 ? "Controller settings"+(machineDraft.edits?" *":"") : "HMI settings"
                onClicked: {switchingSettings=true; page=page===4?5:4}
            }
            Display { visible:page<4; text:v.recovering?"Servo recovery":v.online ? phaseText(s.phase || s.state) : "Waiting for TCP"; color:"#496371"; font.pixelSize:21 }
            // Reserve the startup slot so the settings switch never moves.
            Item {
                Layout.preferredWidth: 208
                Layout.preferredHeight: 82
                TapButton {
                    anchors.fill: parent
                    visible: !headerPause.visible && (fault || startNeeded || (!v.initialized && v.loaded))
                    text:fault?"Acknowledge":v.busy?"Busy…":v.machineMode?"Startup":"Start simulator"
                    primary:true; enabled:fault ? !s.estop && !v.busy : v.canStart
                    onClicked: root.askForAction(fault?"acknowledge":"start")
                }
                TapButton {
                    id:headerPause
                    objectName:"headerPause"
                    anchors.fill:parent
                    visible:page!==1 && (v.canPause || v.pausing || v.stage.startsWith("Paused"))
                    text:v.pausing?"Pausing...":v.canPause?"Pause":"Paused"
                    enabled:v.canPause
                    onPressed:station.command("pause")
                }
            }
            TapButton {
                visible:page!==0 || root.visibility===Window.FullScreen
                text:page===0?"Windowed":"‹  Home"
                onClicked:{if(page===0) root.showNormal(); else page=0}
            }
        }
        Loader {
            x:46; y:206; width:1188; height:485
            sourceComponent: [home,production,manualView,diagnostics,settings,controllerSettings][page]
        }
        RowLayout {
            x:46; y:708; width:1188; height:78; spacing:24
            Display {
                text:fault?"Recovery required":v.ready?"Ready to scan":v.running?v.stage:
                      page>1?"Scanner inactive":v.loaded?"Stick loaded":"Scanner inactive"
                color:fault?"#a43a22":v.ready?"#006b60":"#183845"
                font.bold:true; Layout.maximumWidth:310
            }
            Rectangle {width:2;height:34;color:"#bbced3"}
            Display {
                Layout.fillWidth:true; font.pixelSize:21
                color:v.error || fault ? "#a43a22":"#46616f"
                text:v.recovering?"Servo recovery • possible motion • wait for controller":v.retry ? v.message :
                     page===5 && !fault ? (v.message || machineDraft.notice) : v.error || (fault ? "Clear the cause, acknowledge and check startup." :
                     !v.online ? (v.physical?"Waiting for ClearCore at "+v.peer:"Start python3 -m simulator on 127.0.0.1:"+cfg.simulator.port) :
                     v.message || (v.ready ? (page===0?"A valid scan opens Production and starts the rollers.":"Scan one label to start loading.") :
                     v.loaded && !v.running ? "Open Production to eject tracked stock." :
                     v.running ? v.name+"  ·  "+v.step+" / "+v.count+" steps complete" : v.reader))
            }
            TapButton { visible: v.running && page!==1; text:"View cycle"; primary:true; onClicked:page=1 }
            Display { visible: !v.running || page===1; text:v.localStartupJog?"Local machine testing":v.physical?"CLEARCORE":"TEST DATA"; color:"#815213";font.bold:true;font.pixelSize:18 }
        }
    }

    Component {
        id: home
        GridLayout {
            columns:2; rowSpacing:20; columnSpacing:20
            Repeater {
                model:4
                TapButton {
                    Layout.fillHeight:true; Layout.fillWidth:true
                    Layout.preferredWidth:575
                    text:["Production","Manual","Diagnostics","Settings"][index]
                    caption:[v.running?"View the current stick":"Scan and process sticks",v.localStartupJog?(v.jogLimits.x>0?"Hold to jog X, Y or Z":"Hold to jog Y or Z"):"Move axes and test tools","See readings and faults","HMI and controller"][index]
                    mark:["◎","✥","∿","≡"][index]
                    primary:index===0
                    enabled:!v.localStartupJog || index!==0
                    onClicked:page=index+1
                }
            }
        }
    }
    component Card: Rectangle {
        color:"white"; radius:16; border.color:"#c4d5d9"
    }
    Component {
        id: production
        ColumnLayout {
            spacing:14
            Card {
                Layout.fillWidth:true; Layout.fillHeight:true
                RowLayout {
                    x:30; y:10; width:1128; height:46; spacing:22
                    Display {
                        font.pixelSize:35; font.bold:true; Layout.fillWidth:true
                        text:v.running || v.id ? v.stage : v.loaded ? "Tracked stock • no active job" :
                             v.machineMode?"Controller telemetry":v.ready?"Scan the stick label": "Waiting for simulator readiness"
                    }
                    Display {
                        text:v.id ? v.id+"  ·  "+v.name+"  /  "+v.profile+"  /  end "+v.end+" first" : "TILT-TURN    /    SASH + FRAME"
                        Layout.maximumWidth:600; font.pixelSize:21; color:"#006b60"; font.bold:true
                    }
                }
                Display {
                    x:30; y:57; width:1128; height:30; font.pixelSize:21
                    text:v.target ? "Target   "+mm(v.target)+" mm      Measured   "+(v.actual?mm(v.actual):"—")+" mm      Δ   "+(v.actual?mm(v.actual-v.target):"—")+" mm      Tolerance   ±"+cfg.lengthToleranceMm+" mm" :
                         "A valid scan starts slow feed. Insert one stick for measurement."
                }
                LinealPreview {
                    x:30; y:94; width:1128; height:148
                    snapshot:v; layoutData:machineDraft.previewLayout
                }
                RowLayout {
                    x:30; y:248; width:1128; height:35
                    Display {
                        Layout.fillWidth:true; font.pixelSize:20; font.bold:true
                        text:v.count ? v.step+" of "+v.count+" drilling steps complete" : "Reader   ·   "+v.reader
                    }
                    Display {
                        font.pixelSize:19; color:"#506977"
                        text:v.retry?"Resume will restart feed wheels":v.machineMode?"Sample jobs disabled with a machine configuration":v.running ? (v.stage==="Miscut" ? "Press Eject to remove the undrilled stick." :
                             v.step<v.count ? (v.stage.startsWith("Paused")?"Next hole X   ":"Hole X   ")+mm(v.holes[v.step])+" mm from leading tip" :
                             phaseText(s.phase || v.stage)) : "Sample labels expect 2,000 mm stock. The miscut sample expects 2,010 mm."
                    }
                }
            }
            // Keep every touch target mounted, including during transitions.
            RowLayout {
                objectName: "sampleRow"
                Layout.fillWidth: true
                spacing: 15
                Repeater {
                    model:["Sample sash","Sample frame","Sample miscut"]
                    TapButton {
                        Layout.fillWidth:true; text:modelData; enabled:v.ready;primary:index===0 && enabled
                        onClicked:station.scan("LPM1,00"+(index+1)+",Demo,E,"+(index===1?"frame":"sash")+",TT,L,RH,"+(index===2?"2010":"2000")+",45,45;",true)
                    }
                }
            }
            RowLayout {
                objectName: "cycleRow"
                Layout.fillWidth: true
                spacing: 16
                TapButton {
                    id: pauseButton
                    Layout.fillWidth: true
                    objectName: "pauseButton"
                    readonly property bool paused: v.stage.startsWith("Paused")
                    text: paused ? "Paused" : v.stage==="Pausing..." ? "Pausing..." : "Pause"
                    enabled: v.canPause
                    opacity: enabled || v.hold ? 1 : 0.48
                    ink: v.hold ? "#8b5214" : "#133447"
                    onPressed: station.command("pause")
                }
                TapButton {
                    Layout.fillWidth: true
                    text: "Resume"
                    enabled: v.resume
                    primary: enabled
                    onClicked: station.command("resume")
                }
                TapButton {
                    Layout.fillWidth: true
                    text: "Cancel cycle"
                    enabled: v.online && v.running && !v.cancelling && v.stage!=="Miscut"
                    warning: enabled
                    onClicked: station.command("cancel")
                }
                TapButton {
                    Layout.fillWidth: true
                    text: "Eject"
                    enabled: v.controls && !v.touch.active && v.loaded && !v.busy && (!v.running || v.hold || v.stage==="Miscut")
                    primary: enabled
                    onClicked: station.command("eject")
                }
            }
        }
    }
    Component {
        id: diagnostics
        ColumnLayout {
            id:diag
            property bool commissioning:false
            spacing:14
            Card {
                Layout.fillWidth:true; Layout.fillHeight:true
                Commissioning {
                    x:28;y:22;width:1100;height:330; visible:diag.commissioning
                    s:root.s
                    reader:"Scanner   "+v.reader+"      •      "+(cfg.scanner.device||"No serial port selected")
                    approval:!v.configKnown?"Approval unknown":v.commissioned?"Commissioned":"Uncommissioned"
                }
                Column {
                    visible:!diag.commissioning
                    x:28; y:22; spacing:15
                    Repeater {
                        model:["","x","y","z"]
                        Row {
                            property var a: s.axes ? s.axes[modelData] : null
                            spacing:10
                            Display {width:190;text:index?modelData.toUpperCase():"Axis";font.bold:true}
                            Display {width:300;text:index?(a?a.state:"—"):"Motor state"}
                            Display {width:320;text:index?mm(v.pos.commandedMm ? v.pos.commandedMm[modelData] : a?a.positionMm:null):"Commanded (mm)"}
                            Display {width:280;text:index?mm(a?a.torquePct:null):"Torque (% peak)"}
                        }
                    }
                    Display {text:"Manifold   "+mm(s.pressurePsi)+" psi         RPM   "+[0,1,2].map(i=>s.spindleRpm && s.spindleRpm[i]!=null?s.spindleRpm[i]:"—").join("    /    ")}
                    Display {
                        property var line:v.pos.lineal || s.lineal || ({})
                        text:"Leading X   "+mm(line.leadingXmm)+" mm       Trailing X   "+mm(line.trailingXmm)+" mm       Length   "+mm(line.measuredLengthMm)+" mm"
                    }
                    Display {text:"Load   "+(s.loadId || "—")+"       Configuration   "+(s.configuredRevision || "—")+"       Homed   "+(v.online?(s.homed?"Yes":"No"):"—")+"       Reader   "+v.reader; width:1110;font.pixelSize:20}
                }
            }
            RowLayout {
                TapButton {text:"Get position";enabled:v.online;primary:true;onClicked:station.command("getPosition")}
                TapButton {
                    text:monitor.visible?"Hide monitor":"Pop out ↗"
                    primary:true
                    onClicked: {
                        if(monitor.visible) monitor.hide()
                        else monitor.show()
                    }
                }
                TapButton {objectName:"commissionTab";text:diag.commissioning?"Axis readings":"Commissioning";primary:diag.commissioning;onClicked:diag.commissioning=!diag.commissioning}
                TapButton {text:"Acknowledge";enabled:fault&&!s.estop;onClicked:root.askForAction("acknowledge")}
                TapButton {text:"Eject";enabled:v.controls&&!v.touch.active&&v.loaded&&!v.running&&!v.busy;onClicked:station.command("eject")}
            }
        }
    }
    Component {
        id: manualView
        ColumnLayout {
            spacing:15
            RowLayout {
                spacing:15
                Repeater {
                    model:["Axes","Spindle test","Lights & beep","Tool touch-off","Pneumatics"]
                    TapButton {Layout.fillWidth:true;text:modelData;primary:manual===index;enabled:manualTabAvailable(index);onClicked:{station.stopJog();if (manual===4 && index!==4) station.stopPneumatics();manual=index}}
                }
            }
            Card {
                Layout.fillWidth:true; Layout.fillHeight:true
                property bool available:v.controls && v.idle && v.initialized && !v.running && !v.loaded && !v.touch.active
                id: manualCard
                Column {
                    id: air
                    visible:manual===4
                    x:24; y:18; width:parent.width-48; spacing:14
                    property var outputs: v.online && v.features.pneumaticTest && s.pneumaticTest || []
                    Row {
                        width:parent.width
                        Display {width:parent.width-340; font.pixelSize:21
                            text:!v.online?"Offline":!v.features.pneumaticTest?"Controller does not support pneumatic testing":
                                !v.canTestAir && !v.busy?"Unavailable · check machine state and clear stock":"Commanded outputs · tap to toggle"
                        }
                        Display {width:340; horizontalAlignment:Text.AlignRight; font.pixelSize:21
                            text:s.pressurePsi!=null ? "Manifold   "+mm(s.pressurePsi)+" psi" :
                                s.diagnostics && s.diagnostics.pressureMv!=null ? "Pressure input   "+s.diagnostics.pressureMv+" mV" : "Pressure unavailable"}
                    }
                    GridLayout {
                        columns:4; columnSpacing:14; rowSpacing:14
                        Repeater {
                            model:9
                            TapButton {
                                objectName:"pneumatic"+(index+1)
                                Layout.preferredWidth:(air.width-42)/4
                                property var level:air.outputs[index]
                                text:(index===8?"Air burst":"Clamp "+(index+1))+"    "+(level==null?"—":level?"ON":"OFF")
                                primary:level===true
                                enabled:v.canTestAir && level!=null
                                onClicked:station.togglePneumatic(index+1)
                            }
                        }
                        Display {Layout.columnSpan:2;Layout.fillWidth:true;Layout.preferredHeight:82;horizontalAlignment:Text.AlignHCenter
                            font.pixelSize:20; text:"Leaving this page turns all tests off."}
                        TapButton {Layout.preferredWidth:(air.width-42)/4;text:"All off";warning:true
                            enabled:v.online && !!v.features.pneumaticTest
                            onClicked:station.stopPneumatics()}
                    }
                }
                Column {
                    visible:manual===0; x:24;y:22;spacing:17
                    Row {
                        spacing:15
                        Repeater {
                            model:["x","y","z"]
                            TapButton {
                                text:modelData.toUpperCase()+"    "+mm(s.commandedMm ? s.commandedMm[modelData] : null)
                                primary:axis===modelData; enabled:!v.busy && (!v.localStartupJog || v.jogLimits[modelData]>0)
                                onClicked:axis=modelData
                            }
                        }
                        TapButton { text:"Cancel move";warning:true;enabled:v.busy&&!v.running;onClicked:station.command("cancel") }
                    }
                    Row {
                        spacing:15
                        Display {width:208;height:82;text:"Jog   "+jogSpeed+" mm/s";font.bold:true;horizontalAlignment:Text.AlignHCenter}
                        Repeater {
                            model:["Hold to jog −","Hold to jog +"]
                            JogHoldButton {
                                objectName:"axisJog"+index
                                text:modelData; primary:true
                                canStart:v.canJog && jogSpeed>0 && jogSpeed<=jogMax
                                onJogPressed:station.command("jogStart",{axis:axis,velocityMmPerSec:jogSpeed*(index?1:-1)})
                                onJogReleased:station.stopJog()
                            }
                        }
                        Repeater {
                            model:["leading","trailing"]
                            TapButton {text:"Find "+modelData;enabled:v.controls&&v.initialized&&v.idle&&v.loaded&&!v.running&&!v.touch.active&&!s.activeTool;onClicked:station.command("findEnd",{end:modelData})}
                        }
                    }
                    Row {
                        spacing:15
                        TapButton {text:moveMm+" mm"; enabled:!v.localStartupJog; onClicked:edit("Position or increment · mm",moveMm,n=>moveMm=n)}
                        TapButton {text:"Move absolute";enabled:manualCard.available&&!s.activeTool;onClicked:station.command("move",{axis:axis,positionMm:moveMm})}
                        TapButton {text:"Move relative";enabled:manualCard.available&&!s.activeTool;onClicked:station.command("move",{axis:axis,deltaMm:moveMm})}
                        Column {
                            width:445
                            Display {text:jogMax?"Jog speed   ·   up to "+jogMax+" mm/s":"Jog disabled by configuration";font.pixelSize:19;color:"#486370"}
                            Slider {
                                id:speedSlider
                                objectName:"jogSpeedSlider"
                                width:parent.width; height:60
                                from:Math.min(1,root.jogMax); to:Math.max(root.jogMax,1); stepSize:1; snapMode:Slider.SnapAlways
                                value:root.jogSpeed; enabled:!v.busy && jogMax>1
                                onMoved:root.jogSpeed=Math.round(value)
                                background:Rectangle {
                                    x:speedSlider.leftPadding; y:(speedSlider.height-height)/2
                                    width:speedSlider.availableWidth; height:12;radius:6;color:"#c6d7da"
                                    Rectangle {width:parent.width*speedSlider.visualPosition;height:12;radius:6;color:"#006b60"}
                                }
                                handle:Rectangle {
                                    x:speedSlider.leftPadding+speedSlider.visualPosition*(speedSlider.availableWidth-width)
                                    y:(speedSlider.height-height)/2
                                    width:48;height:48;radius:24;color:speedSlider.pressed?"#133447":"#006b60"
                                    border.color:"white";border.width:3
                                }
                            }
                        }
                    }
                }
                Column {
                    visible:manual===1; x:24;y:18;spacing:14
                    Display {
                        text:v.spindleMessage || (v.localStartupJog?"Unloaded spindle test":
                            "Unloaded spindle test   /   Release a test jog to stop both the axis and spindle")
                    }
                    Row {
                        spacing:14
                        Repeater {model:3;TapButton {text:"Spindle "+(index+1);primary:tool===index+1;enabled:!s.activeTool;onClicked:tool=index+1}}
                        TapButton {
                            objectName:"spindleSpeed"
                            text:"Set "+rpm+" RPM"
                            enabled:!s.activeTool || (s.activeTool===tool && v.canRetuneSpindle)
                            onClicked:{
                                const runningTool=s.activeTool
                                edit("Speed · RPM",rpm,n=>{
                                    if (!Number.isInteger(n) || n<=0 || n>2147483647) return
                                    rpm=n
                                    if (runningTool) station.command("spindleSpeed",{tool:runningTool,rpm:n})
                                },!!runningTool)
                            }
                        }
                        Display {
                            objectName:"selectedSpindleRpm"
                            width:208; height:82; font.pixelSize:21
                            horizontalAlignment:Text.AlignHCenter
                            property var feedback: s.spindleRpm ? s.spindleRpm[tool-1] : null
                            text:feedback==null ? "Actual — RPM" : "Actual "+Math.round(feedback)+" RPM"
                        }
                    }
                    Row {
                        spacing:14
                        Repeater {
                            model:["cw","ccw"]
                            TapButton {text:"Start "+modelData.toUpperCase();enabled:!s.activeTool && (v.localStartupJog ? v.features.localSpindleTest && v.idle && v.canJog && rpm>0 : manualCard.available && rpm>0);onClicked:station.command("spindle",{tool:tool,rpm:rpm,direction:modelData})}
                        }
                        TapButton {text:"Stop spindle";warning:true;enabled:v.online&&!v.running;onClicked:station.command("spindle",{tool:s.activeTool || tool,rpm:0})}
                    }
                    Row {
                        spacing:14
                        TapButton { text:"Axis   "+axis.toUpperCase(); enabled:!v.busy && !s.activeTool
                            onClicked:axis=axis==="x"?"y":axis==="y"?"z":"x" }
                        TapButton {text:jogSpeed+" mm/s"; enabled:!v.busy && !s.activeTool
                            onClicked:edit("Test jog · up to "+jogMax+" mm/s",jogSpeed,n=>{if (n>0 && n<=jogMax) jogSpeed=n})}
                        Repeater {
                            model:["Hold test −","Hold test +"]
                            JogHoldButton {
                                objectName:"testJog"+index
                                text:modelData; warning:enabled
                                canStart:v.testJog && s.activeTool===tool && jogSpeed>0 && jogSpeed<=jogMax
                                onJogPressed:station.command("testJog",{axis:axis,velocityMmPerSec:jogSpeed*(index?1:-1)})
                                onJogReleased:station.stopJog()
                            }
                        }
                        Display {height:82;text:!v.features.spindleTestJog?"Unsupported":v.testJog?"RPM reported":"Wait for RPM"; font.pixelSize:19}
                    }
                }
                Column {
                    x:24;y:18;spacing:12;visible:manual===2
                    Display {text:"Tap a lamp to toggle it. For pulses, select a channel below. Count 0 repeats until stopped.";font.pixelSize:20}
                    Row {
                        spacing:15
                        Repeater {
                            model:["red","yellow","green"]
                            TapButton {
                                property bool lit:s.indicator ? !!s.indicator[modelData] : false
                                text:modelData.toUpperCase()+(lit?"   ON":"   OFF");primary:lit
                                enabled:v.controls&&v.online&&!fault&&!v.running&&!v.touch.active
                                onClicked:{let p={};p[modelData]=!lit;station.command("indicator",p)}
                            }
                        }
                    }
                    Row {
                        spacing:15
                        TapButton {text:beep+" ms";onClicked:edit("Beep duration · ms",beep,n=>beep=n)}
                        TapButton {text:"Beep";primary:true;enabled:v.controls&&v.online&&!v.running&&!v.touch.active&&beep>=1&&beep<=10000;onClicked:station.command("indicator",{beepMs:beep})}
                    }
                    Row {
                        spacing:10
                        TapButton {width:164;text:channel.toUpperCase()+"  ›"
                            onClicked:channel=channel==="red"?"yellow":channel==="yellow"?"green":channel==="green"?"buzzer":"red"}
                        TapButton {width:186;text:"On "+pulseOn+" ms";onClicked:edit("On · 1–60000 ms",pulseOn,n=>{if(Number.isInteger(n)&&n>=1&&n<=60000)pulseOn=n})}
                        TapButton {width:186;text:"Off "+pulseOff+" ms";onClicked:edit("Off · 1–60000 ms",pulseOff,n=>{if(Number.isInteger(n)&&n>=1&&n<=60000)pulseOff=n})}
                        TapButton {width:180;text:pulseCount?"Count "+pulseCount:"Continuous";onClicked:edit("Count · 0 continuous",pulseCount,n=>{if(Number.isInteger(n)&&n>=0&&n<=65535)pulseCount=n})}
                        TapButton {width:180;text:"Start pulse";primary:true;objectName:"startPulse"
                            enabled:v.controls && !!v.features.mastPulse && v.online&&!v.running&&!fault&&!v.touch.active
                            onClicked:station.command("indicator",{pulse:channel,onMs:pulseOn,offMs:pulseOff,count:pulseCount})}
                        TapButton {width:180;text:"Stop pulse";objectName:"stopPulse"
                            enabled:v.controls && !!v.features.mastPulse && v.online&&!v.running&&!v.touch.active
                            onClicked:station.command("indicator",{stopPulse:channel})}
                    }
                }
                TouchPanel {
                    visible:manual===3; anchors.fill:parent; anchors.margins:18
                    snapshot:v
                    onNumberRequested:(label,value,callback)=>root.edit(label,value,callback)
                }
            }
        }
    }
    Component {
        id: controllerSettings
        MachineSettings {
            snapshot:v
            editable: v.editable && !v.canPause
            onEditNumber: (label,value,field) => root.edit(label,value,n=>machineDraft.setValue(field,String(n)))
        }
    }
    Component {
        id: settings
        ColumnLayout {
            spacing:14
            Display {text:station.path; font.pixelSize:20;color:"#486370";Layout.fillWidth:true}
            GridLayout {
                columns:3; rowSpacing:14;columnSpacing:16
                enabled:v.editable
                TapButton {Layout.fillWidth:true;text:"Sim tolerance   ±"+draft.lengthToleranceMm+" mm";onClicked:edit("Tolerance · mm",draft.lengthToleranceMm,n=>changeDraft("","lengthToleranceMm",n))}
                TapButton {Layout.fillWidth:true;text:"Sim spindle idle   "+draft.spindleIdleMs+" ms";onClicked:edit("Idle timeout · ms",draft.spindleIdleMs,n=>changeDraft("","spindleIdleMs",n))}
                TapButton {Layout.fillWidth:true;text:"TCP port   "+draft.simulator.port;onClicked:edit("Simulator port",draft.simulator.port,n=>changeDraft("simulator","port",n))}
                Repeater {
                    model:["sash","frame"]
                    TapButton {
                        Layout.fillWidth:true
                        property int end:draft.profiles[modelData].enteringEnd
                        text:modelData.toUpperCase()+"   •   End "+end+" first"
                        onClicked:changeDraft("profiles",modelData,{enteringEnd:3-end})
                    }
                }
                TapButton {Layout.fillWidth:true;text:"Calculation   "+draft.spreadsheet.timeoutMs+" ms";onClicked:edit("Timeout · ms",draft.spreadsheet.timeoutMs,n=>changeDraft("spreadsheet","timeoutMs",n))}
                TapButton {Layout.fillWidth:true;text:draft.scanner.device || "Select serial reader";onClicked:{
                    let ports=[""].concat(station.ports())
                    changeDraft("scanner","device",ports[(ports.indexOf(draft.scanner.device)+1)%ports.length])
                }}
                TapButton {Layout.fillWidth:true;text:"Baud   "+draft.scanner.baud;onClicked:edit("Serial baud rate",draft.scanner.baud,n=>changeDraft("scanner","baud",n))}
                TapButton {Layout.fillWidth:true;text:"Terminator   "+draft.scanner.terminator;onClicked:{
                    let terms=["CRLF","CR","LF"]
                    changeDraft("scanner","terminator",terms[(terms.indexOf(draft.scanner.terminator)+1)%3])
                }}
            }
            Display {Layout.fillWidth:true;text:"Test coordinates   •   Workbook pending   /   "+draft.spreadsheet.path; font.pixelSize:19}
            RowLayout {
                spacing:14
                TapButton {text:"Save HMI";primary:true;enabled:v.editable;onClicked:station.save(draft)}
                TapButton {text:"Reload file";enabled:v.editable;onClicked:station.reload()}
                TapButton {text:"Discard edits";onClicked:resetDraft()}
                Display {text:v.editable?"Tap an end or port to cycle":"Finish this cycle to edit";font.pixelSize:20}
            }
        }
    }
    Popup {
        id: pad
        property bool spindleSpeedEdit: false
        anchors.centerIn:Overlay.overlay
        width:480;height:634;modal:true;focus:true;padding:24
        background:Rectangle {radius:18;color:"#edf3f4"}
        property bool fresh
        onOpened:fresh=true
        ColumnLayout {
            anchors.fill:parent; spacing:12
            Display {text:editing;font.bold:true;Layout.fillWidth:true}
            Display {text:keyValue || "—";font.pixelSize:38;Layout.fillWidth:true;horizontalAlignment:Text.AlignRight}
            GridLayout {
                columns:3;columnSpacing:10;rowSpacing:10
                Repeater {
                    model:["7","8","9","4","5","6","1","2","3","−","0","."]
                    TapButton {
                        text:modelData;Layout.preferredWidth:136;Layout.preferredHeight:78
                        onClicked:{
                            if(pad.fresh)keyValue=""
                            pad.fresh=false
                            if(modelData==="−")keyValue=keyValue.startsWith("-")?keyValue.slice(1):"-"+keyValue
                            else if(keyValue.length<17 && (modelData!=="."||!keyValue.includes(".")))keyValue+=modelData
                        }
                    }
                }
            }
            RowLayout {
                spacing:10
                TapButton {Layout.preferredWidth:136;text:"Cancel";onClicked:pad.close()}
                TapButton {Layout.preferredWidth:136;text:"Delete";onClicked:{pad.fresh=false; keyValue=keyValue.slice(0,-1)}}
                TapButton {Layout.preferredWidth:136;text:"Apply";primary:true;enabled:keyValue.length>0&&isFinite(Number(keyValue));onClicked:{setter(Number(keyValue));pad.close()}}
            }
        }
    }
}
