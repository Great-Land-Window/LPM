import QtQuick
import QtQuick.Controls

Button {
    id: button
    property bool primary: false
    property bool warning: false
    property string caption: ""
    property string mark: ""
    property color ink: primary || warning ? "white" : "#133447"
    implicitWidth: 208
    implicitHeight: 82
    opacity: enabled ? 1 : 0.48
    background: Rectangle {
        color: button.down ? "#387a88" : button.warning ? "#a43a22" : button.primary ? "#006b60" : "white"
        radius: 15
        border.width: button.activeFocus ? 3 : 1
        border.color: button.activeFocus ? "#3b98c9" : button.primary ? "#006b60" : "#bbced3"
    }
    contentItem: Row {
        leftPadding: button.caption ? 32 : 0
        spacing: button.caption ? 24 : 0
        Text {
            visible: !!button.mark
            width: visible ? 68 : 0
            anchors.verticalCenter: parent.verticalCenter
            text: button.mark
            color: button.primary ? "white" : "#006b60"
            font.pixelSize: 54
            horizontalAlignment: Text.AlignHCenter
        }
        Column {
            width: parent.width - parent.leftPadding - (button.mark ? 104 : 0)
            anchors.verticalCenter: parent.verticalCenter
            spacing: 7
            Text {
                width: parent.width
                horizontalAlignment: button.caption ? Text.AlignLeft : Text.AlignHCenter
                text: button.text
                textFormat: Text.PlainText
                color: button.down ? "white" : button.ink
                font.pixelSize: button.caption ? 36 : 23
                font.weight: Font.DemiBold
                elide: Text.ElideRight
            }
            Text {
                visible: !!button.caption
                width: parent.width
                text: button.caption
                font.pixelSize: 21
                color: button.primary || button.down ? "#d1f4ef" : "#4b6573"
                elide: Text.ElideRight
            }
        }
    }
}
