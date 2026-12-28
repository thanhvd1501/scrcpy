pragma Singleton
import QtQuick
QtObject {
    // Windows Settings–style light material. Static brushes do not sample desktop contents.
    readonly property color canvas: "#f3f3f3"
    readonly property color sidebar: "#f1f3f6"
    readonly property color canvasStart: "#f6f8fa"
    readonly property color canvasEnd: "#f3f3f3"
    readonly property color primary: "#1a1a1a"
    readonly property color secondary: "#5d5d5d"
    readonly property color tertiary: "#666970"
    readonly property color disabledText: "#73777d"
    readonly property color accent: "#0067c0"
    readonly property color accentHover: "#005fb8"
    readonly property color accentPressed: "#00549f"
    readonly property color success: "#0f7b0f"
    readonly property color successFill: "#dff6dd"
    readonly property color warning: "#9d5d00"
    readonly property color warningFill: "#fff4ce"
    readonly property color danger: "#c42b1c"
    readonly property color dangerFill: "#fde7e9"
    readonly property color panel: "#d9ffffff"
    readonly property color inset: "#fcffffff"
    readonly property color button: "#faffffff"
    readonly property color popup: "#fcfcfd"
    readonly property color outline: "#10000000"
    readonly property color controlOutline: "#26000000"
    readonly property color divider: "#13000000"
    readonly property color activeFill: "#e8f2fb"
    readonly property color activeEdge: "#8cb7d8"
    readonly property int panelRadius: 8
    readonly property int cardRadius: 8
    readonly property int controlRadius: 5
    readonly property int motionMs: 160
    readonly property string uiFont: {
        const names = Qt.fontFamilies()
        for (const family of ["Segoe UI Variable Text", "Segoe UI Variable", "Segoe UI", "Inter"])
            if (names.indexOf(family) >= 0) return family
        return "sans-serif"
    }
    readonly property string symbolFont: Qt.fontFamilies().indexOf("Segoe Fluent Icons") >= 0 ? "Segoe Fluent Icons" : "Segoe MDL2 Assets"
}
