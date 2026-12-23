import QtQuick
import QtQuick.Controls.Basic
Dialog {
    id: control
    background: GlassSurface { tint: GlassTheme.popup; radius: GlassTheme.panelRadius }
    header: Label {
        text: control.title
        visible: control.title.length > 0
        font.bold: true; font.pixelSize: 16; padding: 14; wrapMode: Text.WordWrap; color: GlassTheme.primary
    }
    footer: DialogButtonBox {
        visible: count > 0
        background: Item {}
        delegate: GlassButton {}
    }
    Overlay.modal: Rectangle { color: "#8c070b14" }
}
