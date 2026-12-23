pragma Singleton
import QtQuick

QtObject {
    // 8-digit QML literals are AARRGGBB (CSS exports RGBA).
    readonly property color canvasStart: "#070b14"
    readonly property color canvasEnd: "#0f172a"
    readonly property color ambientCyan: "#03403e"
    readonly property color ambientBlue: "#1b264c"
    readonly property color ambientIndigo: "#2b1946"
    readonly property color primary: "#f8fafc"
    readonly property color secondary: "#b3c3d7"
    readonly property color tertiary: "#94a3b8"
    readonly property color accent: "#80efe2"
    readonly property color warning: "#ffcf92"
    readonly property color danger: "#ffb4bb"
    readonly property color panel: "#0fffffff"
    readonly property color outline: "#29ffffff"
    readonly property color edge: "#40ffffff"
    readonly property color activeEdge: "#8c2dd4bf"
    readonly property color activeFill: "#322ab8a9"
    readonly property color button: "#14ffffff"
    readonly property color inset: "#75101b2b"
    readonly property color popup: "#f21a2638"
    readonly property int panelRadius: 22
    readonly property int cardRadius: 16
    readonly property int controlRadius: 14
    readonly property int motionMs: 120
    readonly property int frostPx: 24
    readonly property real saturation: 1.60
}
