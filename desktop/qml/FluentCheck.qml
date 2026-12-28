import QtQuick
import QtQuick.Controls.Basic
Switch {
    id: control
    hoverEnabled: true
    spacing: 9; padding: 2
    indicator: Rectangle {
        implicitWidth: 38; implicitHeight: 20
        x: control.mirrored ? control.width - width - control.rightPadding : control.leftPadding
        y: control.topPadding + (control.availableHeight - height) / 2
        radius: height / 2
        color: !control.enabled ? "#e5e6e8" : control.checked ? (control.hovered ? FluentTheme.accentHover : FluentTheme.accent) : (control.hovered ? "#e7ebef" : "#f3f3f3")
        border.color: !control.enabled ? "#aaaeb3" : control.checked ? FluentTheme.accent : "#777b80"
        Behavior on color { ColorAnimation { duration: 95 } }
        Rectangle {
            width: control.pressed ? 15 : 12; height: 12
            radius: height / 2; y: (parent.height - height) / 2
            x: 4 + control.visualPosition * (parent.width - width - 8)
            color: !control.enabled ? "#96999e" : control.checked ? "white" : FluentTheme.secondary
            Behavior on x { enabled: !control.pressed; NumberAnimation { duration: 110; easing.type: Easing.OutCubic } }
        }
        Rectangle {
            anchors.fill: parent; anchors.margins: -2; radius: height / 2
            visible: control.visualFocus; color: "transparent"; border.color: FluentTheme.accent; border.width: 2
        }
    }
    contentItem: Text {
        text: control.text; font: control.font; textFormat: Text.PlainText
        color: control.enabled ? FluentTheme.primary : FluentTheme.disabledText
        leftPadding: !control.mirrored && control.indicator ? control.indicator.width + control.spacing : 0
        rightPadding: control.mirrored && control.indicator ? control.indicator.width + control.spacing : 0
        verticalAlignment: Text.AlignVCenter; wrapMode: Text.WordWrap
    }
}
