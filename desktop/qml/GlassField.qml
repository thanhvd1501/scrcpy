import QtQuick
import QtQuick.Controls.Basic
TextField {
    id: control
    color: enabled ? GlassTheme.primary : GlassTheme.tertiary
    placeholderTextColor: GlassTheme.tertiary
    background: GlassSurface {
        implicitWidth: 200; implicitHeight: 40
        tint: GlassTheme.inset; recessed: true; focused: control.activeFocus
    }
}
