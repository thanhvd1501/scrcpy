import QtQuick
import QtQuick.Controls.Basic
TextField {
    id: control
    property bool pill: false
    property string symbol: ""
    hoverEnabled: true
    leftPadding: symbol.length ? 34 : 10; rightPadding: 10
    color: enabled ? FluentTheme.primary : FluentTheme.disabledText
    placeholderTextColor: FluentTheme.secondary
    selectionColor: FluentTheme.accent; selectedTextColor: "white"
    background: Rectangle {
        implicitWidth: 170; implicitHeight: 34
        radius: control.pill ? height / 2 : FluentTheme.controlRadius
        color: control.enabled ? (control.activeFocus || control.hovered ? "#ffffff" : FluentTheme.inset) : "#f1f1f1"
        border.color: FluentTheme.controlOutline
        Rectangle {
            visible: control.activeFocus
            x: control.pill ? parent.radius - 3 : 2; y: parent.height - 2
            width: parent.width - 2*x; height: 2; radius: 1; color: FluentTheme.accent
        }
        Text {
            x: 11; anchors.verticalCenter: parent.verticalCenter
            visible: control.symbol.length > 0; text: control.symbol
            font.family: FluentTheme.symbolFont; font.pixelSize: 14; color: FluentTheme.secondary
            Accessible.ignored: true
        }
    }
}
