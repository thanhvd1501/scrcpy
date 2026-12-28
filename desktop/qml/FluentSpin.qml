pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
SpinBox {
    id: control
    hoverEnabled: true
    palette.text: FluentTheme.primary
    background: FluentSurface {
        implicitWidth: 104; implicitHeight: 34; recessed: true; radius: FluentTheme.controlRadius
        tint: FluentTheme.inset; stroke: FluentTheme.controlOutline; focused: control.activeFocus
    }
    component Step: Rectangle {
        required property bool increase
        x: control.mirrored === increase ? 1 : control.width - width - 1
        y: 1; height: control.height - 2
        implicitWidth: 28; implicitHeight: 32; radius: 4
        color: (increase ? control.up.pressed : control.down.pressed) ? FluentTheme.activeFill : "#f5f6f8"
        Text {
            anchors.centerIn: parent
            text: parent.increase ? "+" : "−"; font.pixelSize: 17
            color: parent.enabled ? FluentTheme.primary : FluentTheme.disabledText
            Accessible.ignored: true
        }
    }
    down.indicator: Step { increase: false }
    up.indicator: Step { increase: true }
}
