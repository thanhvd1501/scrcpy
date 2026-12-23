import QtQuick
import QtQuick.Controls.Basic

Button {
    id: control
    property string tone: highlighted ? "accent" : "normal"
    hoverEnabled: true
    palette.buttonText: enabled ? GlassTheme.primary : GlassTheme.tertiary
    palette.brightText: GlassTheme.primary
    font.bold: tone === "accent"
    background: GlassSurface {
        implicitWidth: 100; implicitHeight: 40
        hot: control.enabled && control.hovered; pressed: control.down; focused: control.visualFocus
        glow: control.tone === "accent" && control.enabled
        tint: control.tone === "accent" ? (control.enabled ? (hot ? "#b51c887e" : "#a517766f") : "#442d6666")
             : control.tone === "danger" ? (control.enabled ? "#8c914453" : "#375d3949")
             : (hot ? "#28ffffff" : GlassTheme.button)
        stroke: control.tone === "accent" && control.enabled ? GlassTheme.activeEdge : control.enabled && hot ? "#50ffffff" : GlassTheme.outline
    }
}
