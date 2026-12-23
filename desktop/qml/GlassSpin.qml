import QtQuick
import QtQuick.Controls.Basic

SpinBox {
    id: control
    background: GlassSurface { implicitWidth: 140; recessed: true; tint: GlassTheme.inset; focused: control.activeFocus }
    component Step: GlassSurface {
        required property bool increase
        x: control.mirrored === increase ? 0 : control.width - width
        height: control.height
        implicitWidth: 40; implicitHeight: 40
        pressed: increase ? control.up.pressed : control.down.pressed
        tint: pressed ? GlassTheme.activeFill : GlassTheme.button
        Rectangle { anchors.centerIn: parent; width: 13; height: 2; radius: 1; color: GlassTheme.secondary }
        Rectangle { anchors.centerIn: parent; width: 2; height: 13; radius: 1; visible: parent.increase; color: GlassTheme.secondary }
    }
    down.indicator: Step { increase: false }
    up.indicator: Step { increase: true }
}
