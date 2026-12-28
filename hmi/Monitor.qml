import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Window {
    id: monitor
    objectName: "diagnosticsMonitor"
    title: "LPM • Live diagnostics"
    flags: Qt.Window | Qt.WindowStaysOnTopHint
    minimumWidth: 440; minimumHeight: 444
    width: 478; height: 458
    color: "#edf3f4"
    required property var snapshot
    readonly property var s: snapshot.s
    readonly property bool online: snapshot.online
    readonly property bool fault: !!(s.estop || s.fault || s.recoveryRequired)
    readonly property var position: online && snapshot.pos.commandedMm ? snapshot.pos : s
    readonly property var stock: position.lineal || ({})
    function number(value) { return value==null ? "—" : Number(value).toFixed(1) }
    component Reading: Display {
        font.pixelSize: 18
        Layout.fillWidth: true
    }
    Rectangle {
        width: parent.width; height: 64
        color: fault ? "#943d28" : "#102f3c"
        RowLayout {
            anchors.fill: parent; anchors.margins: 15; spacing: 12
            Reading {
                text: !online ? "Offline" : s.estop ? "E-STOP ACTIVE" : "E-stop clear"
                color: online && !fault ? "#98efd6" : "white"; font.bold: true
            }
            Reading {
                text: !online ? "Readings unavailable" : s.fault || (s.phase || s.state || "—").replace(/([a-z])([A-Z])/g,"$1 $2")
                color: "white"; horizontalAlignment: Text.AlignRight
            }
        }
    }
    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 16; anchors.topMargin: 76; spacing: 8
        Reading {
            text: (snapshot.physical?"CLEARCORE":"SIMULATOR")+"    /    " + (snapshot.running ? snapshot.stage+"    "+snapshot.step+" / "+snapshot.count : "Diagnostics")
            color: "#006b60"; font.bold: true
        }
        GridLayout {
            columns: 4; columnSpacing: 10; rowSpacing: 9
            Layout.fillWidth: true
            Repeater {
                model: 16
                Reading {
                    property int col: index%4
                    property string axis: ["","x","y","z"][Math.floor(index/4)]
                    property var motor: (s.axes && s.axes[axis]) || ({})
                    text: !axis ? ["Axis","Pos. mm","Torque %","Status"][col] :
                          [axis.toUpperCase(),number(position.commandedMm && position.commandedMm[axis]),
                           number(motor.torquePct),motor.state || "—"][col]
                    font.bold: !axis || !col
                    Layout.preferredWidth: col ? 108 : 50
                }
            }
        }
        Rectangle { height: 1; Layout.fillWidth: true; color: "#b8cdd2" }
        Reading { text: "Manifold    "+number(s.pressurePsi)+" psi" }
        Reading { text: "RPM     "+[0,1,2].map(i=> "S"+(i+1)+"  "+(s.spindleRpm && s.spindleRpm[i]!=null?s.spindleRpm[i]:"—")).join("     /     ") }
        Reading { text: "X (mm)     Lead   "+number(stock.leadingXmm)+"     Tail   "+number(stock.trailingXmm) }
        Reading { text: "Measured length    "+number(stock.measuredLengthMm)+" mm" }
        Reading {
            function channels(values) {return values ? values.map(v=>v===true?"1":v===false?"0":"?").join("  "):"—"}
            text:snapshot.retry?"Resume will restart feed wheels":"Clamp down    "+channels(s.clampCommandedDown)+"       Blocked    "+channels(s.beamBlocked)
        }
        RowLayout {
            spacing:12
            TapButton {
                Layout.fillWidth:true; Layout.preferredHeight:62
                text:"Get position"; enabled:online
                onClicked:station.command("getPosition")
            }
            TapButton {
                objectName:"monitorPause"
                Layout.fillWidth:true; Layout.preferredHeight:62
                text:snapshot.pausing?"Pausing...":s.state==="paused"?"Paused":"Pause"
                enabled:snapshot.canPause
                onPressed:station.command("pause")
            }
        }
    }
}
