import QtQuick
Item {
    required property var s
    property string reader:""
    property string approval:""
    function levels(values, n, prefix, yes, no) {
        let out=[]
        for(let i=0;i<n;i++) {
            let v=values?.[i]
            out.push(prefix+(i+1)+" "+(v===true?yes:v===false?no:"—"))
        }
        return out.join("     ")
    }
    function value(n) {return n==null?"—":Number(n).toFixed(2)}
    Column {
        anchors.fill:parent; spacing:6
        Display {text:"Commissioning    /    "+(s.source||"Offline")+"      •      Revision "+(s.configuredRevision??"—")+"      "+approval;font.bold:true}
        Display {
            objectName:"versionInfo";width:1100;font.pixelSize:18
            text:"Qt HMI   "+(Qt.application.version||"unknown")+"     •     API   "+(s.v??"unknown")+
                 "     Schema   "+(s.configSchemaVersion??"unknown")+"     •     Firmware   "+
                 (s.firmwareVersion||"unknown")+"     Build   "+(s.firmwareBuild||"unknown")
        }
        Display {text:"Valve commands      "+levels(s.clampCommandedDown,4,"C","down","up")}
        Display {text:"Beam inputs              "+levels(s.beamBlocked,3,"B","blocked","clear")}
        Display {text:"Mast outputs             "+["red","yellow","green","buzzer"].map(k=>k+" "+(s.indicator?.[k]==null?"—":s.indicator[k]?"on":"off")).join("     ")}
        Display {text:"Manifold   "+value(s.pressurePsi)+" psi      RPM   "+[0,1,2].map(i=>"S"+(i+1)+" "+(s.spindleRpm?.[i]??"—")).join("     /     ")}
        Display {text:"Homed   "+(s.homed==null?"—":s.homed?"yes":"no")+"      Load   "+(s.loadId??"—")+"      Trailing error   "+value(s.trailingErrorMm)+" mm      Sample   "+(s.sampleTimeMs??"—")+" ms"}
        Display {width:1100;font.pixelSize:19;color:"#476270";text:reader || "Outputs are commands. Confirm actual operation separately."}
    }
}
