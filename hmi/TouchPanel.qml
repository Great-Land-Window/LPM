import QtQuick

Item {
    id: panel
    required property var snapshot
    signal numberRequested(string label, real value, var callback)
    readonly property var t:snapshot.touch
    readonly property var s:snapshot.s
    readonly property bool available:snapshot.controls && !!snapshot.features.touchOff && snapshot.initialized
    readonly property bool stopped:available && snapshot.idle && !s.activeTool && !snapshot.running
    onSnapshotChanged: if (withdraw && (snapshot.busy || !snapshot.touch.active)) withdraw.visible=false
    property int cutter:1
    property string profile:"sash"
    property bool leading:true
    property bool positive:true
    property bool mount:true
    property var diameter:null
    property var faceY:null
    property var tolerance:null
    property var correction:null
    property var speed:null
    property string axis:"x"
    property real increment:0.1
    function mm(value){return value==null?"—":value+" mm"}
    component Key: TapButton {width:214;height:70}
    Column {
        visible:!t.active; spacing:15
        Display {text:available?"Square stock   /   Enter measured dimensions and reviewed speed":"Touch-off requires startup and controller support";font.bold:true}
        Row {
            spacing:14
            Key {text:"Spindle  "+cutter; onClicked:cutter=cutter%3+1}
            Key {text:profile.toUpperCase(); onClicked:profile=profile==="sash"?"frame":"sash"}
            Key {text:leading?"Leading end":"Trailing end";onClicked:leading=!leading}
            Key {text:positive?"Center  +Y":"Center  −Y";onClicked:positive=!positive}
            Key {text:mount?"Known mount":"Known length";onClicked:mount=!mount}
        }
        Row {
            spacing:14
            Repeater {
                model:[["diameter","Contact Ø"],["faceY","Y face"],["correction","Known Z"],["tolerance","Tolerance"],["speed","Speed"]]
                Key {
                    text:modelData[1]+"  "+(panel[modelData[0]]??"—")
                    onClicked:panel.numberRequested(modelData[1]+(index===4?" · mm/s":" · mm"),panel[modelData[0]]||0,n=>panel[modelData[0]]=n)
                }
            }
        }
        Row {
            spacing:18
            Display {
                width:810;height:80;wrapMode:Text.Wrap;font.pixelSize:19
                text:"Confirm both ends are square, feed is +X and the layout and path are reviewed for all three cutters. Use a measured cylindrical contact diameter. Spindles stay off."
            }
            Key {
                width:290;text:"Confirm & load";primary:true
                enabled:stopped && !snapshot.loaded && diameter>0 && faceY!=null && tolerance!=null &&
                        tolerance>=0 && correction!=null && speed>0 && speed<=1
                onClicked:station.command("touchLoad",{tool:cutter,profile:profile,leading:leading,positive:positive,
                    mount:mount,diameter:diameter,faceY:faceY,tolerance:tolerance,correction:correction,speed:speed,confirmed:true})
            }
        }
    }
    Column {
        visible:t.active; spacing:12
        Display {
            text:"Tool "+(t.setup.tool||"—")+"   /   "+(t.setup.profile||"")+"   /   "+mm(t.length)+"     •     "+
                 (snapshot.retry?"Resume will restart feed wheels":!t.load?"Waiting for stock":t.axis?
                  "Confirm seating   ·   "+t.axis.toUpperCase()+" touch "+(1+t.contacts.length%2)+" of 2":"Review proposal   ·   No live changes")
            font.bold:true
        }
        Display {
            property var p:snapshot.pos.commandedMm?snapshot.pos:s
            text:"Lead   "+mm(p.lineal?.leadingXmm)+"      Tail   "+mm(p.lineal?.trailingXmm)+"      Y   "+mm(p.commandedMm?.y)+"      Z   "+mm(p.commandedMm?.z)+"      Speed   "+(t.setup.speed||"—")+" mm/s"
            font.pixelSize:20
        }
        Row {
            spacing:14
            Key {text:"Axis   "+axis.toUpperCase();enabled:stopped;onClicked:axis=axis==="x"?"y":axis==="y"?"z":"x"}
            Key {text:mm(increment);enabled:stopped;onClicked:panel.numberRequested("Step · 0.001–1 mm",increment,n=>{if(n>=.001&&n<=1)increment=n})}
            Repeater {
                model:["One step −","One step +"]
                Key {text:modelData;enabled:stopped && !!t.load;onClicked:station.command("touchStep",{axis:axis,deltaMm:increment*(index?1:-1)})}
            }
            Key {text:"Confirm touch";primary:true;enabled:stopped && t.canCapture;onClicked:station.command("touchCapture")}
        }
        Display {
            property var result:t.proposal
            text:result.offsetXmm!=null?"X   "+mm(result.offsetXmm)+"      Y   "+mm(result.offsetYmm)+"      Mount   "+mm(result.offsetZmm)+"      Length   "+mm(result.toolLengthOffsetMm):
                "Readings (mm)    "+t.contacts.join("   /   ")+"      •      Back off and approach again for each repeat."
            font.pixelSize:20
        }
        Row {
            spacing:14
            Key {text:"Save review";enabled:stopped && t.proposal.offsetXmm!=null;onClicked:station.command("touchSave")}
            Key {text:"Cancel";enabled:snapshot.busy || snapshot.hold;onClicked:station.command("cancel")}
            Key {text:"Eject…";enabled:stopped && !!t.load;onClicked:withdraw.visible=true}
            Key {id:withdraw;width:340;visible:false;text:"Tool withdrawn • eject";warning:true;enabled:stopped;onClicked:{visible=false;station.command("touchEject")}}
        }
    }
}
