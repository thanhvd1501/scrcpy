import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

ItemDelegate {
    id: nav
    property string glyph: ""
    property bool current: false
    implicitWidth: 175; implicitHeight: 40
    leftPadding: 15; rightPadding: 10
    hoverEnabled: true
    Accessible.name: text
    Accessible.role: Accessible.Button
    Accessible.description: current ? "Mục đang chọn" : ""
    background: Rectangle {
        radius: 5
        color: nav.down ? "#d8dfe6" : nav.current ? "#e4e8ed" : nav.hovered ? "#e9edf1" : "transparent"
        border.width: nav.visualFocus ? 2 : 0
        border.color: FluentTheme.accent
        Rectangle {
            width: 3; height: 17; radius: 1.5; color: FluentTheme.accent
            anchors.left: parent.left; anchors.verticalCenter: parent.verticalCenter; visible: nav.current
        }
    }
    contentItem: RowLayout {
        spacing: 13; opacity: nav.enabled ? 1 : 0.5
        FluentGlyph { glyph: nav.glyph; color: nav.current ? FluentTheme.accent : FluentTheme.primary; font.pixelSize: 17 }
        Label { text: nav.text; Layout.fillWidth: true; elide: Text.ElideRight; color: FluentTheme.primary; font.pixelSize: 14 }
    }
}