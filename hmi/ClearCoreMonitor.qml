import QtQuick
import QtQuick.Window

Window {
    id: root
    visible:true
    width:1200; height:688
    color:"#edf4f5"; title:"LPM   ·   ClearCore monitor"
    readonly property var s: receiver.status
    Item {
        width:1200;height:688;anchors.centerIn:parent
        scale:Math.min(root.width/width,root.height/height)
    Rectangle {
        width:parent.width; height:74; color:"#102f3c"
        Display {
            x:36; anchors.verticalCenter:parent.verticalCenter
            color:"white"; font.bold:true; font.pixelSize:28
            text:"ClearCore     /     Read only"
        }
        Display {
            anchors.right:parent.right; anchors.rightMargin:36
            anchors.verticalCenter:parent.verticalCenter
            color:preview.valid?"#95f2db":"#ffd5a6"; font.bold:true
            text:receiver.message
        }
    }
    TapButton {x:520;y:6;height:62;text:"Windowed";visible:root.visibility===Window.FullScreen;onClicked:root.showNormal()}
    LinealPreview {
        id:preview
        anchors.horizontalCenter:parent.horizontalCenter
        y:93; width:1128; height:148
        layoutData:machineDraft.previewLayout
        snapshot:({s:root.s,online:root.s.source==="clearcore",running:false,loaded:false,
                   travel:{},profile:"",actual:0,target:0,holes:[],
                   cuts:{leadingAngleDeg:0,trailingAngleDeg:0}})
    }
    Row {
        anchors.horizontalCenter:parent.horizontalCenter; y:256; spacing:16
        Repeater {
            model:4
            Rectangle {
                width:270; height:56; radius:10
                readonly property var down: preview.reported(root.s.clampCommandedDown,index)
                color:down===true?"#00766a":"white"
                Display {
                    anchors.centerIn:parent; font.bold:true
                    color:parent.down===true?"white":"#254455"
                    text:"C"+(index+1)+"    "+(parent.down===true?"Down":parent.down===false?"Up":"Unknown")
                }
            }
        }
    }
    Display {
        x:36; y:326; font.pixelSize:17; color:"#41606b"
        text:"Wheels follow valve commands immediately. Physical clamp position is unconfirmed."
    }
    Commissioning {x:36;y:370;width:1128;height:300;s:root.s
        reader:"E-stop   "+(root.s.estop==null?"unknown":root.s.estop?"active":"clear")+"     •     "+(root.s.fault||root.s.state||"No status")}
    }
}
