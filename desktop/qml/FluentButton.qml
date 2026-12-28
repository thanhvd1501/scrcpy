import QtQuick
import QtQuick.Controls.Basic
Button {
    id: control
    property string tone: highlighted ? "accent" : "normal"
    property string symbol: ""
    readonly property color ink: !enabled ? FluentTheme.disabledText : tone === "accent" ? "white" : tone === "danger" ? FluentTheme.danger : FluentTheme.primary
    hoverEnabled: true
    leftPadding: 13; rightPadding: 13; topPadding: 5; bottomPadding: 5
    spacing: 7
    font.weight: tone === "accent" ? Font.DemiBold : Font.Normal
    palette.buttonText: ink
    background: FluentSurface {
        implicitWidth: 72; implicitHeight: 34
        radius: FluentTheme.controlRadius
        tint: !control.enabled ? "#f3f3f3"
              : control.tone === "accent" ? (control.down ? FluentTheme.accentPressed : control.hovered ? FluentTheme.accentHover : FluentTheme.accent)
              : control.tone === "danger" ? (control.down ? "#f6cdd1" : control.hovered ? "#fbdce1" : FluentTheme.dangerFill)
              : (control.down ? "#eceef1" : control.hovered ? "#f6f8fb" : FluentTheme.button)
        stroke: control.enabled && control.tone === "accent" ? FluentTheme.accent : FluentTheme.controlOutline
        focused: control.visualFocus
    }
    contentItem: Item {
        implicitWidth: label.implicitWidth + (glyph.visible ? glyph.implicitWidth + control.spacing : 0)
        implicitHeight: Math.max(label.implicitHeight, glyph.implicitHeight)
        Row {
            anchors.centerIn: parent; spacing: control.spacing
            Text {
                id: glyph
                visible: control.symbol !== ""
                text: control.symbol; color: control.ink; font.family: FluentTheme.symbolFont; font.pixelSize: 14
                anchors.verticalCenter: parent.verticalCenter
                Accessible.ignored: true
            }
            Text {
                id: label
                text: control.text; font: control.font; color: control.ink
                anchors.verticalCenter: parent.verticalCenter; textFormat: Text.PlainText
                Accessible.ignored: true
            }
        }
    }
}
