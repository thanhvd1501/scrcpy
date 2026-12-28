pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
ComboBox {
    id: control
    hoverEnabled: true
    leftPadding: 10; rightPadding: 32
    palette.buttonText: enabled ? FluentTheme.primary : FluentTheme.disabledText
    contentItem: Text {
        text: control.displayText; font: control.font
        color: control.palette.buttonText; elide: Text.ElideRight; textFormat: Text.PlainText
        verticalAlignment: Text.AlignVCenter
    }
    indicator: Text {
        x: control.width-width-11; y: (control.height-height)/2
        text: "\uE70D"; color: control.palette.buttonText; font.family: FluentTheme.symbolFont; font.pixelSize: 12
        Accessible.ignored: true
    }
    background: FluentSurface {
        implicitWidth: 132; implicitHeight: 34
        radius: FluentTheme.controlRadius; shadow: false; stroke: FluentTheme.controlOutline
        tint: !control.enabled ? "#f1f1f1" : control.down ? "#edf0f3" : control.hovered ? "white" : FluentTheme.inset
        focused: control.visualFocus
    }
    popup: Popup {
        y: control.height + 2; width: control.width
        topMargin: 6; bottomMargin: 6; padding: 4
        height: Math.min(contentItem.implicitHeight + topPadding + bottomPadding, 320)
        contentItem: ListView {
            implicitHeight: contentHeight; clip: true
            model: control.delegateModel; currentIndex: control.highlightedIndex; highlightMoveDuration: 0
            ScrollIndicator.vertical: ScrollIndicator {}
        }
        background: FluentSurface { tint: FluentTheme.popup; stroke: FluentTheme.controlOutline }
    }
    delegate: ItemDelegate {
        id: choice
        required property int index
        width: ListView.view.width
        text: control.textAt(index); font.weight: control.currentIndex === index ? Font.DemiBold : Font.Normal
        implicitHeight: 34; highlighted: control.highlightedIndex === index
        palette.text: FluentTheme.primary; palette.highlightedText: FluentTheme.primary
        background: Rectangle {
            radius: FluentTheme.controlRadius
            color: choice.highlighted ? FluentTheme.activeFill : "transparent"
            Rectangle {
                anchors.left: parent.left; anchors.verticalCenter: parent.verticalCenter
                width: 3; height: 15; radius: 1.5
                color: FluentTheme.accent; visible: control.currentIndex === choice.index
            }
        }
    }
}
