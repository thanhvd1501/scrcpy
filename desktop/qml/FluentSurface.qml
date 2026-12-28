import QtQuick
Item {
    id: surface
    property color tint: FluentTheme.panel
    property color stroke: FluentTheme.outline
    property real radius: FluentTheme.cardRadius
    property bool focused: false
    property bool hot: false
    property bool pressed: false
    property bool glow: false
    property bool shadow: true
    property bool recessed: false
    Rectangle {
        visible: surface.shadow && !surface.recessed
        x: 0; y: 1; width: parent.width; height: parent.height
        radius: surface.radius; color: "#09000000"
        Accessible.ignored: true
    }
    Rectangle {
        anchors.fill: parent
        radius: surface.radius
        color: surface.tint
        border.width: surface.focused ? 2 : 1
        border.color: surface.focused ? FluentTheme.accent : surface.stroke
        Behavior on color { ColorAnimation { duration: 85 } }
        Accessible.ignored: true
    }
}
