import QtQuick
import QtQuick.Controls.Basic

// Three independent read-only status indicators. Inputs are published by the
// existing bridge: never probe a device to choose a glyph or start a session.
Row {
    id: row
    required property var device
    required property var host
    spacing: 5
    readonly property string adbState: device ? String(device.state || "") : ""
    readonly property string sessionState: device ? String(device.sessionState || "") : ""
    readonly property string serial: device ? String(device.serial || "") : ""
    readonly property bool detached: adbState === "offline" || adbState === "absent"
    // JSONL v1 does not promise a physical transport. Recognize explicit
    // transport info if available and network ADB endpoints by their format.
    // An opaque serial alone is not proof that the connection is via USB.
    readonly property string transport: {
        if (!device || detached) return "disconnected"
        const t = String(device.transport || "").toLowerCase()
        if (t === "usb" || ((typeof demoMode !== "undefined" && demoMode) && /^usb[0-9]+$/.test(serial))) return "usb"
        if (t === "wifi" || t === "tcp" || /(?:\._adb(?:-tls)?-connect\._tcp\.?$|:\d+$)/i.test(serial)) return "network"
        if (/^emulator-\d+$/.test(serial)) return "emulator"
        return "adb"
    }
    component Signal: Item {
        id: sign
        required property string mark
        required property string hint
        required property color ink
        implicitWidth: 23; implicitHeight: 23
        activeFocusOnTab: visible
        Accessible.role: Accessible.StaticText
        Accessible.name: hint
        Rectangle {
            anchors.fill: parent; radius: 4; color: "transparent"
            border.color: sign.activeFocus ? "#0067C0" : "transparent"; border.width: 1
            Accessible.ignored: true
        }
        FluentGlyph { anchors.centerIn: parent; glyph: sign.mark; font.pixelSize: 15; color: sign.ink }
        HoverHandler { id: hover }
        ToolTip.visible: hover.hovered || activeFocus
        ToolTip.delay: 420
        ToolTip.text: hint
    }
    Signal {
        objectName: "transportStatusIcon"
        mark: ["usb","network","emulator","disconnected"].indexOf(row.transport) < 0 ? "\uE71B"
              : row.transport === "usb" ? "\uE88E" : row.transport === "network" ? "\uE701"
              : row.transport === "emulator" ? "\uE7F4" : "\uE711"
        ink: row.detached ? "#C42B1C" : "#0067C0"
        hint: row.detached ? row.host.adbLabel(row.adbState)
              : row.transport === "usb" ? "Kết nối USB"
              : row.transport === "network" ? "Kết nối ADB qua mạng (Wi-Fi / TCP)"
              : row.transport === "emulator" ? "Kết nối trình giả lập Android"
              : "Kết nối ADB · chưa xác định USB hay Wi-Fi"
    }
    Signal {
        objectName: "authorizationStatusIcon"
        mark: row.adbState === "device" ? "\uEA18" : row.adbState === "unauthorized" ? "\uE72E" : "\uE7BA"
        ink: row.adbState === "device" ? "#0F7B0F" : row.adbState === "unauthorized" ? "#9D5D00" : "#5D5D5D"
        hint: row.adbState === "device" || row.adbState === "unauthorized"
              ? "ADB · " + row.host.adbLabel(row.adbState)
              : "Quyền ADB chưa xác định · " + row.host.adbLabel(row.adbState)
    }
    Signal {
        objectName: "sessionStatusIcon"
        mark: row.sessionState === "streaming" ? "\uE768"
              : row.sessionState === "error" ? "\uE783" : row.sessionState === "stopping" ? "\uE71A"
              : row.sessionState === "opening" || row.sessionState === "retry_wait" ? "\uE895" : "\uE7F4"
        ink: row.sessionState === "streaming" ? "#0067C0" : row.sessionState === "error" ? "#C42B1C"
             : row.sessionState === "opening" || row.sessionState === "retry_wait" || row.sessionState === "stopping" ? "#9D5D00" : "#5D5D5D"
        hint: "Phiên SDL · " + row.host.sessionLabel(row.sessionState)
        Rectangle {
            // Slash only the idle/no-session monitor; do not conflate with ADB.
            visible: !row.sessionState || row.sessionState === "idle"
            anchors.centerIn: parent; width: 16; height: 1.3
            rotation: 45; color: "#5D5D5D"; Accessible.ignored: true
        }
    }
}
