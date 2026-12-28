import QtQuick
import QtQuick.Controls.Basic
Dialog {
    id: control
    padding: 18
    background: FluentSurface { tint: "#fafafa"; radius: FluentTheme.cardRadius; stroke: FluentTheme.controlOutline }
    header: Label {
        text: control.title; visible: text.length > 0
        font.weight: Font.DemiBold; font.pixelSize: 18
        leftPadding: 18; topPadding: 16; rightPadding: 16; bottomPadding: 6
        wrapMode: Text.WordWrap; color: FluentTheme.primary
    }
    footer: DialogButtonBox {
        visible: count > 0; padding: 14; spacing: 8
        background: Rectangle { color: "#f1f2f4"; radius: FluentTheme.cardRadius }
        delegate: FluentButton {}
    }
    Overlay.modal: Rectangle { color: "#52000000" }
}
