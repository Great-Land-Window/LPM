import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Item {
    id: editor
    required property var snapshot
    required property bool editable
    signal editNumber(string label, string value, int field)
    property int selected: 0
    readonly property var groups: machineDraft.sections
    readonly property var fields: groups[selected] ? groups[selected].rows : []
    function fieldLabel(key) {
        if (!key) return ""
        if (key==="countsPerMm") return "Motor scale · counts/mm"
        const units={"MmPerSec2":"mm/s²","MmPerSec":"mm/s","Mm":"mm","Xmm":"X · mm",
                     "Zmm":"Z · mm","Ymm":"Y · mm","Ms":"ms","Deg":"°","Pct":"%",
                     "Mv":"mV","Ma":"mA","Psi":"psi","Rpm":"RPM"}
        let suffix=""
        for (let unit in units) {
            if (key.endsWith(unit)) {
                key=key.slice(0,-unit.length)
                suffix=" · "+units[unit]
                break
            }
        }
        let name=key.replace(/([a-z])([A-Z0-9])/g,"$1 $2")
        return name.charAt(0).toUpperCase()+name.slice(1)+suffix
    }
    Display {
        width: parent.width
        text: "Machine revision "+(snapshot.physicalRevision||"—")+"   /   "+(snapshot.commissioned?"Commissioned":"Uncommissioned")+"   /   "+machineDraft.path
        font.pixelSize: 20
        color: "#486370"
    }
    ListView {
        id: sections
        y: 40; width: 286; height: 440
        clip: true
        spacing: 8
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: ScrollBar { policy: ScrollBar.AlwaysOn }
        model: groups.length
        delegate: TapButton {
            width: 270; height: 78
            text: groups[index].title
            primary: index===selected
            onClicked: { selected=index; values.positionViewAtBeginning() }
        }
    }
    ListView {
        id: values
        x: 304; y: 40; width: 884; height: 340
        clip: true
        spacing: 8
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: ScrollBar { policy: ScrollBar.AlwaysOn }
        model: fields.length
        delegate: Rectangle {
            property var field: fields[index] || ({})
            width: 865; height: Math.max(106,description.height+20); radius: 12
            color: field.changed ? "#d9f5eb" : "white"
            border.color: field.changed ? "#007264" : "#c4d5d9"
            Column {
                id: description; x: 16; width: 500; anchors.verticalCenter: parent.verticalCenter
                spacing: 4
                Display { width: parent.width; text: editor.fieldLabel(field.key); font.bold: true; font.pixelSize: 21 }
                Text {
                    width: parent.width
                    text: field.hint || ""
                    textFormat: Text.PlainText
                    wrapMode: Text.WordWrap
                    font.pixelSize: 16
                    color: "#486370"
                }
            }
            TapButton {
                x: 523; anchors.verticalCenter: parent.verticalCenter; width: 198
                text: field.token==="null" ? "Unset" : field.token || ""
                ink: field.token==="null" ? "#8b5214" : "#103845"
                enabled: editor.editable
                onClicked: {
                    if (field.flag) machineDraft.setValue(field.index,field.token==="true"?"false":"true")
                    else editor.editNumber(editor.fieldLabel(field.key),field.token==="null"?"":field.token,field.index)
                }
            }
            TapButton {
                x: 731; anchors.verticalCenter: parent.verticalCenter; width: 120
                text: "Clear"
                enabled: editor.editable && field.token!=="null"
                onClicked: machineDraft.setValue(field.index,"null")
            }
        }
    }
    Row {
        x: 304; y: 400; spacing: 14
        TapButton {
            text: "Save draft" + (machineDraft.edits ? " ("+machineDraft.edits+")" : "")
            primary: true
            enabled: editor.editable && machineDraft.edits>0
            onClicked: machineDraft.save()
        }
        TapButton {
            text: "Reload file"
            enabled: editor.editable
            onClicked: machineDraft.edits ? confirm.open() : machineDraft.reload()
        }
        TapButton {
            text:snapshot.transfer?"Abort transfer":"Transfer…"
            enabled:snapshot.transfer || (snapshot.canTransfer && !machineDraft.edits)
            onClicked:snapshot.transfer ? station.command("abortTransfer") : transferConfirm.open()
        }
    }
    Popup {
        id:transferConfirm
        anchors.centerIn:Overlay.overlay; width:700;height:255;modal:true;padding:22
        Column {
            spacing:16
            Display {text:"Transfer saved settings to "+snapshot.peer+"?";font.bold:true}
            Display {width:645;wrapMode:Text.Wrap;font.pixelSize:20
                text:"Verify machine identity, calibration and clear stock path. Turn off all outputs and wait for spindle coast. Startup is separate."}
            Row {
                spacing:16
                TapButton {text:"Back";onClicked:transferConfirm.close()}
                TapButton {text:"Send settings";primary:true;enabled:snapshot.canTransfer;onClicked:{transferConfirm.close();station.command("transfer")}}
            }
        }
    }
    Popup {
        id: confirm
        anchors.centerIn: Overlay.overlay
        width: 510; height: 190; modal: true; padding: 24
        Column {
            spacing: 22
            Display { text: "Discard unsaved controller changes?" }
            Row {
                spacing: 18
                TapButton { text: "Keep editing"; onClicked: confirm.close() }
                TapButton { text: "Discard"; warning: true; onClicked: { machineDraft.reload(); confirm.close() } }
            }
        }
    }
}
