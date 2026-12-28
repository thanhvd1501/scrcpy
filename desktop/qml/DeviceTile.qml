import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

ItemDelegate {
    id: tile
    required property var device
    required property var host
    required property int rowIndex
    objectName: "deviceRow_" + rowIndex
    property bool selected: host.selectedSerial === device.serial
    hoverEnabled: true
    padding: 12
    Accessible.name: String(device.model || "Thiết bị Android") + ", Serial " + device.serial
    Accessible.description: host.adbLabel(device.state) + " · " + host.sessionLabel(device.sessionState) + ". Mở cấu hình thiết bị."
    onClicked: host.openDevice(device.serial)
    Keys.onReturnPressed: host.openDevice(device.serial)
    Keys.onEnterPressed: host.openDevice(device.serial)
    background: Rectangle {
        anchors.fill: parent; radius: 8; color: "#08000000"; anchors.topMargin: 2; anchors.bottomMargin: -1
        Rectangle {
            anchors.fill: parent; anchors.topMargin: -2; anchors.bottomMargin: 1
            radius: 8; color: tile.down ? "#edf4fa" : tile.hovered ? "#fcfdff" : FluentTheme.panel
            border.width: tile.visualFocus ? 2 : 1
            border.color: tile.visualFocus ? FluentTheme.accent : tile.selected || tile.hovered ? "#8ab5d9" : "#16000000"
            Behavior on border.color { ColorAnimation { duration: 130 } }
        }
    }
    contentItem: Item {
        PhoneArt {
            objectName: "devicePhoneArt"
            anchors.horizontalCenter: parent.horizontalCenter; anchors.top: parent.top
            anchors.topMargin: 3; width: 52; height: 83
            variant: tile.host.variantFor(tile.device.serial)
        }
        ColumnLayout {
            anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
            spacing: 4
            Label { Layout.fillWidth: true; elide: Text.ElideRight; textFormat: Text.PlainText; text: String(tile.device.model || "Thiết bị Android"); font.weight: Font.DemiBold; font.pixelSize: 15; color: FluentTheme.primary }
            Label { Layout.fillWidth: true; elide: Text.ElideMiddle; textFormat: Text.PlainText; text: "Serial: " + tile.device.serial; font.family: "Consolas"; font.pixelSize: 12; color: FluentTheme.secondary }
            StatusIcons { device: tile.device; host: tile.host }
        }
    }
    ToolButton {
        id: gear
        objectName: "gear_" + tile.rowIndex
        anchors.right: parent.right; anchors.top: parent.top; anchors.margins: 8
        implicitWidth: 30; implicitHeight: 30
        Accessible.name: "Cấu hình " + String(tile.device.model || "thiết bị") + ", " + tile.device.serial
        hoverEnabled: true
        ToolTip.visible: hovered || visualFocus
        ToolTip.text: "Cấu hình thiết bị"; ToolTip.delay: 400
        contentItem: FluentGlyph { glyph: "\uE713"; horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter; color: gear.hovered ? FluentTheme.accent : FluentTheme.secondary; font.pixelSize: 15 }
        background: Rectangle { radius: 5; color: gear.down ? "#e2eaf1" : gear.hovered ? "#eef4f9" : "#fafbfc"; border.color: gear.visualFocus ? FluentTheme.accent : "#18000000" }
        onClicked: tile.host.openDevice(tile.device.serial)
    }
}
