import QtQuick

Rectangle {
    id: view
    objectName: "linealPreview"
    required property var snapshot
    required property var layoutData
    color: "#edf4f5"; radius: 12; clip: true

    // Front projection. All horizontal positions share the spindle 2 datum.
    readonly property real px: 0.60
    readonly property real bed: 105
    readonly property real bedZ: 0
    readonly property real raisedMm: 75
    readonly property real strokeMm: 25
    readonly property real center: width/2
    readonly property var geo: layoutData.geometry || ({})
    readonly property var travel: snapshot.travel
    readonly property bool tracked: travel.fromMm != null
    readonly property real lengthMm: snapshot.actual || snapshot.target
    readonly property real heightMm: (layoutData.heights || {})[snapshot.profile] || 0
    readonly property real stockHeight: heightMm*px
    readonly property bool miscut: snapshot.stage==="Miscut"
    property real leadingX: 0
    readonly property var vertical: snapshot.vertical || ({})
    property real tipZ: 0
    function syncZ() {
        lift.stop()
        if (vertical.fromMm == null) return
        tipZ=vertical.fromMm
        if (vertical.durationMs>0) {
            lift.to=vertical.toMm
            lift.duration=vertical.durationMs
            lift.start()
        }
    }
    onVerticalChanged: syncZ()
    NumberAnimation { id:lift; target:view; property:"tipZ"; easing.type:Easing.Linear }

    function machineX(mm) { return center + mm*px }

    function sync() {
        glide.stop()
        if (travel.fromMm == null) return
        leadingX=travel.fromMm
        if (travel.durationMs>0) {
            glide.to=travel.toMm
            glide.duration=travel.durationMs
            glide.start()
        }
    }
    onTravelChanged: sync()
    Component.onCompleted: { sync(); syncZ() }
    NumberAnimation { id:glide; target:view; property:"leadingX"; easing.type:Easing.Linear }

    component Label: Display {
        font.pixelSize:16; font.bold:true; color:"#41606b"
    }
    // docs/lineal-layout.html uses signed cuts from square. At any
    // height, interpolate between the two corners of each cut in mm.
    readonly property real leadRun: heightMm*Math.tan(snapshot.cuts.leadingAngleDeg*Math.PI/180)
    readonly property real tailRun: heightMm*Math.tan(snapshot.cuts.trailingAngleDeg*Math.PI/180)
    readonly property bool valid: snapshot.online && !snapshot.s.estop &&
                                  !snapshot.s.fault && !snapshot.s.recoveryRequired
    readonly property bool emptyBed: !snapshot.running && !snapshot.loaded &&
                                      snapshot.s.state==="idle"
    function covers(x, height, margin) {
        if (!valid || snapshot.s.source!=="simulator") return null
        if (!tracked || heightMm<=0) return emptyBed ? false : null
        if (height<0 || height>heightMm) return false
        const fraction=height/heightMm
        const left=leadingX-lengthMm-Math.min(0,tailRun)+fraction*tailRun
        const right=leadingX-Math.max(0,leadRun)+fraction*leadRun
        return x>=left+margin-1e-9 && x<=right-margin+1e-9
    }
    // Explicit null means unknown. Only simulate when the whole field is absent.
    function reported(values, index) {
        return valid && values && typeof values[index]==="boolean" ? values[index] : null
    }
    function clampDown(wheel) {
        const commands=snapshot.s.clampCommandedDown
        if (commands!==undefined) return reported(commands,wheel.number-1)
        return covers(wheel.xMm,heightMm,wheel.marginMm)
    }
    function beamBlocked(n) {
        const inputs=snapshot.s.beamBlocked
        if (inputs!==undefined) return reported(inputs,n-1)
        const x=geo["beam"+n+"Xmm"], z=geo["beam"+n+"Zmm"]
        if (x==null || z==null) return null
        return covers(x,z-bedZ,0)
    }
    readonly property var beams: [beamBlocked(1),beamBlocked(2),beamBlocked(3)]
    readonly property color blockedColor: "#b74412"
    readonly property color clearColor: "#3066a1"

    // Side drives are projected 33 mm below the bed in the reference drawing.
    Repeater {
        model:4
        Rectangle {
            objectName:"drive"+(index+1)
            readonly property var mm:view.geo["drive"+(index+1)+"Xmm"]
            visible:mm!=null; width:62*view.px; height:width; radius:width/2
            x:view.machineX(mm || 0)-radius; y:view.bed+33*view.px-radius
            color:"#254455"
            Label { anchors.centerIn:parent; text:"D"+(index+1); color:"white" }
        }
    }
    Repeater {
        model:layoutData.clamps || []
        Item {
            id: clamp
            readonly property var down:view.clampDown(modelData)
            readonly property real drop:down===true ?
                Math.max(0,Math.min(view.strokeMm,view.raisedMm-view.heightMm)) : 0
            x:view.machineX(modelData.xMm)
            Label { x:-width/2; y:1; text:"C"+modelData.number }
            Rectangle { x:-1.5; y:20; width:3; height:wheel.y+wheel.radius-y; color:"#91a4ae" }
            Rectangle {
                id:wheel
                objectName:"clamp"+modelData.number
                width:64*view.px; height:width; radius:width/2; x:-radius
                y:view.bed-(view.raisedMm-clamp.drop)*view.px-height
                color:clamp.down===true?"#00766a":clamp.down===false?"#91a4ae":"#d1dce0"
                border.width:2; border.color:clamp.down===true?"#00564d":"#748d98"
                Rectangle {
                    anchors.centerIn:parent; width:12; height:12; radius:6
                    color:"#edf4f5"; visible:clamp.down!==null
                }
                Label { anchors.centerIn:parent; text:"?"; visible:clamp.down===null }
            }
        }
    }

    // Move one cached silhouette. Hole X is measured back from the leading tip.
    Item {
        id: stock
        objectName:"stockPreview"
        visible:view.tracked && width>0 && height>0
        height:view.stockHeight; width:view.lengthMm*view.px
        x:view.machineX(view.leadingX)-width; y:view.bed-height
        readonly property real leadOffset:view.px*view.leadRun
        readonly property real tailOffset:view.px*view.tailRun
        Canvas {
            id: silhouette
            anchors.fill:parent
            property real lead:stock.leadOffset
            property real tail:stock.tailOffset
            property color fill:view.miscut?"#c88022":view.snapshot.actual?"#00776d":"#5e8295"
            onLeadChanged:requestPaint()
            onTailChanged:requestPaint()
            onFillChanged:requestPaint()
            onVisibleChanged:if (visible) requestPaint()
            onPaint: {
                const ctx=getContext("2d")
                ctx.clearRect(0,0,width,height)
                ctx.beginPath()
                ctx.moveTo(Math.max(0,tail),0)
                ctx.lineTo(width+Math.min(0,lead),0)
                ctx.lineTo(width-Math.max(0,lead),height)
                ctx.lineTo(Math.max(0,-tail),height)
                ctx.closePath()
                ctx.fillStyle=fill
                ctx.fill()
                ctx.save()
                ctx.clip()
                ctx.fillStyle="rgba(255,255,255,0.18)"
                ctx.fillRect(0,2,width,3)
                ctx.fillStyle="rgba(0,0,0,0.15)"
                ctx.fillRect(0,height-4,width,3)
                ctx.restore()
            }
        }
        Repeater {
            model:view.snapshot.holes
            Rectangle {
                readonly property bool current:index===view.snapshot.step
                // A second pass at the same X shares the marker.
                visible:current || view.snapshot.holes[view.snapshot.step]!==modelData
                width:current?18:13; height:width; radius:width/2
                x:stock.width-modelData*view.px-radius
                anchors.verticalCenter:parent.verticalCenter
                border.color:current?"#ffcb64":"white"; border.width:current?4:2
                color:index<view.snapshot.step?"#affbe2":"#143546"
            }
        }
    }

    // Three optical beams point out of the front projection at their configured heights.
    Repeater {
        model:3
        Rectangle {
            readonly property var bx:view.geo["beam"+(index+1)+"Xmm"]
            readonly property var bz:view.geo["beam"+(index+1)+"Zmm"]
            objectName:"beam"+(index+1)
            readonly property var blocked:view.beams[index]
            visible:bx!=null && bz!=null
            x:view.machineX(bx || 0)-radius; y:view.bed-((bz || 0)-view.bedZ)*view.px-radius
            width:13; height:13; radius:6.5; color:"white"
            Rectangle {
                anchors.centerIn:parent; width:10; height:10; radius:5
                color:parent.blocked===true ? view.blockedColor : "white"
                border.width:2
                border.color:parent.blocked===true ? view.blockedColor :
                             parent.blocked===false ? view.clearColor : "#a5b4ba"
            }
        }
    }

    Rectangle {
        x:view.center-1; y:9; height:130; width:2; color:"#cc4e30"; opacity:0.5
    }
    // All three fixture tools have zero X and Z offsets. Draw only the active one.
    Item {
        id: spindle
        objectName:"previewSpindle"
        readonly property int number:view.snapshot.s.activeTool || 0
        visible:view.valid && view.vertical.fromMm!=null && number>0
        x:view.center; y:view.bed-view.tipZ*view.px
        Rectangle { x:-2.5; y:1; width:5; height:10; radius:2; color:"#ffb944" }
        Rectangle { x:-8; y:9; width:16; height:6; radius:2; color:"#713413" }
        Rectangle {
            x:-15; y:13; width:30; height:24; radius:5; color:"#b74412"
            border.color:"#ffffff"; border.width:1
            Label { anchors.centerIn:parent; text:spindle.number; font.pixelSize:18; color:"white" }
        }
    }
    Label { x:17; y:10; text:"INFEED   →" }
    function cut(degrees) { return (degrees>0?"+":"")+degrees+"°" }
    Label {
        visible:view.tracked; x:160; y:10
        text:"Trailing cut   "+view.cut(snapshot.cuts.trailingAngleDeg)
    }
    Label {
        visible:view.tracked; x:779; y:10
        text:"Leading cut   "+view.cut(snapshot.cuts.leadingAngleDeg)
    }
    Label {
        anchors.right:parent.right; anchors.rightMargin:17; y:10
        text: view.tracked ? "Leading X  ≈  "+Math.round(view.leadingX)+" mm"
              : snapshot.running ? "Waiting for position" : "OUTFEED   →"
    }
    Label {
        x:17; y:115
        text:snapshot.s.source==="simulator" && snapshot.s.clampCommandedDown===undefined ? "Simulated I/O" : "Clamp commands"
    }
    Row {
        y:115; spacing:7
        Rectangle { width:3;height:17;color:"#cc4e30";y:2 }
        Label { text:"X zero" }
        anchors.left:parent.left; anchors.leftMargin:210
    }
    Row {
        anchors.right:parent.right; anchors.rightMargin:10; y:111; spacing:5
        Repeater {
            model:3
            Rectangle {
                readonly property var blocked:view.beams[index]
                width:95; height:27; radius:6
                color:blocked===true?view.blockedColor:blocked===false?"#d8e7f6":"#dde6e9"
                Label {
                    anchors.centerIn:parent; font.pixelSize:15
                    text:"B"+(index+1)+(parent.blocked===true?" blocked":parent.blocked===false?" clear":" —")
                    color:parent.blocked===true?"white":parent.blocked===false?"#214e78":"#526975"
                }
            }
        }
    }
}
