import QtQuick
import QtQuick.Controls.Basic
TextArea {
    id: control
    padding: 9
    color: enabled ? FluentTheme.primary : FluentTheme.disabledText; placeholderTextColor: FluentTheme.secondary
    selectionColor: FluentTheme.accent; selectedTextColor: "white"
    background: FluentSurface {
        implicitWidth: 160; implicitHeight: 42; radius: FluentTheme.controlRadius
        tint: FluentTheme.inset; stroke: FluentTheme.controlOutline; recessed: true; focused: control.activeFocus
    }
}
