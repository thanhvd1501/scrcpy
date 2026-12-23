import QtQuick
import QtQuick.Controls.Basic

CheckBox {
    id: control
    palette.windowText: enabled ? GlassTheme.primary : GlassTheme.tertiary
    indicator: GlassSurface {
        implicitWidth: 28; implicitHeight: 28
        x: control.text ? (control.mirrored ? control.width - width - control.rightPadding : control.leftPadding) : control.leftPadding + (control.availableWidth-width)/2
        y: control.topPadding + (control.availableHeight-height)/2
        radius: 8; recessed: true; focused: control.visualFocus
        tint: control.checked ? GlassTheme.activeFill : GlassTheme.inset
        stroke: control.checked ? GlassTheme.activeEdge : GlassTheme.outline
        Canvas {
            anchors.centerIn: parent; width: 15; height: 15; visible: control.checked
            onPaint: {
                let c = getContext("2d"); c.reset(); c.lineWidth=2; c.strokeStyle=GlassTheme.primary; c.lineCap="round"; c.lineJoin="round"
                c.beginPath(); c.moveTo(1,8); c.lineTo(6,12); c.lineTo(14,2); c.stroke()
            }
        }
    }
}
