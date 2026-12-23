import QtQuick

// Lightweight glass material. Components keep their native input handlers.
Item {
    id: shell
    property real radius: GlassTheme.controlRadius
    property color tint: GlassTheme.panel
    property color stroke: GlassTheme.outline
    property bool focused: false
    property bool hot: false
    property bool pressed: false
    property bool recessed: false
    property bool glow: false

    Rectangle {
        visible: shell.glow
        anchors.fill: parent; anchors.margins: -1
        radius: shell.radius + 1
        color: "transparent"; border.color: "#282dd4bf"; border.width: 2
    }
    Rectangle {
        anchors.fill: parent; radius: shell.radius; color: shell.tint
        Behavior on color { ColorAnimation { duration: GlassTheme.motionMs } }
    }
    Rectangle {
        anchors.fill: parent; radius: shell.radius
        gradient: Gradient {
            GradientStop { position: 0.0; color: shell.recessed ? "#1d030914" : shell.pressed ? "#1affffff" : shell.hot ? "#32ffffff" : "#16ffffff" }
            GradientStop { position: 0.22; color: shell.recessed ? "#14030914" : "#0bffffff" }
            GradientStop { position: 0.70; color: "#00ffffff" }
            GradientStop { position: 1.0; color: shell.recessed ? "#08ffffff" : "#13040c1c" }
        }
    }
    Rectangle {
        anchors.fill: parent; anchors.margins: 1; radius: Math.max(0, shell.radius - 1)
        color: "transparent"; border.color: shell.recessed ? "#33101928" : "#0fffffff"
    }
    BorderImage {
        anchors.fill: parent
        visible: shell.radius > 0 && !shell.recessed
        source: shell.radius >= 20 ? "art/bevel-pane.png" : shell.radius >= 16 ? "art/bevel-card.png" : shell.radius >= 11 ? "art/bevel-control.png" : "art/bevel-tiny.png"
        // Fixed-size corners preserve the reflected rim at every window size.
        border.left: Math.min(Math.ceil(shell.radius + 3), Math.max(0, Math.floor(width/2)-1)); border.right: border.left
        border.top: Math.min(Math.ceil(shell.radius + 3), Math.max(0, Math.floor(height/2)-1)); border.bottom: border.top
        opacity: shell.glow || shell.hot ? 0.94 : 0.60
        Behavior on opacity { NumberAnimation { duration: GlassTheme.motionMs } }
    }
    Rectangle {
        anchors.top: parent.top; anchors.topMargin: 1; anchors.horizontalCenter: parent.horizontalCenter
        width: Math.max(0, parent.width - 2*shell.radius); height: 1
        gradient: Gradient {
            orientation: Gradient.Horizontal
            GradientStop { position: 0; color: "#00ffffff" }
            GradientStop { position: 0.19; color: shell.recessed ? "#12ffffff" : GlassTheme.edge }
            GradientStop { position: 0.78; color: "#16ffffff" }
            GradientStop { position: 1; color: "#00ffffff" }
        }
    }
    Rectangle {
        anchors.fill: parent; radius: shell.radius; color: "transparent"
        border.width: shell.focused || shell.glow ? 2 : 1
        border.color: shell.focused ? GlassTheme.accent : shell.stroke
        Behavior on border.color { ColorAnimation { duration: GlassTheme.motionMs } }
    }
}
