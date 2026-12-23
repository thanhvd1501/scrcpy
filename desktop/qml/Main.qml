import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import QtCore

ApplicationWindow {
    id: root
    objectName: "dashboardWindow"
    width: 1240
    height: 800
    minimumWidth: 850
    minimumHeight: 580
    visible: true
    title: "scrcpy Studio — Quản lý thiết bị"
    color: GlassTheme.canvasStart
    background: Image {
        id: studioCanvas
        source: "art/studio-canvas.jpg"
        fillMode: Image.Stretch; smooth: true; asynchronous: false
    }
    font.family: "Segoe UI"
    font.pixelSize: 14

    palette.window: GlassTheme.canvasEnd
    palette.windowText: GlassTheme.primary
    palette.base: GlassTheme.inset
    palette.text: GlassTheme.primary
    palette.button: GlassTheme.button
    palette.buttonText: GlassTheme.primary
    palette.highlight: GlassTheme.accent
    palette.highlightedText: GlassTheme.canvasStart
    palette.mid: GlassTheme.outline
    palette.placeholderText: GlassTheme.tertiary

    readonly property color borderColor: GlassTheme.outline
    readonly property color muted: GlassTheme.secondary
    readonly property color accent: GlassTheme.accent
    readonly property color warning: GlassTheme.warning
    readonly property color danger: GlassTheme.danger
    property string selectedSerial: ""
    property bool allowClose: false
    property bool formReady: false
    readonly property var selected: {
        for (let i = 0; i < bridge.devices.length; ++i) {
            if (bridge.devices[i].serial === selectedSerial)
                return bridge.devices[i]
        }
        return null
    }
    readonly property bool canStart: bridge.connected && !bridge.shuttingDown && selected !== null
                                     && selected.state === "device" && ["idle", "error"].indexOf(selected.sessionState) >= 0
                                     && profiles.valid && !profiles.dirty && !profiles.busy && bitrateField.acceptableInput
    readonly property bool canStop: selected !== null && !bridge.shuttingDown
                                    && ["opening", "streaming", "retry_wait"].indexOf(selected.sessionState) >= 0
    readonly property bool canRetry: selected !== null && selected.state === "device" && bridge.connected
                                     && !bridge.shuttingDown && !!selected.retryAvailable
                                     && (selected.sessionState === "retry_wait" || selected.sessionState === "error"
                                         || (selected.sessionState === "idle" && !!selected.error))
    readonly property var filteredDevices: {
        const q = deviceFilter.text.trim().toLowerCase()
        const f = statusFilter.currentIndex
        return bridge.devices.filter(function(d) {
            return (String(d.model || "").toLowerCase().indexOf(q) !== -1 || String(d.serial).toLowerCase().indexOf(q) !== -1)
                    && (f === 0 || (f === 1 && d.state === "device")
                        || (f === 2 && d.state !== "device")
                        || (f === 3 && ["opening", "streaming", "retry_wait", "stopping"].indexOf(d.sessionState) >= 0))
        })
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
    function stateColor(s) { return s === "device" || s === "streaming" ? accent : (s === "unauthorized" || s === "retry_wait" ? warning : muted) }
    function val(x, suffix) {
        return x === undefined || x === null || x === "" ? "N/A" : String(x) + (suffix || "")
    }
    component SessionOption: GlassCheck {
        required property string optionKey
        required property string hint
        property bool deviceAction: false
        property bool windowAction: false
        readonly property var options: profiles.sessionOptions
        readonly property bool usesDevice: !!(options.turn_screen_off || options.stay_awake
                                            || options.power_off_on_close || options.show_touches)
        objectName: "option_" + optionKey
        Layout.fillWidth: true
        checked: !!options[optionKey]
        enabled: (!deviceAction || !options.no_control) && (!windowAction || !profiles.audioOnly)
                 && (optionKey !== "no_control" || !usesDevice)
        Accessible.name: text
        Accessible.description: hint
        ToolTip.visible: hovered || visualFocus
        ToolTip.delay: 500
        ToolTip.text: hint
        onClicked: profiles.setSessionOption(optionKey, checked)
    }
    function syncForm() {
        if (!formReady) return
        binaryField.text = profiles.binary
        recordDirField.text = profiles.recordDir
        fpsField.value = profiles.fps
        bitrateField.text = String(profiles.bitrate)
        let i = codecField.find(profiles.codec)
        codecField.currentIndex = i < 0 ? 0 : i
        audioField.checked = profiles.audioOnly
    }
    function stageForm() {
        if (!formReady || profiles.busy || bridge.shuttingDown) return
        if (!bitrateField.acceptableInput) return
        profiles.setDraft(binaryField.text.trim(), recordDirField.text.trim(), fpsField.value,
                          Number(bitrateField.text), codecField.currentText, audioField.checked)
    }
    function beginClose() {
        layoutSettings.splitState = split.saveState()
        bridge.shutdown()
    }

    Settings {
        id: layoutSettings
        category: "DashboardLayoutV1"
        property alias windowWidth: root.width
        property alias windowHeight: root.height
        property var splitState
        property int deviceStatusFilter: 0
    }
    Component.onCompleted: {
        if (width < minimumWidth) width = 1240
        if (height < minimumHeight) height = 800
        if (layoutSettings.splitState !== undefined) split.restoreState(layoutSettings.splitState)
        statusFilter.currentIndex = Math.min(3, Math.max(0, layoutSettings.deviceStatusFilter))
        formReady = true
        syncForm()
    }
    Connections {
        target: profiles
        function onChanged() { root.syncForm() }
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

    header: GlassSurface {
        height: 74
        radius: 0
        tint: "#51101c2d"
        RowLayout {
            anchors.fill: parent
            anchors.margins: 18
            spacing: 14
            Image {
                Layout.preferredWidth: 42; Layout.preferredHeight: 42
                source: "qrc:/branding/scrcpy-studio-256.png"
                fillMode: Image.PreserveAspectFit; smooth: true; mipmap: true
                Accessible.ignored: true
            }
            ColumnLayout {
                spacing: 3
                Label { text: "scrcpy Studio"; font.pixelSize: 23; font.bold: true }
                Label { text: "ĐIỀU KHIỂN NHIỀU THIẾT BỊ  ·  ADB"; color: root.muted; font.pixelSize: 11; font.letterSpacing: 0.7 }
            }
            Item { Layout.fillWidth: true }
            Rectangle { width: 9; height: 9; radius: 5; color: bridge.connected ? root.accent : root.warning }
            Label { visible: demoMode; text: root.width < 1080 ? "DỮ LIỆU MẪU" : "Dữ liệu mẫu · không kết nối điện thoại"; color: root.warning; font.bold: true }
            Label { text: bridge.shuttingDown ? "Đang đóng phiên…" : bridge.connected ? (root.width < 1080 ? "Đã kết nối" : "Bộ quản lý đã kết nối") : (root.width < 1080 ? "Mất kết nối" : "Bộ quản lý chưa kết nối"); color: bridge.connected ? root.accent : root.warning }
            GlassButton { text: "Hướng dẫn ADB"; onClicked: adbDialog.open(); Accessible.name: text }
        }
    }
    footer: GlassSurface {
        height: 38
        radius: 0
        tint: "#65101c2d"
        RowLayout {
            anchors.fill: parent; anchors.leftMargin: 15; anchors.rightMargin: 15
            Label { text: "VIDEO NATIVE • Cửa sổ SDL riêng"; color: root.accent; font.bold: true; font.pixelSize: 12 }
            Item { Layout.fillWidth: true }
            Label { text: "JSONL v1 · Không chuyển hình qua Dashboard"; color: root.muted; font.pixelSize: 12 }
        }
    }

    SplitView {
        id: split
        objectName: "dashboardSplit"
        anchors.fill: parent
        anchors.margins: 13
        orientation: Qt.Horizontal
        handle: Rectangle { implicitWidth: 7; color: SplitHandle.pressed ? root.accent : SplitHandle.hovered ? root.borderColor : "transparent"; radius: 3 }
        GlassPanel {
            canvasItem: studioCanvas
            SplitView.preferredWidth: 350
            SplitView.minimumWidth: 270
            SplitView.maximumWidth: Math.min(root.width * 0.63, 540)
            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 16
                spacing: 11
                RowLayout {
                    Layout.fillWidth: true
                    Label { text: "Thiết bị"; font.pixelSize: 23; font.bold: true; Layout.fillWidth: true }
                    Label { text: String(filteredDevices.length); color: root.accent; font.bold: true }
                    GlassButton { objectName: "refreshButton"; text: "Làm mới"; enabled: !bridge.shuttingDown; onClicked: bridge.refresh() }
                }
                GlassField {
                    id: deviceFilter
                    objectName: "deviceFilter"
                    Layout.fillWidth: true
                    placeholderText: "Tìm tên hoặc mã thiết bị…"
                    Accessible.name: "Tìm thiết bị"
                    selectByMouse: true
                    Keys.onEscapePressed: clear()
                }
                GlassComboBox {
                    id: statusFilter
                    objectName: "statusFilter"
                    Layout.fillWidth: true
                    model: ["Tất cả", "Đã cấp quyền", "Ngoại tuyến / chưa cấp quyền", "Phiên đang hoạt động"]
                    Accessible.name: "Lọc trạng thái thiết bị"
                    onActivated: layoutSettings.deviceStatusFilter = currentIndex
                }
                Label {
                    Layout.fillWidth: true
                    text: "Chọn đúng mã thiết bị (serial). Hai thiết bị cùng tên không thay thế cho nhau."
                    wrapMode: Text.WordWrap
                    color: root.muted
                    font.pixelSize: 12
                }
                Rectangle { Layout.fillWidth: true; height: 1; color: root.borderColor }
                ListView {
                    id: list
                    objectName: "deviceList"
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    spacing: 8
                    clip: true
                    model: root.filteredDevices
                    currentIndex: -1
                    activeFocusOnTab: true
                    Accessible.name: "Danh sách thiết bị ADB"
                    Keys.onReturnPressed: if (currentIndex >= 0) root.selectedSerial = root.filteredDevices[currentIndex].serial
                    Keys.onEnterPressed: if (currentIndex >= 0) root.selectedSerial = root.filteredDevices[currentIndex].serial
                    ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
                    delegate: ItemDelegate {
                        id: row
                        required property var modelData
                        required property int index
                        objectName: "deviceRow_" + index
                        width: list.width - 8
                        height: contentItem.implicitHeight + 24
                        highlighted: root.selectedSerial === modelData.serial
                        onClicked: { root.selectedSerial = modelData.serial; list.currentIndex = index }
                        Accessible.name: String(modelData.model || "Thiết bị") + ", " + modelData.serial + ", " + root.adbLabel(modelData.state) + ", " + root.sessionLabel(modelData.sessionState)
                        background: GlassSurface {
                            radius: GlassTheme.cardRadius
                            tint: row.highlighted ? GlassTheme.activeFill : row.hovered ? "#22ffffff" : GlassTheme.panel
                            stroke: row.highlighted ? GlassTheme.activeEdge : GlassTheme.outline
                            glow: row.highlighted; focused: row.visualFocus; hot: row.hovered
                        }
                        contentItem: ColumnLayout {
                            spacing: 5
                            Label { text: String(row.modelData.model || "Thiết bị Android"); Layout.fillWidth: true; wrapMode: Text.WrapAnywhere; font.bold: true; font.pixelSize: 15; color: GlassTheme.primary; textFormat: Text.PlainText }
                            Label { text: String(row.modelData.serial); Layout.fillWidth: true; wrapMode: Text.WrapAnywhere; color: root.muted; font.pixelSize: 12; textFormat: Text.PlainText }
                            Label { text: root.adbLabel(row.modelData.state); Layout.fillWidth: true; wrapMode: Text.WordWrap; color: root.stateColor(row.modelData.state); font.pixelSize: 12 }
                            Label { text: root.sessionLabel(row.modelData.sessionState); Layout.fillWidth: true; wrapMode: Text.WordWrap; color: root.stateColor(row.modelData.sessionState); font.bold: true; font.pixelSize: 12 }
                        }
                    }
                    Column {
                        anchors.centerIn: parent
                        width: parent.width - 16
                        visible: list.count === 0
                        spacing: 9
                        Label { width: parent.width; horizontalAlignment: Text.AlignHCenter; text: deviceFilter.text.length || statusFilter.currentIndex ? "Không tìm thấy" : "Chưa có thiết bị"; font.bold: true; font.pixelSize: 17; wrapMode: Text.WordWrap }
                        Label { width: parent.width; horizontalAlignment: Text.AlignHCenter; text: "Kiểm tra cáp USB, quyền ADB hoặc kết nối Wi-Fi đã được phép trước đó."; color: root.muted; wrapMode: Text.WordWrap }
                    }
                }
                GlassButton { text: "Cách kết nối USB / Wi-Fi"; Layout.fillWidth: true; onClicked: adbDialog.open() }
            }
        }
        GlassPanel {
            canvasItem: studioCanvas
            SplitView.fillWidth: true
            SplitView.minimumWidth: 470
            ScrollView {
                id: inspector
                objectName: "inspector"
                anchors.fill: parent
                anchors.margins: 1
                clip: true
                padding: 17
                contentWidth: availableWidth
                ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
                ColumnLayout {
                    width: inspector.availableWidth
                    spacing: 14
                    Label { text: "Phiên điều khiển"; font.pixelSize: 25; font.bold: true; Layout.fillWidth: true }
                    Label {
                        objectName: "bridgeError"
                        visible: bridge.error.length > 0
                        text: "Bộ quản lý: " + root.errorLabel(bridge.error)
                        color: root.danger
                        textFormat: Text.PlainText
                        Layout.fillWidth: true; wrapMode: Text.WrapAnywhere
                        Accessible.name: text
                    }
                    GlassSurface {
                        Layout.fillWidth: true
                        implicitHeight: sessionCol.implicitHeight + 26
                        radius: GlassTheme.cardRadius
                        ColumnLayout {
                            id: sessionCol
                            anchors.fill: parent; anchors.margins: 13; spacing: 10
                            Label { objectName: "selectedDeviceLabel"; Layout.fillWidth: true; text: root.selected ? (root.selected.model || "Thiết bị Android") : "Chưa chọn thiết bị"; font.bold: true; font.pixelSize: 21; wrapMode: Text.WrapAnywhere; textFormat: Text.PlainText }
                            Label { objectName: "selectedSerialLabel"; Layout.fillWidth: true; text: root.selected ? "Serial: " + root.selected.serial : root.selectedSerial ? "Thiết bị đã rời danh sách: " + root.selectedSerial : "Chọn một thiết bị ở bên trái."; color: root.muted; wrapMode: Text.WrapAnywhere; textFormat: Text.PlainText }
                            Label { objectName: "selectedStatus"; Layout.fillWidth: true; text: root.selected ? root.adbLabel(root.selected.state) + "  •  " + root.sessionLabel(root.selected.sessionState) : ""; visible: root.selected !== null; color: root.selected ? root.stateColor(root.selected.state) : root.muted; wrapMode: Text.WordWrap }
                            Label { Layout.fillWidth: true; visible: !!root.selected && root.selected.sessionState === "retry_wait"; text: root.selected ? "Thử lại: " + root.val(root.selected.retryInMs, " ms") + " · Số lần: " + root.val(root.selected.attempts) : ""; color: root.warning; wrapMode: Text.WordWrap }
                            Label { objectName: "sessionError"; Layout.fillWidth: true; visible: !!root.selected && !!root.selected.error; text: root.selected ? "Lỗi: " + root.errorLabel(root.selected.error) : ""; color: root.danger; textFormat: Text.PlainText; wrapMode: Text.WrapAnywhere }
                            Label { Layout.fillWidth: true; visible: !!root.selected && root.selected.sessionState !== "idle" && !!root.selected.profilePath && root.selected.profilePath !== profiles.profilePath; text: "Profile đang chọn khác profile của phiên này. Dừng rồi mở lại để áp dụng; nếu đang ghi, tệp sẽ được tách."; wrapMode: Text.WordWrap; color: root.warning }
                            Label { Layout.fillWidth: true; visible: !!root.selected && !!root.selected.recording; text: root.selected ? "Đang ghi: " + (root.selected.recordingPath || "Đang tạo tệp mới") : ""; color: root.warning; textFormat: Text.PlainText; wrapMode: Text.WrapAnywhere }
                            GridLayout {
                                Layout.fillWidth: true; columns: 2; columnSpacing: 10; rowSpacing: 6
                                Label { text: "Codec yêu cầu / thực tế"; color: root.muted; wrapMode: Text.WordWrap; Layout.fillWidth: true }
                                Label { text: "FPS yêu cầu / thực tế"; color: root.muted; wrapMode: Text.WordWrap; Layout.fillWidth: true }
                                Label { objectName: "codecActualLabel"; Layout.fillWidth: true; text: root.selected ? root.val(root.selected.codecConfigured) + " / " + root.val(root.selected.codecActual) : "N/A / N/A"; font.bold: true; font.pixelSize: 18; wrapMode: Text.WordWrap }
                                Label { objectName: "fpsActualLabel"; Layout.fillWidth: true; text: root.selected ? root.val(root.selected.fpsConfigured) + " / " + root.val(root.selected.fpsActual) : "N/A / N/A"; font.bold: true; font.pixelSize: 18; wrapMode: Text.WordWrap }
                                Label { Layout.fillWidth: true; text: root.selected ? "Thời gian truyền: " + root.val(root.selected.streamingMs, " ms") : "Thời gian truyền: N/A"; color: root.muted; wrapMode: Text.WordWrap }
                                Label { Layout.fillWidth: true; text: root.selected ? "PID: " + root.val(root.selected.pid) + " · Thế hệ: " + root.val(root.selected.generation) : "PID: N/A"; color: root.muted; wrapMode: Text.WordWrap }
                            }
                            Label { text: "N/A = chưa có dữ liệu đo thực tế; không phải FPS cấu hình."; Layout.fillWidth: true; wrapMode: Text.WordWrap; color: root.muted; font.pixelSize: 12 }
                            Label { visible: !!root.selected && !!root.selected.profileName; text: root.selected ? "Profile của phiên: " + (root.selected.profileName || "") : ""; Layout.fillWidth: true; wrapMode: Text.WrapAnywhere; textFormat: Text.PlainText; color: root.muted }
                            RowLayout {
                                Layout.fillWidth: true
                                GlassCheck { id: autoRetry; objectName: "autoRetryCheck"; text: "Tự thử lại"; checked: true; enabled: !!root.selected && ["idle", "error"].indexOf(root.selected.sessionState) >= 0 && !bridge.shuttingDown }
                                GlassCheck { id: recordCheck; objectName: "recordCheck"; text: "Ghi video / audio"; checked: false; enabled: !!root.selected && ["idle", "error"].indexOf(root.selected.sessionState) >= 0 && !bridge.shuttingDown }
                                Item { Layout.fillWidth: true }
                            }
                            RowLayout {
                                Layout.fillWidth: true
                                GlassButton {
                                    id: startAction
                                    objectName: "startButton"
                                    text: "Mở phiên SDL"
                                    enabled: root.canStart
                                    Layout.fillWidth: true
                                    onClicked: bridge.startSession(root.selectedSerial, profiles.profilePath, recordCheck.checked, autoRetry.checked)
                                    tone: "accent"
                                }
                                GlassButton { tone: "danger"; objectName: "stopButton"; text: "Dừng"; enabled: root.canStop; Layout.fillWidth: true; onClicked: if (root.selected && root.selected.recording) stopDialog.open(); else bridge.stopSession(root.selectedSerial) }
                                GlassButton { objectName: "retryButton"; text: "Thử lại"; enabled: root.canRetry; Layout.fillWidth: true; onClicked: retryDialog.open() }
                            }
                            Label { Layout.fillWidth: true; text: "Mỗi máy mở cửa sổ SDL riêng, không nhúng video. Khởi động lại khi ghi sẽ tạo một tệp mới, không nối vào tệp cũ."; color: root.muted; wrapMode: Text.WordWrap; font.pixelSize: 12 }
                        }
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        Label { text: "Cấu hình phiên"; font.pixelSize: 20; font.bold: true; Layout.fillWidth: true }
                        Label { text: profiles.busy ? "Đang xử lý…" : profiles.dirty ? "Chưa lưu" : profiles.valid ? "Đã lưu" : "Chưa hợp lệ"; color: profiles.valid && !profiles.dirty ? root.accent : root.warning }
                    }
                    Label { Layout.fillWidth: true; text: "Bạn có thể chọn hoặc lưu profile mới cho thiết bị khác. Phiên đang hoạt động giữ nguyên cấu hình. Muốn đổi profile của cùng một máy, hãy dừng rồi mở lại."; color: root.muted; wrapMode: Text.WordWrap }
                    GlassSurface {
                        Layout.fillWidth: true; implicitHeight: profileCol.implicitHeight + 28
                        radius: GlassTheme.cardRadius
                        ColumnLayout {
                            id: profileCol
                            anchors.fill: parent; anchors.margins: 14; spacing: 10
                            enabled: !profiles.busy && !bridge.shuttingDown
                            Label { text: "Mẫu thiết lập"; font.bold: true }
                            GlassComboBox { id: preset; objectName: "profilePreset"; Layout.fillWidth: true; model: profiles.presetNames; currentIndex: -1; displayText: currentIndex < 0 ? "Chọn mẫu…" : currentText; Accessible.name: "Mẫu cấu hình"; onActivated: profiles.applyPreset(index) }
                            GridLayout {
                                Layout.fillWidth: true; columns: 2; columnSpacing: 10; rowSpacing: 7
                                Label { text: "FPS tối đa" }
                                Label { text: "Bitrate video (bit/s)" }
                                GlassSpin { id: fpsField; objectName: "fpsField"; from: 1; to: 240; editable: true; Layout.fillWidth: true; Accessible.name: "FPS tối đa"; onValueModified: root.stageForm() }
                                GlassField { id: bitrateField; objectName: "bitrateField"; Layout.fillWidth: true; validator: IntValidator { bottom: 100000; top: 200000000 }
                                    inputMethodHints: Qt.ImhDigitsOnly; selectByMouse: true; Accessible.name: "Bitrate video (bit trên giây)"; onEditingFinished: root.stageForm() }
                                Label { text: "Codec" }
                                Label { text: "Chế độ" }
                                GlassComboBox { id: codecField; Layout.fillWidth: true; model: ["h264", "h265", "av1"]; Accessible.name: "Codec"; onActivated: root.stageForm() }
                                GlassCheck { id: audioField; Layout.fillWidth: true; text: "Chỉ âm thanh"; onClicked: root.stageForm() }
                            }
                            Label { text: "Màn hình & điều khiển"; font.bold: true; Layout.fillWidth: true }
                            GridLayout {
                                Layout.fillWidth: true; columns: width >= 650 ? 2 : 1; columnSpacing: 12; rowSpacing: 3
                                SessionOption { optionKey: "turn_screen_off"; deviceAction: true; text: "Tắt màn hình điện thoại khi mở"; hint: "Chỉ tắt màn hình vật lý; hình ảnh vẫn hiển thị trong cửa sổ scrcpy nếu có video." }
                                SessionOption { optionKey: "stay_awake"; deviceAction: true; text: "Giữ máy thức khi cắm nguồn"; hint: "Ngăn điện thoại ngủ khi đang cắm nguồn; có thể dùng cùng với tắt màn hình." }
                                SessionOption { optionKey: "power_off_on_close"; deviceAction: true; text: "Tắt màn hình khi kết thúc"; hint: "Tắt màn hình điện thoại khi đóng phiên; không tắt nguồn điện thoại." }
                                SessionOption { optionKey: "show_touches"; deviceAction: true; text: "Hiện điểm chạm trên điện thoại"; hint: "Đánh dấu vị trí ngón tay chạm trực tiếp, không đánh dấu cú nhấp chuột từ máy tính." }
                                SessionOption { optionKey: "no_control"; text: "Chỉ xem, không điều khiển"; hint: "Không chuyển thao tác bàn phím, chuột sang điện thoại. Bỏ chọn bốn tùy chọn điều khiển điện thoại trước khi bật." }
                            }
                            Label { text: "Chế độ chỉ xem không dùng cùng các tùy chọn điều khiển điện thoại ở trên."; color: root.muted; Layout.fillWidth: true; wrapMode: Text.WordWrap; font.pixelSize: 12 }
                            Label { text: "Cửa sổ xem trên máy tính"; font.bold: true; Layout.fillWidth: true }
                            GridLayout {
                                Layout.fillWidth: true; columns: width >= 540 ? 2 : 1; columnSpacing: 12; rowSpacing: 3
                                SessionOption { optionKey: "fullscreen"; windowAction: true; text: "Mở toàn màn hình"; hint: "Mở cửa sổ video SDL ở chế độ toàn màn hình, không thay đổi kích thước màn hình điện thoại." }
                                SessionOption { optionKey: "always_on_top"; windowAction: true; text: "Luôn nổi trên cửa sổ khác"; hint: "Giữ cửa sổ video SDL ở phía trước; không ghim cửa sổ quản lý thiết bị." }
                            }
                            Label { visible: profiles.audioOnly; text: "Chỉ âm thanh: giữ lại lựa chọn cửa sổ cho lần bật video, không áp dụng trong phiên này."; color: root.muted; Layout.fillWidth: true; wrapMode: Text.WordWrap; font.pixelSize: 12 }
                            Label { text: "Tệp scrcpy native (đường dẫn tuyệt đối)"; Layout.fillWidth: true; wrapMode: Text.WordWrap }
                            GlassField { id: binaryField; objectName: "binaryField"; readOnly: demoMode; Layout.fillWidth: true; Accessible.name: "Đường dẫn tệp scrcpy"; selectByMouse: true; onEditingFinished: root.stageForm() }
                            Label { text: "Thư mục ghi (đường dẫn tuyệt đối)"; Layout.fillWidth: true; wrapMode: Text.WordWrap }
                            GlassField { id: recordDirField; objectName: "recordDirField"; readOnly: demoMode; Layout.fillWidth: true; Accessible.name: "Thư mục ghi video"; selectByMouse: true; onEditingFinished: root.stageForm() }
                            Label { text: "Đích lưu: " + profiles.profilePath; color: root.muted; Layout.fillWidth: true; wrapMode: Text.WrapAnywhere; textFormat: Text.PlainText; font.pixelSize: 12 }
                            Label { objectName: "profileError"; visible: profiles.error.length > 0; text: profiles.error; color: root.danger; Layout.fillWidth: true; wrapMode: Text.WrapAnywhere; textFormat: Text.PlainText }
                            RowLayout {
                                Layout.fillWidth: true
                                GlassField { id: importField; enabled: !demoMode; Layout.fillWidth: true; placeholderText: "Đường dẫn profile JSON có sẵn…"; Accessible.name: "Đường dẫn nhập profile"; selectByMouse: true }
                                GlassButton { text: "Nạp bản nháp"; enabled: !demoMode && importField.text.trim().length > 0; onClicked: profiles.loadFrom(importField.text.trim()) }
                            }
                            RowLayout {
                                Layout.fillWidth: true
                                GlassButton { objectName: "saveProfileButton"; text: "Lưu profile"; highlighted: true; enabled: profiles.valid && profiles.dirty && bitrateField.acceptableInput; Layout.fillWidth: true; onClicked: saveDialog.open() }
                                GlassButton { text: "Hủy thay đổi"; Layout.fillWidth: true; enabled: profiles.dirty; onClicked: profiles.reload() }
                            }
                            Label { text: "Chỉ chọn chương trình tin cậy. Profile mới dùng khi mở phiên mới; thử lại vẫn dùng cấu hình của phiên cũ."; color: root.muted; Layout.fillWidth: true; wrapMode: Text.WordWrap; font.pixelSize: 12 }
                        }
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        Label { text: "Lệnh CLI tương đương"; font.bold: true; font.pixelSize: 20; Layout.fillWidth: true }
                        GlassButton { objectName: "exportButton"; text: "Xem argv"; enabled: !!root.selected && profiles.valid && !profiles.dirty && !profiles.busy && !bridge.shuttingDown; onClicked: profiles.exportArgs(root.selectedSerial, recordCheck.checked) }
                    }
                    Label { Layout.fillWidth: true; text: "Chỉ xem cấu hình đã lưu ở dạng JSON argv, không thực thi. Nếu ghi, thay đường dẫn giữ chỗ bằng tên tệp mới."; color: root.muted; wrapMode: Text.WordWrap }
                    GlassArea {
                        id: argvPreview
                        objectName: "argvPreview"
                        Layout.fillWidth: true
                        Layout.preferredHeight: Math.min(210, Math.max(100, contentHeight + 20))
                        readOnly: true
                        selectByMouse: true
                        wrapMode: TextEdit.WrapAnywhere
                        font.family: "monospace"
                        font.pixelSize: 13
                        text: profiles.exportJson
                        placeholderText: "Chọn thiết bị và bấm Xem argv…"
                        Accessible.name: "Mảng đối số CLI dạng JSON"
                    }
                    GlassButton { text: "Sao chép argv"; enabled: argvPreview.text.length > 0; onClicked: { argvPreview.selectAll(); argvPreview.copy(); argvPreview.deselect() } }
                }
            }
        }
    }

    GlassDialog {
        id: adbDialog; title: "Kết nối bằng ADB"; modal: true; standardButtons: Dialog.Close
        width: Math.min(root.width - 60, 550); anchors.centerIn: Overlay.overlay
        contentItem: Label { text: "USB: Cắm cáp có truyền dữ liệu. Trên điện thoại, chỉ bạn xác nhận gỡ lỗi USB nếu nhận ra máy tính.\n\nWi-Fi: Dùng Android Wireless debugging trên mạng đáng tin cậy; chạy adb pair IP:PORT và nhập mã ghép đôi trong terminal. Sau đó adb connect IP:PORT kết nối được cấp phép.\n\nDashboard chỉ liệt kê kết nối có sẵn khi Làm mới. Không tự bật gỡ lỗi, không tự ghép đôi, không đoán mã, không đổi cài đặt điện thoại. Nếu mã thiết bị Wi-Fi thay đổi, hãy chọn lại thủ công."; wrapMode: Text.WordWrap; color: root.palette.text }
    }
    GlassDialog {
        id: saveDialog; objectName: "saveDialog"; title: "Xác nhận lưu profile"; modal: true; standardButtons: Dialog.Ok | Dialog.Cancel
        width: Math.min(root.width - 60, 540); anchors.centerIn: Overlay.overlay
        contentItem: Label { text: "Chỉ lưu khi bạn tin cậy tệp chương trình và các đường dẫn. Bản lưu được tạo riêng, không ghi đè profile của phiên đang chạy. Muốn áp dụng cho đúng máy đó, phải dừng và mở lại.\nNếu phiên đang ghi được mở lại, hệ thống tạo một tệp mới, không nối vào tệp cũ."; wrapMode: Text.WordWrap }
        onAccepted: if (!bridge.shuttingDown && profiles.valid && !profiles.busy) profiles.save()
    }
    GlassDialog {
        id: stopDialog; title: "Dừng phiên đang ghi?"; modal: true; standardButtons: Dialog.Ok | Dialog.Cancel
        property string targetSerial: ""
        onAboutToShow: targetSerial = root.selectedSerial
        width: Math.min(root.width - 60, 490); anchors.centerIn: Overlay.overlay
        contentItem: Label { text: "Dừng để đóng và hoàn tất tệp ghi hiện tại. Mở lại phiên sẽ tạo một tệp mới."; wrapMode: Text.WordWrap }
        onAccepted: if (targetSerial.length) bridge.stopSession(targetSerial)
    }
    GlassDialog {
        id: retryDialog; title: "Thử lại phiên?"; modal: true; standardButtons: Dialog.Ok | Dialog.Cancel
        property string targetSerial: ""
        onAboutToShow: targetSerial = root.selectedSerial
        width: Math.min(root.width - 60, 490); anchors.centerIn: Overlay.overlay
        contentItem: Label { text: "Thử mở lại đúng thiết bị và profile của phiên trước. Nếu bật ghi, bộ quản lý tạo tệp riêng mới."; wrapMode: Text.WordWrap }
        onAccepted: if (targetSerial.length) bridge.retrySession(targetSerial)
    }
    GlassDialog {
        id: closeDialog; objectName: "confirmCloseDialog"; title: "Đóng Dashboard và mọi phiên đang mở?"; modal: true; standardButtons: Dialog.Ok | Dialog.Cancel
        width: Math.min(root.width - 60, 510); anchors.centerIn: Overlay.overlay
        contentItem: Label { text: "Các phiên được yêu cầu dừng an toàn để hoàn tất bản ghi. Cửa sổ sẽ đóng sau khi bộ quản lý dừng."; wrapMode: Text.WordWrap }
        onAccepted: root.beginClose()
    }
    GlassDialog {
        id: forceDialog; title: "Bộ quản lý chưa dừng"; modal: true; standardButtons: Dialog.Yes | Dialog.No
        width: Math.min(root.width - 60, 510); anchors.centerIn: Overlay.overlay
        contentItem: Label { text: "Bạn có muốn buộc đóng tiến trình quản lý không? Bản ghi có thể chưa hoàn chỉnh. Chọn Không để tiếp tục chờ."; wrapMode: Text.WordWrap; color: root.warning }
        onAccepted: bridge.forceShutdown()
    }
}
