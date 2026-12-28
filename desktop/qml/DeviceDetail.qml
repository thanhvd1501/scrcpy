import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

// One live inspector; selection identity and confirmation dialogs stay in the shell.
ScrollView {
    id: page
    objectName: "inspector"
    Accessible.name: "Phiên điều khiển"
    required property var host
    readonly property var device: host.selected
    property bool profilerSelected: false
    readonly property bool profilerActive: visible && host.detailOpen && profilerSelected
    function updateProfilerSelection() {
        if (typeof profiler === "undefined" || !profiler) return
        const serial = profilerActive ? host.selectedSerial : ""
        if (profiler.serial !== serial) {
            profiler.serial = serial
            if (serial.length > 0) {
                profiler.paused = false
                profiler.enabled = true
            }
        }
    }
    onProfilerActiveChanged: updateProfilerSelection()
    Connections {
        target: page.host
        function onSelectedSerialChanged() { page.updateProfilerSelection() }
    }
    property bool formReady: false
    readonly property string presentationBinary: typeof presentationNativePath === "string" ? presentationNativePath : ""
    readonly property bool olderPresentationBinary: {
        const path = String(profiles.binary || "").replace(/\\/g, "/").toLowerCase()
        return presentationRequested && presentationBinary.length > 0
            && ["/build-desktop-native/", "/build-streaming-release/", "/build-session-release/", "/build-native-release/"].some(part => path.indexOf(part) >= 0)
    }
    readonly property bool presentationRequested: !!profiles.sessionOptions.presentation && !profiles.audioOnly
    readonly property bool canStart: bridge.connected && !bridge.shuttingDown && !!device
        && device.state === "device" && ["idle", "error"].indexOf(device.sessionState) >= 0
        && profiles.valid && !profiles.dirty && !profiles.busy && bitrateField.acceptableInput
        && !(presentationRequested && recordCheck.checked) && !olderPresentationBinary
    readonly property bool canStop: !!device && !bridge.shuttingDown
        && ["opening", "streaming", "retry_wait"].indexOf(device.sessionState) >= 0
    readonly property bool canRetry: !!device && device.state === "device" && bridge.connected
        && !bridge.shuttingDown && !!device.retryAvailable
        && (device.sessionState === "retry_wait" || device.sessionState === "error"
            || (device.sessionState === "idle" && !!device.error))

    clip: true
    padding: 0
    rightPadding: 10
    contentWidth: availableWidth
    contentHeight: body.implicitHeight + 12
    ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
    ScrollBar.vertical.policy: ScrollBar.AsNeeded

    // Idle devices may not yet have a manager-side session record. Only the
    // requested side may come from the valid saved profile; never invent telemetry.
    function requested(value, fromProfile) {
        if (value !== undefined && value !== null && value !== "") return host.val(value)
        if (device && device.sessionState === "idle" && profiles.valid && !profiles.dirty && !profiles.busy && !profiles.audioOnly)
            return host.val(fromProfile)
        return "N/A"
    }
    function scrollToTop() {
        contentItem.contentY = 0
        crumb.forceActiveFocus(Qt.TabFocusReason)
    }
    Component.onCompleted: { formReady = true; syncForm() }
    Connections {
        target: profiles
        function onChanged() { page.syncForm() }
    }
    Connections {
        target: page.host
        function onActiveFocusItemChanged() {
            // Keyboard users must be able to reach the profile and export controls below the fold.
            const item = page.host.activeFocusItem
            if (!page.visible || !item || !item.visualFocus) return
            let p = item
            while (p && p !== body) p = p.parent
            if (p !== body) return
            const y = item.mapToItem(body, 0, 0).y
            const viewport = page.contentItem
            if (y < viewport.contentY) viewport.contentY = Math.max(0, y - 6)
            else if (y + item.height > viewport.contentY + page.availableHeight)
                viewport.contentY = Math.min(page.contentHeight - page.availableHeight,
                                             Math.max(0, y + item.height + 6 - page.availableHeight))
        }
    }

    component SessionOption: FluentCheck {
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

    component Section: Control {
        id: section
        default property alias entries: sectionRows.data
        padding: 14
        implicitWidth: 0
        implicitHeight: topPadding + sectionRows.implicitHeight + bottomPadding
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        background: FluentSurface { radius: 8 }
        contentItem: ColumnLayout { id: sectionRows; spacing: 9 }
    }
    component Note: Label {
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        color: FluentTheme.secondary
        font.pixelSize: 12
        wrapMode: Text.WordWrap
        textFormat: Text.PlainText
    }
    component Title: Label {
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        font.pixelSize: 17
        font.weight: Font.DemiBold
        color: FluentTheme.primary
        wrapMode: Text.WordWrap
    }
    component Metric: Control {
        id: metric
        required property string caption
        required property string reading
        required property string symbol
        property string readingName: ""
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        Layout.preferredWidth: 1
        implicitHeight: Math.max(56, topPadding + bottomPadding + cells.implicitHeight)
        leftPadding: 13; rightPadding: 10; topPadding: 7; bottomPadding: 7
        background: Rectangle {
            radius: 6; color: "#FAFAFB"; border.width: 1; border.color: FluentTheme.outline
        }
        contentItem: RowLayout {
            id: cells; spacing: 11
            Item {
                implicitWidth: 19; implicitHeight: 20
                FluentGlyph { anchors.centerIn: parent; visible: metric.symbol !== "rate"; glyph: visible ? metric.symbol : ""; color: FluentTheme.accent; font.pixelSize: 19 }
                Row {
                    anchors.centerIn: parent; visible: metric.symbol === "rate"; height: 16; spacing: 2
                    Repeater { model: [6,11,15,9]; Rectangle { required property int modelData; anchors.bottom: parent.bottom; width: 3; height: modelData; radius: 1; color: FluentTheme.accent } }
                }
            }
            ColumnLayout {
                spacing: 2; Layout.fillWidth: true; Layout.minimumWidth: 0
                Label { Layout.fillWidth: true; Layout.minimumWidth: 0; text: metric.caption; color: FluentTheme.secondary; font.pixelSize: 12; wrapMode: Text.WordWrap }
                Label {
                    objectName: metric.readingName
                    Layout.fillWidth: true; Layout.minimumWidth: 0
                    text: metric.reading
                    textFormat: Text.PlainText
                    color: FluentTheme.primary
                    font.pixelSize: 15; font.weight: Font.DemiBold
                    wrapMode: Text.WrapAnywhere
                }
            }
        }
    }

    ColumnLayout {
        id: body
        width: page.availableWidth
        spacing: 10

        RowLayout {
            Layout.fillWidth: true; spacing: 8
            ToolButton {
                id: crumb; objectName: "detailBackButton"
                Accessible.name: "Quay lại danh sách thiết bị"
                onClicked: page.host.goBack()
                hoverEnabled: true
                leftPadding: 7; rightPadding: 7; topPadding: 5; bottomPadding: 5
                background: Rectangle {
                    radius: 5; color: crumb.hovered || crumb.down ? FluentTheme.activeFill : "transparent"
                    border.width: crumb.visualFocus ? 2 : 0; border.color: FluentTheme.accent
                }
                contentItem: RowLayout {
                    spacing: 7
                    FluentGlyph { glyph: "\uE72B"; font.pixelSize: 15; color: FluentTheme.accent }
                    Label { text: "Thiết bị"; color: FluentTheme.accent; font.weight: Font.DemiBold; font.pixelSize: 16 }
                }
            }
            Label { text: "/"; color: FluentTheme.tertiary }
            Label {
                Layout.fillWidth: true; Layout.minimumWidth: 0
                text: page.device ? String(page.device.model || page.device.serial) : String(page.host.selectedSerial)
                textFormat: Text.PlainText; elide: Text.ElideRight; font.weight: Font.DemiBold; font.pixelSize: 16
            }
        }
        Note { objectName: "bridgeError"; visible: bridge.error.length > 0; text: "Bộ quản lý: " + page.host.errorLabel(bridge.error); color: FluentTheme.danger; Accessible.name: text }
        Section {
            id: summarySection
            RowLayout {
                Layout.fillWidth: true; spacing: 14
                PhoneArt {
                    Layout.preferredWidth: 40; Layout.preferredHeight: 63
                    variant: page.host.variantFor(page.host.selectedSerial)
                    Accessible.ignored: true
                }
                ColumnLayout {
                    spacing: 3; Layout.fillWidth: true; Layout.minimumWidth: 0
                    Label {
                        objectName: "selectedDeviceLabel"; Layout.fillWidth: true; Layout.minimumWidth: 0
                        text: page.device ? (page.device.model || "Thiết bị Android") : "Chưa chọn thiết bị"
                        textFormat: Text.PlainText; elide: Text.ElideRight; font.pixelSize: 20; font.weight: Font.DemiBold
                        ToolTip.visible: truncated && nameHover.hovered; ToolTip.text: text; HoverHandler { id: nameHover }
                    }
                    Note {
                        objectName: "selectedSerialLabel"
                        text: page.device ? "Serial: " + page.device.serial : page.host.selectedSerial ? "Thiết bị đã rời danh sách: " + page.host.selectedSerial : "Chọn một thiết bị ở bên trái."
                        font.family: "Consolas"; wrapMode: Text.WrapAnywhere
                    }
                    StatusIcons { objectName: "selectedStatus"; device: page.device || ({}); host: page.host; visible: !!page.device }
                }
            }
            Label { Layout.fillWidth: true; visible: !!page.device && page.device.sessionState === "retry_wait"; text: page.device ? "Thử lại: " + page.host.val(page.device.retryInMs, " ms") + " · Số lần: " + page.host.val(page.device.attempts) : ""; color: FluentTheme.warning; wrapMode: Text.WordWrap }
            Label { objectName: "sessionError"; Layout.fillWidth: true; visible: !!page.device && !!page.device.error; text: page.device ? "Lỗi: " + page.host.errorLabel(page.device.error) : ""; color: FluentTheme.danger; textFormat: Text.PlainText; wrapMode: Text.WrapAnywhere }
            Label { Layout.fillWidth: true; visible: !!page.device && page.device.sessionState !== "idle" && !!page.device.profilePath && page.device.profilePath !== profiles.profilePath; text: "Profile đang chọn khác profile của phiên này. Dừng rồi mở lại để áp dụng; nếu đang ghi, tệp sẽ được tách."; wrapMode: Text.WordWrap; color: FluentTheme.warning }
            Label { Layout.fillWidth: true; visible: !!page.device && !!page.device.recording; text: page.device ? "Đang ghi: " + (page.device.recordingPath || "Đang tạo tệp mới") : ""; color: FluentTheme.warning; textFormat: Text.PlainText; wrapMode: Text.WrapAnywhere }
        }
        RowLayout {
            Layout.fillWidth: true; spacing: 8
            FluentButton {
                objectName: "configurationTab"
                text: "Cấu hình & điều khiển"; symbol: "\uE713"
                tone: !page.profilerSelected ? "accent" : "normal"
                Accessible.name: text
                Accessible.description: page.profilerSelected ? "" : "Tab đang mở"
                onClicked: page.profilerSelected = false
            }
            FluentButton {
                objectName: "profilerTab"
                text: "Hiệu năng"; symbol: "\uE9D9"
                tone: page.profilerSelected ? "accent" : "normal"
                Accessible.name: text
                Accessible.description: page.profilerSelected ? "Tab đang mở" : ""
                onClicked: page.profilerSelected = true
            }
            Item { Layout.fillWidth: true }
        }
        ProfilerPanel {
            visible: page.profilerSelected
            Layout.fillWidth: true; Layout.minimumWidth: 0
            collector: typeof profiler !== "undefined" ? profiler : null
            device: page.device
        }
        Section {
            visible: !page.profilerSelected
            Title { text: "Thông số phiên" }
            GridLayout {
                Layout.fillWidth: true; columns: 2; rowSpacing: 6; columnSpacing: 8
                Metric { caption: "Codec yêu cầu / thực tế"; symbol: "\uE714"; readingName: "codecActualLabel"; reading: page.device ? page.requested(page.device.codecConfigured, profiles.codec) + " / " + page.host.val(page.device.codecActual) : "N/A / N/A" }
                Metric { caption: "FPS yêu cầu / thực tế"; symbol: "rate"; readingName: "fpsActualLabel"; reading: page.device ? page.requested(page.device.fpsConfigured, profiles.fps) + " / " + page.host.val(page.device.fpsActual) : "N/A / N/A" }
                Metric { caption: "Thời gian truyền"; symbol: "\uE823"; reading: page.device ? page.host.val(page.device.streamingMs, " ms") : "N/A" }
                Metric { caption: "PID / Thế hệ"; symbol: "\uE950"; reading: page.device ? page.host.val(page.device.pid) + " / " + page.host.val(page.device.generation) : "N/A / N/A" }
            }
            Note { text: "N/A = chưa có dữ liệu đo thực tế; không phải FPS cấu hình." }
        }
        Section {
            visible: !page.profilerSelected
            RowLayout {
                Layout.fillWidth: true
                Title { text: "Cấu hình phiên" }
                Rectangle {
                    readonly property bool ok: profiles.valid && !profiles.dirty && !profiles.busy
                    radius: 10; implicitWidth: saved.implicitWidth + 16; implicitHeight: 21
                    color: ok ? FluentTheme.successFill : FluentTheme.warningFill
                    Label { id: saved; anchors.centerIn: parent; font.pixelSize: 11; font.weight: Font.DemiBold;
                        text: profiles.busy ? "Đang xử lý…" : profiles.dirty ? "Chưa lưu" : profiles.valid ? "Đã lưu" : "Chưa hợp lệ"
                        color: parent.ok ? FluentTheme.success : FluentTheme.warning }
                }
            }
            Note {
                text: "Profile của phiên: " + (page.device && page.device.profileName ? page.device.profileName : page.host.val(profiles.profilePath ? String(profiles.profilePath).split(/[\\/]/).pop().replace(/\.json$/i, "") : ""))
                wrapMode: Text.WrapAnywhere
            }
            Label { text: "Mẫu thiết lập"; font.weight: Font.DemiBold }
            FluentComboBox {
                id: preset; objectName: "profilePreset"; Layout.fillWidth: true; model: profiles.presetNames
                currentIndex: -1; displayText: currentIndex < 0 ? "Chọn mẫu…" : currentText; Accessible.name: "Mẫu cấu hình"
                enabled: !profiles.busy && !bridge.shuttingDown; onActivated: profiles.applyPreset(index)
            }
            // The editable catalog is deliberately separate from factory presets.
            // Identity is the selected managed path, not the current row number.
            Label { text: "Quản lý mẫu đã lưu"; font.weight: Font.DemiBold; Layout.fillWidth: true }
            RowLayout {
                Layout.fillWidth: true; spacing: 8
                FluentComboBox {
                    id: savedPicker; objectName: "savedProfilePicker"
                    Layout.fillWidth: true; Layout.minimumWidth: 0
                    model: typeof profiles.savedProfiles !== "undefined" ? profiles.savedProfiles : []
                    textRole: "name"; valueRole: "path"
                    property string targetPath: ""
                    currentIndex: {
                        const entries = model
                        return targetPath.length ? indexOfValue(targetPath) : -1
                    }
                    displayText: currentIndex >= 0 ? currentText : (count ? "Chọn mẫu cần xóa…" : "Chưa có mẫu đã lưu")
                    enabled: count > 0 && !profiles.busy && !bridge.shuttingDown
                    Accessible.name: "Mẫu đã lưu cần quản lý"
                    onActivated: { targetPath = String(currentValue); deleteResult.text = "" }
                }
                FluentButton {
                    id: deleteButton; objectName: "deleteSavedProfileButton"
                    text: "Xóa mẫu"; symbol: "\uE74D"; tone: "danger"
                    readonly property string reason: {
                        // Establish dependencies explicitly for the backend query.
                        // Safety is rechecked by C++ during deletion, including manager state.
                        const selected = profiles.profilePath, busy = profiles.busy
                        const devices = bridge.devices, items = savedPicker.model
                        const connected = bridge.connected, closing = bridge.shuttingDown
                        if (!savedPicker.targetPath.length || savedPicker.currentIndex < 0 ||
                                String(savedPicker.currentValue) !== savedPicker.targetPath) return "Chọn mẫu đã lưu cần xóa."
                        if (closing) return "Bộ quản lý đang đóng."
                        if (typeof profiles.deletionBlockReason !== "function") return "Bộ quản lý chưa hỗ trợ xóa mẫu."
                        return profiles.deletionBlockReason(savedPicker.targetPath)
                    }
                    enabled: reason.length === 0 && savedPicker.currentIndex >= 0
                    onClicked: {
                        deleteDialog.targetPath = savedPicker.targetPath
                        deleteDialog.targetName = savedPicker.currentText
                        deleteResult.text = ""
                        deleteDialog.open()
                    }
                    ToolTip.visible: enabled && (hovered || visualFocus)
                    ToolTip.text: "Xóa vĩnh viễn mẫu được chọn sau khi xác nhận."
                }
            }
            Note {
                text: savedPicker.count === 0 ? "Mẫu mặc định không thể xóa. Chỉ mẫu do bạn lưu trong ứng dụng mới có thể quản lý tại đây."
                    : deleteButton.reason
                visible: text.length > 0; color: FluentTheme.secondary
            }
            Note {
                id: deleteResult; objectName: "deleteProfileResult"
                visible: text.length > 0; text: ""
            }
            Note { text: "Bạn có thể chọn hoặc lưu profile mới cho thiết bị khác. Phiên đang hoạt động giữ nguyên cấu hình. Muốn đổi profile của cùng một máy, hãy dừng rồi mở lại." }
            RowLayout {
                Layout.fillWidth: true; spacing: 20
                FluentCheck { id: autoRetry; objectName: "autoRetryCheck"; text: "Tự thử lại"; checked: true; enabled: !!page.device && ["idle", "error"].indexOf(page.device.sessionState) >= 0 && !bridge.shuttingDown }
                FluentCheck { id: recordCheck; objectName: "recordCheck"; text: "Ghi video / audio"; checked: false; enabled: !!page.device && ["idle", "error"].indexOf(page.device.sessionState) >= 0 && !bridge.shuttingDown }
                Item { Layout.fillWidth: true }
            }
            Label {
                Layout.fillWidth: true; visible: page.presentationRequested
                wrapMode: Text.WordWrap; color: recordCheck.checked ? FluentTheme.danger : FluentTheme.secondary
                text: recordCheck.checked ? "Tắt Ghi video / audio để mở chế độ trình chiếu; tệp ghi gốc không có lớp che."
                    : page.olderPresentationBinary ? "Profile đang dùng native cũ. Chọn Dùng bản native trình chiếu rồi Lưu profile."
                    : "Trình chiếu mở cửa sổ khán giả màu đen. Chỉ xác nhận phát trong cửa sổ chỉnh sửa riêng."
            }
            RowLayout {
                Layout.fillWidth: true; spacing: 7
                FluentButton { objectName: "startButton"; text: "Mở phiên SDL"; symbol: "\uE768"; tone: "accent"; enabled: page.canStart; Layout.fillWidth: true; Layout.preferredWidth: 1; onClicked: bridge.startSession(page.host.selectedSerial, profiles.profilePath, recordCheck.checked, autoRetry.checked) }
                FluentButton { objectName: "stopButton"; text: "Dừng"; tone: "danger"; enabled: page.canStop; Layout.fillWidth: true; Layout.preferredWidth: 1; onClicked: if (page.device && page.device.recording) page.host.confirmStop(); else bridge.stopSession(page.host.selectedSerial) }
                FluentButton { objectName: "retryButton"; text: "Thử lại"; enabled: page.canRetry; Layout.fillWidth: true; Layout.preferredWidth: 1; onClicked: page.host.confirmRetry() }
            }
            Note { text: "Mỗi máy mở cửa sổ SDL riêng, không nhúng video. Khởi động lại khi ghi sẽ tạo một tệp mới, không nối vào tệp cũ." }
        }
        Section {
            visible: !page.profilerSelected
            enabled: !profiles.busy && !bridge.shuttingDown
            Title { text: "Thiết lập nâng cao" }
            GridLayout {
                Layout.fillWidth: true; columns: 2; columnSpacing: 10; rowSpacing: 7
                Label { text: "FPS tối đa" }
                Label { text: "Bitrate video (bit/s)" }
                FluentSpin { id: fpsField; objectName: "fpsField"; from: 1; to: 240; editable: true; Layout.fillWidth: true; Accessible.name: "FPS tối đa"; onValueModified: page.stageForm() }
                FluentField { id: bitrateField; objectName: "bitrateField"; Layout.fillWidth: true; validator: IntValidator { bottom: 100000; top: 200000000 }
                    inputMethodHints: Qt.ImhDigitsOnly; selectByMouse: true; Accessible.name: "Bitrate video (bit trên giây)"; onEditingFinished: page.stageForm() }
                Label { text: "Codec" }
                Label { text: "Chế độ" }
                FluentComboBox { id: codecField; Layout.fillWidth: true; model: ["h264", "h265", "av1"]; Accessible.name: "Codec"; onActivated: page.stageForm() }
                FluentCheck { id: audioField; Layout.fillWidth: true; text: "Chỉ âm thanh"; onClicked: page.stageForm() }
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
            Label { text: "Chế độ chỉ xem không dùng cùng các tùy chọn điều khiển điện thoại ở trên."; color: FluentTheme.secondary; Layout.fillWidth: true; wrapMode: Text.WordWrap; font.pixelSize: 12 }
            Label { text: "Cửa sổ xem trên máy tính"; font.bold: true; Layout.fillWidth: true }
            GridLayout {
                Layout.fillWidth: true; columns: width >= 540 ? 2 : 1; columnSpacing: 12; rowSpacing: 3
                SessionOption { optionKey: "fullscreen"; windowAction: true; text: "Mở toàn màn hình"; hint: "Mở cửa sổ video SDL ở chế độ toàn màn hình, không thay đổi kích thước màn hình điện thoại." }
                SessionOption { optionKey: "always_on_top"; windowAction: true; text: "Luôn nổi trên cửa sổ khác"; hint: "Giữ cửa sổ video SDL ở phía trước; không ghim cửa sổ quản lý thiết bị." }
            SessionOption {
                optionKey: "presentation"; text: "Mở trình chiếu (khán giả đen)"
                windowAction: true
                hint: "Experimental Windows: mở cửa sổ khán giả riêng ở trạng thái đen; chọn màn hình và xác nhận từ editor."
            }
            FluentButton {
                objectName: "selectPresentationNativeButton"
                text: "Dùng bản native mới (Trình chiếu / OCR)"
                visible: !demoMode && page.presentationBinary.length > 0
                enabled: binaryField.text !== page.presentationBinary && !profiles.busy && !bridge.shuttingDown
                onClicked: { binaryField.text = page.presentationBinary; page.stageForm() }
            }
            Label {
                Layout.fillWidth: true; wrapMode: Text.WordWrap; color: FluentTheme.secondary; font.pixelSize: 12
                text: "Trình chiếu: Alt+Shift+F11 mở/thoát trong phiên video không ghi; Alt+Shift+F12 che đen ngay. Chỉ chia sẻ cửa sổ khán giả. Cửa sổ gốc, desktop và âm thanh không được che. Khi cuộn, nội dung có thể ra khỏi vùng che."
            }
            SessionOption {
                optionKey: "software_decode"; text: "Giải mã software (cần cho OCR thử nghiệm)"
                windowAction: true
                hint: "Chỉ áp dụng khi mở phiên mới sau khi lưu profile. Có thể tăng tải CPU. Không tự đổi decoder."
            }
            Label {
                Layout.fillWidth: true; wrapMode: Text.WordWrap; color: FluentTheme.secondary; font.pixelSize: 12
                text: "OCR / dịch offline (thử nghiệm): chọn native mới, lưu profile, mở SDL. Alt+Shift+F9 chọn ngôn ngữ nguồn/đích, Alt+Shift+F10 chọn vùng nhanh. Ngôn ngữ nguồn cần có gói OCR Windows; thiếu model dịch vẫn hiện chữ gốc. Cần frame software (có thể tăng tải CPU); không tự đổi decoder. Cửa sổ kết quả riêng, không mở cùng trình chiếu."
            }

            }
            Label { visible: profiles.audioOnly; text: "Chỉ âm thanh: giữ lại lựa chọn cửa sổ cho lần bật video, không áp dụng trong phiên này."; color: FluentTheme.secondary; Layout.fillWidth: true; wrapMode: Text.WordWrap; font.pixelSize: 12 }
            Label { text: "Tệp scrcpy native (đường dẫn tuyệt đối)"; Layout.fillWidth: true; wrapMode: Text.WordWrap }
            FluentField { id: binaryField; objectName: "binaryField"; readOnly: demoMode; Layout.fillWidth: true; Accessible.name: "Đường dẫn tệp scrcpy"; selectByMouse: true; onEditingFinished: page.stageForm() }
            Label { text: "Thư mục ghi (đường dẫn tuyệt đối)"; Layout.fillWidth: true; wrapMode: Text.WordWrap }
            FluentField { id: recordDirField; objectName: "recordDirField"; readOnly: demoMode; Layout.fillWidth: true; Accessible.name: "Thư mục ghi video"; selectByMouse: true; onEditingFinished: page.stageForm() }
            Label { text: "Đích lưu: " + profiles.profilePath; color: FluentTheme.secondary; Layout.fillWidth: true; wrapMode: Text.WrapAnywhere; textFormat: Text.PlainText; font.pixelSize: 12 }
            Label { objectName: "profileError"; visible: profiles.error.length > 0; text: profiles.error; color: FluentTheme.danger; Layout.fillWidth: true; wrapMode: Text.WrapAnywhere; textFormat: Text.PlainText }
            RowLayout {
                Layout.fillWidth: true
                FluentField { id: importField; enabled: !demoMode; Layout.fillWidth: true; placeholderText: "Đường dẫn profile JSON có sẵn…"; Accessible.name: "Đường dẫn nhập profile"; selectByMouse: true }
                FluentButton { text: "Nạp bản nháp"; enabled: !demoMode && importField.text.trim().length > 0; onClicked: profiles.loadFrom(importField.text.trim()) }
            }
            RowLayout {
                Layout.fillWidth: true
                FluentButton { objectName: "saveProfileButton"; text: "Lưu profile"; highlighted: true; enabled: profiles.valid && profiles.dirty && bitrateField.acceptableInput; Layout.fillWidth: true; onClicked: page.host.confirmSave() }
                FluentButton { text: "Hủy thay đổi"; Layout.fillWidth: true; enabled: profiles.dirty; onClicked: profiles.reload() }
            }
            Label { text: "Chỉ chọn chương trình tin cậy. Profile mới dùng khi mở phiên mới; thử lại vẫn dùng cấu hình của phiên cũ."; color: FluentTheme.secondary; Layout.fillWidth: true; wrapMode: Text.WordWrap; font.pixelSize: 12 }
        }
        Section {
            visible: !page.profilerSelected
            RowLayout {
                Layout.fillWidth: true
                Label { text: "Lệnh CLI tương đương"; font.bold: true; font.pixelSize: 20; Layout.fillWidth: true }
                FluentButton { objectName: "exportButton"; text: "Xem argv"; enabled: !!page.device && profiles.valid && !profiles.dirty && !profiles.busy && !bridge.shuttingDown; onClicked: profiles.exportArgs(page.host.selectedSerial, recordCheck.checked) }
            }
            Label { Layout.fillWidth: true; text: "Chỉ xem cấu hình đã lưu ở dạng JSON argv, không thực thi. Nếu ghi, thay đường dẫn giữ chỗ bằng tên tệp mới."; color: FluentTheme.secondary; wrapMode: Text.WordWrap }
            FluentArea {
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
            FluentButton { text: "Sao chép argv"; enabled: argvPreview.text.length > 0; onClicked: { argvPreview.selectAll(); argvPreview.copy(); argvPreview.deselect() } }
        }
    }
    FluentDialog {
        id: deleteDialog; objectName: "deleteProfileDialog"
        title: "Xóa mẫu đã lưu?"; modal: true
        standardButtons: Dialog.Yes | Dialog.Cancel
        property string targetPath: ""
        property string targetName: ""
        width: Math.max(280, Math.min(page.host.width - 60, 500))
        anchors.centerIn: Overlay.overlay
        onAboutToShow: {
            standardButton(Dialog.Yes).text = "Xóa mẫu"
            standardButton(Dialog.Yes).tone = "danger"
            standardButton(Dialog.Cancel).text = "Hủy"
            standardButton(Dialog.Cancel).forceActiveFocus()
        }
        contentItem: Label {
            text: "Bạn có muốn xóa mẫu “" + deleteDialog.targetName + "” không? Không thể hoàn tác. Mẫu mặc định, mẫu đang chọn và mẫu mà phiên còn dùng sẽ được bảo vệ."
            wrapMode: Text.WrapAnywhere; textFormat: Text.PlainText
        }
        onAccepted: {
            const path = targetPath
            if (!path.length) return
            const reason = bridge.shuttingDown ? "Bộ quản lý đang đóng." : profiles.deletionBlockReason(path)
            if (reason.length > 0) {
                deleteResult.text = reason; deleteResult.color = FluentTheme.danger
            } else if (profiles.deleteSavedProfile(path)) {
                savedPicker.targetPath = ""
                deleteResult.text = "Đã xóa mẫu đã lưu."; deleteResult.color = FluentTheme.success
            } else {
                deleteResult.text = profiles.error || "Không thể xóa mẫu đã lưu."; deleteResult.color = FluentTheme.danger
            }
            targetPath = ""
        }
        onRejected: targetPath = ""
    }
}
