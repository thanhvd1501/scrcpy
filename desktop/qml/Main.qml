import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import QtCore

ApplicationWindow {
    id: root
    objectName: "dashboardWindow"
    width: 1240; height: 800
    minimumWidth: 850; minimumHeight: 580
    visible: true
    title: "scrcpy Studio — Quản lý thiết bị"
    font.family: FluentTheme.uiFont
    font.pixelSize: 14
    color: FluentTheme.canvas
    background: Rectangle {
        gradient: Gradient {
            orientation: Gradient.Horizontal
            GradientStop { position: 0; color: "#eef2f6" }
            GradientStop { position: 0.48; color: "#f5f5f5" }
            GradientStop { position: 1; color: "#f4f5f8" }
        }
    }
    palette.window: FluentTheme.canvas
    palette.windowText: FluentTheme.primary
    palette.base: FluentTheme.panel
    palette.text: FluentTheme.primary
    palette.button: FluentTheme.panel
    palette.buttonText: FluentTheme.primary
    palette.highlight: FluentTheme.accent
    palette.highlightedText: "white"
    palette.placeholderText: FluentTheme.secondary

    readonly property color muted: FluentTheme.secondary
    readonly property color warning: FluentTheme.warning
    readonly property color danger: FluentTheme.danger
    property string selectedSerial: ""
    property string page: "devices"
    property string guideReturn: "devices"
    readonly property bool detailOpen: page === "detail"
    property bool allowClose: false
    // Shared selection identity is always the serial, never a model or the grid index.
    readonly property var selected: {
        for (const d of bridge.devices) if (d.serial === selectedSerial) return d
        return null
    }
    readonly property var filteredDevices: {
        const q = deviceFilter.text.trim().toLowerCase(), f = statusFilter.currentIndex
        return bridge.devices.filter(d => ((String(d.model || "").toLowerCase().indexOf(q) !== -1 || String(d.serial).toLowerCase().indexOf(q) !== -1)
            && (f === 0 || (f === 1 && d.state === "device") || (f === 2 && d.state !== "device")
                || (f === 3 && ["opening","streaming","retry_wait","stopping"].indexOf(d.sessionState) >= 0))))
    }
    ListModel { id: deviceTileModel; objectName: "deviceTileModel" }
    property bool tilesReady: false
    onFilteredDevicesChanged: if (tilesReady) Qt.callLater(reconcileTiles)
    function tileIndex(serial, start) {
        if (!serial) return -1
        for (let i = start || 0; i < deviceTileModel.count; ++i)
            if (deviceTileModel.get(i).tileSerial === serial) return i
        return -1
    }
    // The bridge publishes complete snapshots, including changing runtime telemetry.
    // An array model recreated every snapshot rebuilds GridView delegates and their
    // decorative Canvas textures. Keep the model itself and each serial's row stable.
    function reconcileTiles() {
        if (!tilesReady) return
        const currentSerial = list.currentIndex >= 0 && list.currentIndex < deviceTileModel.count
            ? deviceTileModel.get(list.currentIndex).tileSerial : ""
        const next = filteredDevices.map(d => ({
            tileSerial: String(d.serial),
            tileModelName: String(d.model || ""),
            tileAdbState: String(d.state || ""),
            tileSessionState: String(d.sessionState || ""),
            tileTransport: String(d.transport || "")
        }))
        const retained = new Set(next.map(d => d.tileSerial))
        // Remove absent/filtered-out serials first; surviving rows are never removed.
        for (let i = deviceTileModel.count - 1; i >= 0; --i)
            if (!retained.has(deviceTileModel.get(i).tileSerial)) deviceTileModel.remove(i)
        for (let i = 0; i < next.length; ++i) {
            const row = next[i]
            const oldIndex = tileIndex(row.tileSerial, i)
            if (oldIndex < 0) {
                deviceTileModel.insert(i, row)
            } else {
                if (oldIndex !== i) deviceTileModel.move(oldIndex, i, 1)
                // Update only changed visual roles. Metrics do not affect a tile,
                // while the detail page continues reading the original snapshot.
                const current = deviceTileModel.get(i)
                const changes = {}
                for (const role of Object.keys(row))
                    if (current[role] !== row[role]) changes[role] = row[role]
                if (Object.keys(changes).length) deviceTileModel.set(i, changes)
            }
        }
        let index = tileIndex(currentSerial, 0)
        if (index < 0) index = tileIndex(selectedSerial, 0)
        if (list.currentIndex !== index) list.currentIndex = index
    }
    function variantFor(serial) {
        let n = 0
        for (const ch of String(serial || "")) n = ((n * 31) + ch.charCodeAt(0)) >>> 0
        return n % 4
    }
    function adbLabel(state) {
        switch (state) {
        case "device": return "Đã cấp quyền"
        case "unauthorized": return "Chưa cấp quyền ADB"
        case "offline": return "Ngoại tuyến"
        case "absent": return "Không còn kết nối"
        default: return state ? String(state) : "Không rõ"
        }
    }
    function sessionLabel(state) {
        switch (state) {
        case "idle": return "Chưa mở"
        case "opening": return "Đang mở…"
        case "streaming": return "Đang truyền"
        case "retry_wait": return "Đang chờ kết nối lại"
        case "stopping": return "Đang dừng…"
        case "error": return "Lỗi phiên"
        default: return state ? String(state) : "Chưa xác định"
        }
    }
    function errorLabel(code) {
        switch (code) {
        case "initialization_failed": return "Không khởi động được. Kiểm tra codec, ADB và phiên bản client/server (" + code + ")"
        case "runtime_failed": return "Luồng video/âm thanh gặp lỗi (" + code + ")"
        case "device_not_available": return "Thiết bị không còn sẵn sàng (" + code + ")"
        case "unauthorized": return "Thiết bị chưa cấp quyền (" + code + ")"
        default: return String(code || "")
        }
    }
    function stateColor(s) { return s === "device" || s === "streaming" ? FluentTheme.success : (s === "unauthorized" || s === "retry_wait" ? warning : muted) }
    function val(x, unit) { return x === undefined || x === null || x === "" ? "N/A" : String(x) + (unit || "") }
    function openDevice(serial) {
        if (!bridge.devices.some(d => d.serial === serial)) return
        selectedSerial = serial
        list.currentIndex = tileIndex(serial, 0)
        page = "detail"
        detail.scrollToTop()
    }
    function showDevices() {
        page = "devices"
        let i = tileIndex(selectedSerial, 0)
        if (i >= 0) { list.currentIndex = i; list.positionViewAtIndex(i, GridView.Contain) }
        list.forceActiveFocus(Qt.OtherFocusReason)
    }
    function goBack() {
        if (page === "guide" && guideReturn === "detail" && selectedSerial) { page = "detail"; detail.scrollToTop() }
        else showDevices()
    }
    function openAdbHelp() { if (page !== "guide") { guideReturn = page; page = "guide" } }
    function confirmStop() { if (selected && selected.recording) stopDialog.open(); else if (selected) bridge.stopSession(selectedSerial) }
    function confirmRetry() { retryDialog.open() }
    function confirmSave() { saveDialog.open() }
    function beginClose() { bridge.shutdown() }
    Settings {
        id: layoutSettings; category: "DashboardLayoutV1"
        property alias windowWidth: root.width
        property alias windowHeight: root.height
        property int deviceStatusFilter: 0
    }
    Component.onCompleted: {
        if (width < minimumWidth) width = 1240
        if (height < minimumHeight) height = 800
        statusFilter.currentIndex = Math.min(3, Math.max(0,layoutSettings.deviceStatusFilter))
        tilesReady = true
        reconcileTiles()
    }
    Connections {
        target: bridge
        function onShutdownFinished() { root.allowClose = true; Qt.callLater(function() { root.close() }) }
        function onShutdownTimeout() { forceDialog.open() }
    }
    onClosing: function(e) {
        if (allowClose) return
        e.accepted = false
        if (bridge.shuttingDown) return
        if (bridge.anySessionsActive) closeDialog.open()
        else beginClose()
    }
    Shortcut { sequence: "Alt+Left"; enabled: root.page !== "devices" && !closeDialog.visible && !forceDialog.visible && !stopDialog.visible && !retryDialog.visible && !saveDialog.visible; onActivated: root.goBack() }

    header: Rectangle {
        height: 55; color: "#dff4f6f9"
        Rectangle { height: 1; color: "#14000000"; anchors { bottom: parent.bottom; left: parent.left; right: parent.right } }
        RowLayout {
            anchors { left: parent.left; leftMargin: 12; verticalCenter: parent.verticalCenter }
            spacing: 9
            ToolButton {
                id: back; objectName: "backButton"; implicitWidth: 32; implicitHeight: 32; enabled: root.page !== "devices"
                Accessible.name: "Quay lại"; hoverEnabled: true; onClicked: root.goBack()
                ToolTip.visible: hovered || visualFocus; ToolTip.text: "Quay lại (Alt+←)"; ToolTip.delay: 400
                contentItem: FluentGlyph { glyph: "\uE72B"; font.pixelSize: 17; color: back.enabled ? FluentTheme.primary : "#99000000"; horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter }
                background: Rectangle { radius: 5; color: back.down ? "#d7dfe6" : back.hovered && back.enabled ? "#e2e7ed" : "transparent"; border.color: back.visualFocus ? FluentTheme.accent : "transparent" }
            }
            Image { source: "qrc:/branding/scrcpy-studio-256.png"; Layout.preferredWidth: 24; Layout.preferredHeight: 24; smooth: true; mipmap: true; Accessible.ignored: true }
            Label { text: "scrcpy Studio"; font.pixelSize: 13; font.weight: Font.DemiBold }
        }
        FluentField {
            id: deviceFilter; objectName: "deviceFilter"; anchors.centerIn: parent
            width: Math.min(430, parent.width * 0.39); height: 34; pill: true; symbol: "\uE721"
            placeholderText: "Tìm tên hoặc mã thiết bị..."; Accessible.name: "Tìm thiết bị"; selectByMouse: true
            onTextEdited: { if (root.page !== "devices") root.page = "devices" }
            Keys.onEscapePressed: clear()
        }
        Label {
            anchors { right: parent.right; rightMargin: 20; verticalCenter: parent.verticalCenter }
            visible: demoMode; text: root.width < 1050 ? "DỮ LIỆU MẪU" : "Dữ liệu mẫu · không kết nối điện thoại"
            font.pixelSize: 11; color: FluentTheme.secondary
        }
    }
    footer: Rectangle {
        height: 30; color: "#f2f5f7"
        Rectangle { height: 1; color: "#16000000"; anchors { top: parent.top; left: parent.left; right: parent.right } }
        RowLayout {
            anchors.fill: parent; anchors.leftMargin: 16; anchors.rightMargin: 16
            Label { text: "VIDEO NATIVE • Cửa sổ SDL riêng"; font.pixelSize: 11; font.weight: Font.DemiBold; color: "#19653d" }
            Item { Layout.fillWidth: true }
            Label { text: "JSONL v1 · Không chuyển hình qua Dashboard"; font.pixelSize: 11; color: root.muted }
        }
    }
    RowLayout {
        anchors.fill: parent; spacing: 0
        Item {
            id: rail; Layout.preferredWidth: root.width < 1000 ? 178 : 208; Layout.fillHeight: true
            Rectangle { anchors { right: parent.right; top: parent.top; bottom: parent.bottom }
                width: 1; color: "#12000000" }
            ColumnLayout {
                anchors.fill: parent; anchors.leftMargin: 9; anchors.rightMargin: 9; anchors.topMargin: 21; anchors.bottomMargin: 14; spacing: 3
                RowLayout {
                    Layout.fillWidth: true; Layout.leftMargin: 5; Layout.rightMargin: 4; Layout.bottomMargin: 20; spacing: 10
                    Image { source: "qrc:/branding/scrcpy-studio-256.png"; Layout.preferredWidth: 40; Layout.preferredHeight: 40; smooth: true; mipmap: true; Accessible.ignored: true }
                    ColumnLayout {
                        Layout.fillWidth: true; spacing: 1
                        Label { text: "scrcpy Studio"; font.pixelSize: 17; font.weight: Font.DemiBold }
                        Label { Layout.fillWidth: true; text: "ĐIỀU KHIỂN NHIỀU THIẾT BỊ · ADB"; font.pixelSize: 9; font.letterSpacing: 0.45; wrapMode: Text.WordWrap; color: root.muted }
                    }
                }
                NavItem { Layout.fillWidth: true; objectName: "devicesNav"; text: "Thiết bị"; glyph: "\uE8EA"; current: root.page !== "guide"; onClicked: root.showDevices() }
                NavItem { Layout.fillWidth: true; objectName: "guideNav"; text: "Hướng dẫn ADB"; glyph: "\uE736"; current: root.page === "guide"; onClicked: root.openAdbHelp() }
                Item { Layout.fillHeight: true }
            }
        }
        StackLayout {
            id: pages; objectName: "pages"; Layout.fillWidth: true; Layout.fillHeight: true
            currentIndex: root.page === "guide" ? 2 : root.detailOpen ? 1 : 0
            onCurrentIndexChanged: transitionIn.restart()
            NumberAnimation { id: transitionIn; target: pages; property: "opacity"; from: 0.76; to: 1; duration: 165; easing.type: Easing.OutCubic }
            Item {
                id: master; objectName: "masterPage"
                ColumnLayout {
                    id: masterColumn
                    anchors.fill: parent; anchors.leftMargin: root.width < 1000 ? 18 : 28; anchors.rightMargin: anchors.leftMargin; anchors.topMargin: 24; spacing: 12
                    RowLayout {
                        Layout.fillWidth: true; spacing: 10
                        Label { text: "Thiết bị"; font.pixelSize: 29; font.weight: Font.DemiBold }
                        Rectangle {
                            implicitWidth: countLabel.implicitWidth + 18; implicitHeight: 23; radius: 11; color: "#e6ebef"
                            Label { id: countLabel; anchors.centerIn: parent; text: root.filteredDevices.length + " thiết bị"; font.pixelSize: 12; color: "#344655" }
                        }
                        Item { Layout.fillWidth: true }
                        Rectangle {
                            implicitWidth: managerLabel.implicitWidth + 32; implicitHeight: 26; radius: 13
                            color: bridge.connected && !bridge.shuttingDown ? FluentTheme.successFill : FluentTheme.warningFill
                            Row { anchors.centerIn: parent; spacing: 6
                                Rectangle { width: 6; height: 6; radius: 3; anchors.verticalCenter: parent.verticalCenter; color: managerLabel.color }
                                Label { id: managerLabel; text: bridge.shuttingDown ? "Đang đóng phiên…" : bridge.connected ? "Bộ quản lý đã kết nối" : "Bộ quản lý chưa kết nối"; font.pixelSize: 12; color: bridge.connected && !bridge.shuttingDown ? FluentTheme.success : FluentTheme.warning }
                            }
                        }
                    }
                    Label { Layout.fillWidth: true; text: "Chọn một thiết bị hoặc bấm biểu tượng bánh răng để cấu hình và điều khiển."; wrapMode: Text.WordWrap; color: root.muted }
                    Label { objectName: "listBridgeError"; Layout.fillWidth: true; visible: bridge.error.length > 0; text: "Bộ quản lý: " + root.errorLabel(bridge.error); wrapMode: Text.WordWrap; color: root.danger; textFormat: Text.PlainText }
                    RowLayout {
                        Layout.fillWidth: true; spacing: 8
                        Label { text: "Danh sách thiết bị"; Layout.fillWidth: true; font.pixelSize: root.width < 950 ? 16 : 18; font.weight: Font.DemiBold }
                        FluentComboBox {
                            id: statusFilter; objectName: "statusFilter"; Layout.preferredWidth: root.width < 950 ? 130 : 170
                            model: ["Tất cả", "Đã cấp quyền", "Ngoại tuyến / chưa cấp quyền", "Phiên đang hoạt động"]
                            Accessible.name: "Lọc trạng thái thiết bị"; onActivated: layoutSettings.deviceStatusFilter = currentIndex
                        }
                        FluentButton { objectName: "refreshButton"; text: "Làm mới"; symbol: "\uE72C"; enabled: !bridge.shuttingDown; onClicked: bridge.refresh() }
                        FluentButton { text: "Hướng dẫn ADB"; onClicked: root.openAdbHelp() }
                    }
                    GridView {
                        id: list; objectName: "deviceList"; Layout.fillWidth: true; Layout.fillHeight: true
                        clip: true; currentIndex: -1; activeFocusOnTab: true
                        model: deviceTileModel; keyNavigationEnabled: true; boundsBehavior: Flickable.StopAtBounds
                        readonly property real gap: 12
                        readonly property real usableWidth: Math.max(1, width - 8)
                        readonly property int cols: Math.max(1, Math.floor(usableWidth / (220 + gap)))
                        cellWidth: Math.floor(usableWidth / cols)
                        cellHeight: 184 + gap
                        Accessible.name: "Danh sách thiết bị ADB"
                        Keys.onReturnPressed: if (currentIndex >= 0 && currentIndex < count) root.openDevice(deviceTileModel.get(currentIndex).tileSerial)
                        Keys.onEnterPressed: if (currentIndex >= 0 && currentIndex < count) root.openDevice(deviceTileModel.get(currentIndex).tileSerial)
                        ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
                        delegate: DeviceTile {
                            required property string tileSerial
                            required property string tileModelName
                            required property string tileAdbState
                            required property string tileSessionState
                            required property string tileTransport
                            required property int index
                            device: ({ serial: tileSerial, model: tileModelName, state: tileAdbState,
                                       sessionState: tileSessionState, transport: tileTransport })
                            host: root; rowIndex: index
                            width: list.cellWidth - list.gap; height: list.cellHeight - list.gap
                        }
                        footer: Item {
                            width: list.usableWidth; implicitHeight: content.implicitHeight + 24; height: implicitHeight
                            ColumnLayout {
                                id: content; width: parent.width; spacing: 9
                                Label { Layout.fillWidth: true; visible: list.count === 0; text: deviceFilter.text.length || statusFilter.currentIndex ? "Không tìm thấy" : "Chưa có thiết bị"; font.pixelSize: 16; font.bold: true }
                                Label { Layout.fillWidth: true; visible: list.count === 0; text: "Kiểm tra cáp USB, quyền ADB hoặc kết nối Wi-Fi đã được phép trước đó."; color: root.muted; wrapMode: Text.WordWrap }
                                Label { text: "Hướng dẫn kết nối"; font.weight: Font.DemiBold; font.pixelSize: 17; topPadding: 4 }
                                ItemDelegate {
                                    id: helpRow; Layout.fillWidth: true; implicitHeight: 58; leftPadding: 16; rightPadding: 16
                                    Accessible.name: "Cách kết nối USB / Wi-Fi"; hoverEnabled: true; onClicked: root.openAdbHelp()
                                    background: Rectangle { radius: 8; color: helpRow.hovered ? "#fdfefe" : FluentTheme.panel; border.color: helpRow.visualFocus ? FluentTheme.accent : "#13000000" }
                                    contentItem: RowLayout {
                                        spacing: 13
                                        FluentGlyph { glyph: "\uE774"; Layout.preferredWidth: 22; Layout.maximumWidth: 22; color: FluentTheme.accent; font.pixelSize: 18 }
                                        ColumnLayout { Layout.fillWidth: true; spacing: 2; Label { text: "Cách kết nối USB / Wi-Fi"; font.weight: Font.DemiBold } Label { text: "Hướng dẫn kết nối nhanh thiết bị"; font.pixelSize: 12; color: root.muted } }
                                        FluentGlyph { glyph: "\uE76C"; Layout.preferredWidth: 16; Layout.maximumWidth: 16; font.pixelSize: 12; color: root.muted }
                                    }
                                }
                                Label { text: "Chọn đúng mã thiết bị (serial). Hai thiết bị cùng tên không thay thế cho nhau."; color: root.muted; font.pixelSize: 12; Layout.fillWidth: true; wrapMode: Text.WordWrap }
                            }
                        }
                    }
                }
            }
            Item {
                objectName: "detailPage"
                DeviceDetail {
                    id: detail; anchors.fill: parent; host: root
                    anchors.leftMargin: root.width < 1000 ? 18 : 28
                    anchors.rightMargin: anchors.leftMargin - 10
                    anchors.topMargin: 16; anchors.bottomMargin: 4
                }
            }
            ScrollView {
                objectName: "guidePage"; clip: true; padding: root.width < 1000 ? 18 : 28; contentWidth: availableWidth
                id: guide; ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
                ColumnLayout {
                    width: guide.availableWidth; spacing: 14
                    FluentButton { symbol: "\uE72B"; text: root.guideReturn === "detail" ? "Phiên điều khiển" : "Thiết bị"; onClicked: root.goBack() }
                    Label { text: "Hướng dẫn ADB"; font.pixelSize: 28; font.weight: Font.DemiBold }
                    Label { text: "Kết nối bằng ADB"; color: root.muted; font.pixelSize: 16 }
                    Repeater {
                        model: [
                            {icon: "\uE88E", title: "USB", body: "Cắm cáp có truyền dữ liệu. Trên điện thoại, chỉ bấm xác nhận gỡ lỗi USB nếu nhận ra máy tính."},
                            {icon: "\uE701", title: "Wi-Fi", body: "Dùng Android Wireless debugging trên mạng đáng tin cậy; chạy adb pair IP:PORT và nhập mã ghép đôi trong terminal. Sau đó adb connect IP:PORT kết nối được cấp phép."}
                        ]
                        delegate: Rectangle {
                            required property var modelData; Layout.fillWidth: true; implicitHeight: guideRow.implicitHeight + 28
                            radius: 8; color: FluentTheme.panel; border.color: FluentTheme.outline
                            RowLayout {
                                id: guideRow; anchors.fill: parent; anchors.margins: 14; spacing: 15
                                FluentGlyph { glyph: modelData.icon; color: FluentTheme.accent; font.pixelSize: 20 }
                                ColumnLayout { Layout.fillWidth: true; spacing: 4
                                    Label { text: modelData.title; font.weight: Font.DemiBold; font.pixelSize: 16 }
                                    Label { text: modelData.body; Layout.fillWidth: true; wrapMode: Text.WordWrap; color: root.muted }
                                }
                            }
                        }
                    }
                    Label { Layout.fillWidth: true; wrapMode: Text.WordWrap; color: root.muted; text: "Dashboard chỉ liệt kê kết nối có sẵn khi Làm mới. Không tự bật gỡ lỗi, không tự ghép đôi, không đoán mã, không đổi cài đặt điện thoại. Nếu mã thiết bị Wi-Fi thay đổi, hãy chọn lại thủ công." }
                }
            }
        }
    }

    FluentDialog {
        id: saveDialog; objectName: "saveDialog"; title: "Xác nhận lưu profile"; modal: true; standardButtons: Dialog.Ok | Dialog.Cancel
        width: Math.min(root.width - 60, 540); anchors.centerIn: Overlay.overlay
        contentItem: Label { text: "Chỉ lưu khi bạn tin cậy tệp chương trình và các đường dẫn. Bản lưu được tạo riêng, không ghi đè profile của phiên đang chạy. Muốn áp dụng cho đúng máy đó, phải dừng và mở lại.\nNếu phiên đang ghi được mở lại, hệ thống tạo một tệp mới, không nối vào tệp cũ."; wrapMode: Text.WordWrap }
        onAccepted: if (!bridge.shuttingDown && profiles.valid && !profiles.busy) profiles.save()
    }
    FluentDialog {
        id: stopDialog; title: "Dừng phiên đang ghi?"; modal: true; standardButtons: Dialog.Ok | Dialog.Cancel
        property string targetSerial: ""
        onAboutToShow: targetSerial = root.selectedSerial
        width: Math.min(root.width - 60, 490); anchors.centerIn: Overlay.overlay
        contentItem: Label { text: "Dừng để đóng và hoàn tất tệp ghi hiện tại. Mở lại phiên sẽ tạo một tệp mới."; wrapMode: Text.WordWrap }
        onAccepted: if (targetSerial.length) bridge.stopSession(targetSerial)
    }
    FluentDialog {
        id: retryDialog; title: "Thử lại phiên?"; modal: true; standardButtons: Dialog.Ok | Dialog.Cancel
        property string targetSerial: ""
        onAboutToShow: targetSerial = root.selectedSerial
        width: Math.min(root.width - 60, 490); anchors.centerIn: Overlay.overlay
        contentItem: Label { text: "Thử mở lại đúng thiết bị và profile của phiên trước. Nếu bật ghi, bộ quản lý tạo tệp riêng mới."; wrapMode: Text.WordWrap }
        onAccepted: if (targetSerial.length) bridge.retrySession(targetSerial)
    }
    FluentDialog {
        id: closeDialog; objectName: "confirmCloseDialog"; title: "Đóng Dashboard và mọi phiên đang mở?"; modal: true; standardButtons: Dialog.Ok | Dialog.Cancel
        width: Math.min(root.width - 60, 510); anchors.centerIn: Overlay.overlay
        contentItem: Label { text: "Các phiên được yêu cầu dừng an toàn để hoàn tất bản ghi. Cửa sổ sẽ đóng sau khi bộ quản lý dừng."; wrapMode: Text.WordWrap }
        onAccepted: root.beginClose()
    }
    FluentDialog {
        id: forceDialog; title: "Bộ quản lý chưa dừng"; modal: true; standardButtons: Dialog.Yes | Dialog.No
        width: Math.min(root.width - 60, 510); anchors.centerIn: Overlay.overlay
        contentItem: Label { text: "Bạn có muốn buộc đóng tiến trình quản lý không? Bản ghi có thể chưa hoàn chỉnh. Chọn Không để tiếp tục chờ."; wrapMode: Text.WordWrap; color: root.warning }
        onAccepted: bridge.forceShutdown()
    }
}
