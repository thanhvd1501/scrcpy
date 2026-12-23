import QtQuick
import QtQuick.Controls.Basic

ComboBox {
    id: control
    hoverEnabled: true
    palette.buttonText: GlassTheme.primary
    palette.dark: GlassTheme.secondary
    background: GlassSurface { implicitWidth: 140; implicitHeight: 40; recessed: true; tint: GlassTheme.inset; focused: control.activeFocus; hot: control.hovered }
    popup: Popup {
        y: control.height
        width: control.width
        topMargin: 6; bottomMargin: 6; padding: 4
        height: Math.min(contentItem.implicitHeight + topPadding + bottomPadding, control.Window.height - topMargin - bottomMargin)
        contentItem: ListView {
            implicitHeight: contentHeight; clip: true
            model: control.delegateModel; currentIndex: control.highlightedIndex; highlightMoveDuration: 0
            ScrollIndicator.vertical: ScrollIndicator {}
        }
        background: GlassSurface { tint: GlassTheme.popup }
    }
    delegate: ItemDelegate {
        id: choice
        required property int index
        width: ListView.view.width
        text: control.textAt(index)
        font.weight: control.currentIndex === index ? Font.DemiBold : Font.Normal
        highlighted: control.highlightedIndex === index
        palette.text: GlassTheme.primary; palette.highlightedText: GlassTheme.primary
        background: Rectangle {
            radius: 9; color: choice.highlighted ? GlassTheme.activeFill : "transparent"
            border.color: choice.highlighted ? GlassTheme.activeEdge : "transparent"
        }
    }
}
