pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

// Only the model stores history. These charts display its bounded, selected
// window on a shared monotonic timebase, never sample ADB from QML.
ColumnLayout {
    id: panel
    objectName: "profilerPanel"
    required property var collector
    required property var device
    readonly property bool ready: !!collector && collector.available
    readonly property bool measuring: !!collector && collector.enabled
    readonly property bool frozen: !!collector && collector.paused
    readonly property var windows: [30, 60, 120, 300, 900]
    readonly property var durationNames: ["30 giây", "60 giây", "2 phút", "5 phút", "15 phút"]
    readonly property var samples: collector ? collector.rows : []
    readonly property var latest: collector ? collector.latest : []
    readonly property real windowEnd: collector ? collector.nowElapsedMs : 0
    readonly property real windowDuration: 1000 * (collector ? collector.rangeSeconds : 60)
    readonly property real windowStart: windowEnd - windowDuration
    readonly property var fpsMetrics: [
        {key:"fps", name:"FPS thực tế", color:"#0067c0", period:1000},
        {key:"fps_requested", name:"FPS yêu cầu (tham chiếu)", color:"#687b8f", period:1000, dashed:true}
    ]
    readonly property var cpuMetrics: [
        {key:"pc_cpu", name:"CPU scrcpy · PC", color:"#0067c0", period:1000},
        {key:"android_cpu", name:"CPU Android · toàn máy", color:"#0f7b0f", period:3000}
    ]
    readonly property var ramMetrics: [
        {key:"pc_ram", name:"RAM scrcpy · PC", color:"#0067c0", period:1000},
        {key:"android_ram", name:"RAM Android · ước tính", color:"#0f7b0f", period:3000}
    ]
    readonly property var temperatureMetrics: [
        {key:"android_battery_temp", name:"Nhiệt độ pin Android", color:"#9d5d00", period:5000}
    ]
    spacing: 10

    function readMetric(metrics, key) {
        for (let i = 0; i < metrics.length; ++i)
            if (metrics[i].key === key) return metrics[i]
        return null
    }
    function valid(metric, spec) {
        return !!metric && metric.value !== null && metric.value !== undefined
            && typeof metric.value === "number" && isFinite(metric.value)
            && metric.status === "ok"
            && ((spec.key === "fps_requested" && (metric.age_ms === null || metric.age_ms === undefined))
                || (typeof metric.age_ms === "number" && metric.age_ms >= 0 && metric.age_ms <= 3 * spec.period))
    }
    function statusText(metric, spec) {
        if (!metric) return "Chưa có mẫu"
        if (typeof metric.age_ms === "number" && metric.age_ms > spec.period * 3) return "Quá hạn"
        switch (metric.status) {
        case "ok":
        case "fresh": return valid(metric, spec) ? "Có dữ liệu" : "Không có dữ liệu"
        case "stale": return "Quá hạn"
        case "timeout": return "Hết thời gian chờ"
        case "permission_denied":
        case "access_denied":
        case "denied": return "Không có quyền đọc"
        case "first_sample":
        case "waiting":
        case "warmup": return "Đang chờ mẫu thứ hai"
        case "counter_reset": return "Bộ đếm đã đặt lại"
        case "zero_elapsed":
        case "invalid_elapsed": return "Chưa có khoảng đo hợp lệ"
        case "wrong_units":
        case "wrong_unit":
        case "invalid_unit": return "Đơn vị không hợp lệ"
        case "invalid_counter":
        case "invalid_data":
        case "invalid_format":
        case "parse_error": return "Dữ liệu không hợp lệ"
        case "missing":
        case "missing_field": return "Thiếu trường dữ liệu"
        case "io_error": return "Lỗi đọc dữ liệu"
        case "output_limit": return "Dữ liệu vượt giới hạn"
        case "backoff": return "Đang chờ thử lại"
        case "offline": return "Thiết bị mất kết nối"
        case "inactive": return "Phiên chưa chạy"
        case "cancelled": return "Đã hủy phép đo"
        case "unavailable":
        case "not_available": return "Nguồn chưa sẵn sàng"
        case "unsupported_audio_only": return "Phiên chỉ âm thanh"
        case "not_supported":
        case "unsupported": return "Không hỗ trợ"
        case "disabled": return "Đang tắt"
        case "process_exited":
        case "process_gone": return "Tiến trình đã thoát"
        case "process_reused":
        case "identity_changed":
        case "pid_reused": return "PID đã thay đổi"
        default: return "Không có dữ liệu"
        }
    }
    function valueText(metric, spec, unit) {
        if (!valid(metric, spec)) return "N/A"
        // Display compact engineering precision; the tooltip also exposes the raw CSV value.
        return String(Number(metric.value.toFixed(unit === "%" || unit === "fps" ? 2 : 1))) + " " + unit
    }
    function description(metric, spec) {
        const age = metric && typeof metric.age_ms === "number" && isFinite(metric.age_ms)
            ? (metric.age_ms / 1000).toFixed(1) + " s" : "N/A"
        return "Trạng thái: " + statusText(metric, spec) + "\nTuổi mẫu: " + age
            + (valid(metric, spec) ? "\nGiá trị CSV: " + String(metric.value) + " " + metric.unit : "")
    }
    function relativeLabel(ms) {
        if (ms >= 0) return "0"
        const seconds = -ms / 1000
        if (seconds >= 60 && seconds % 60 === 0) return "-" + (seconds / 60) + "p"
        return "-" + Number(seconds.toFixed(1)) + "s"
    }

    component PanelCard: Control {
        padding: 14
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        implicitWidth: 0
        implicitHeight: topPadding + contentItem.implicitHeight + bottomPadding
        background: FluentSurface { radius: 8 }
    }
    component Caption: Label {
        Layout.fillWidth: true; Layout.minimumWidth: 0
        color: FluentTheme.secondary; font.pixelSize: 12; wrapMode: Text.WordWrap
        textFormat: Text.PlainText
    }
    component Header: Label {
        Layout.fillWidth: true; Layout.minimumWidth: 0
        color: FluentTheme.primary; font.pixelSize: 17; font.weight: Font.DemiBold
        wrapMode: Text.WordWrap
    }

    PanelCard {
        contentItem: ColumnLayout {
            spacing: 9
            RowLayout {
                Layout.fillWidth: true
                Header { text: "Theo dõi hiệu năng" }
                Rectangle {
                    radius: 12; implicitHeight: 24; implicitWidth: status.implicitWidth + 18
                    color: !panel.ready ? FluentTheme.warningFill : panel.measuring ? FluentTheme.successFill : "#e9ebee"
                    Label {
                        id: status; anchors.centerIn: parent; font.pixelSize: 12
                        color: !panel.ready ? FluentTheme.warning : panel.measuring ? FluentTheme.success : FluentTheme.secondary
                        text: !panel.ready ? "Chưa hỗ trợ" : !panel.measuring ? "Đã tắt" : panel.frozen ? "Đang giữ biểu đồ" : "Theo dõi"
                    }
                }
            }
            Caption {
                text: "Theo dõi tài nguyên của phiên scrcpy trên PC và toàn thiết bị Android. Không dùng dữ liệu toàn máy để suy đoán ứng dụng đang chạy."
            }
            Caption {
                visible: !panel.device || panel.device.sessionState !== "streaming"
                text: "Mở phiên SDL để nhận số liệu thực tế. Khi phiên kết thúc hoặc mất kết nối, không có mẫu mới."
            }
            Caption { visible: !panel.ready; text: "Bộ quản lý hiện tại chưa cung cấp dữ liệu profiler; số FPS trong Cấu hình phiên vẫn hoạt động." }
            FluentCheck {
                objectName: "profilerSampling"
                text: "Đo hiệu năng"
                Layout.fillWidth: true
                enabled: panel.ready
                checked: panel.measuring
                onToggled: if (panel.collector) panel.collector.enabled = checked
            }
            FluentCheck {
                objectName: "profilerBackground"
                text: "Theo dõi nền khi rời tab (các phiên đang chạy)"
                Layout.fillWidth: true
                enabled: panel.ready && panel.measuring
                checked: !!panel.collector && panel.collector.monitorBackground
                onToggled: if (panel.collector) panel.collector.monitorBackground = checked
            }
            Flow {
                Layout.fillWidth: true; spacing: 8
                FluentComboBox {
                    id: range
                    objectName: "profilerRange"
                    model: panel.durationNames
                    width: Math.min(parent.width, 160)
                    Accessible.name: "Khoảng thời gian biểu đồ"
                    currentIndex: panel.collector ? Math.max(0, panel.windows.indexOf(panel.collector.rangeSeconds)) : 1
                    onActivated: if (panel.collector) panel.collector.rangeSeconds = panel.windows[currentIndex]
                }
                FluentButton {
                    objectName: "profilerPause"
                    enabled: panel.ready
                    text: panel.frozen ? "Tiếp tục" : "Giữ biểu đồ"
                    symbol: panel.frozen ? "\uE768" : "\uE769"
                    onClicked: if (panel.collector) panel.collector.paused = !panel.frozen
                    ToolTip.visible: hovered || visualFocus
                    ToolTip.text: "Giữ biểu đồ để đọc số liệu; phiên SDL vẫn tiếp tục."
                }
                Label {
                    text: panel.samples.length + " mẫu"
                    color: FluentTheme.secondary; font.pixelSize: 12
                    height: range.height; verticalAlignment: Text.AlignVCenter
                }
            }
        }
    }

    component TimelineChart: PanelCard {
        id: chart
        required property string title
        required property string unit
        required property var metrics
        property real minimum: 0
        property real fixedMaximum: 0
        property real measuredMaximum: 0
        property real measuredMinimum: minimum
        readonly property real axisMin: Math.min(minimum, measuredMinimum)
        readonly property real axisMax: {
            if (fixedMaximum > 0) return fixedMaximum
            const delta = Math.max(1, measuredMaximum - axisMin)
            const step = Math.max(1, Math.pow(10, Math.floor(Math.log10(delta)) - 1))
            return axisMin + Math.max(4, Math.ceil(delta / (4 * step))) * 4 * step
        }

        // Bound all drawing to four channels x at most 900 rows, and coalesce
        // repaint requests from the model. No shader or continuous render timer.
        function schedule() { if (visible && !refresh.running) refresh.start() }
        onVisibleChanged: if (visible) schedule()
        Timer { id: refresh; interval: 90; repeat: false; onTriggered: if (chart.visible) graph.requestPaint() }
        Connections {
            target: panel.collector
            function onDataChanged() { chart.schedule() }
            function onRangeSecondsChanged() { chart.schedule() }
        }
        contentItem: ColumnLayout {
            spacing: 9
            RowLayout {
                Layout.fillWidth: true
                Header { text: chart.title }
                Caption { Layout.fillWidth: false; text: chart.unit }
            }
            Flow {
                Layout.fillWidth: true; spacing: 12
                Repeater {
                    model: chart.metrics
                    Row {
                        id: legend
                        required property var modelData
                        property var met: panel.readMetric(panel.latest, modelData.key)
                        spacing: 5
                        Rectangle { width: 9; height: 9; radius: 2; anchors.verticalCenter: parent.verticalCenter; color: legend.modelData.color }
                        Label {
                            text: legend.modelData.name + ": " + panel.valueText(legend.met, legend.modelData, chart.unit)
                            color: FluentTheme.primary; font.pixelSize: 12
                            Accessible.name: text + ", " + panel.description(legend.met, legend.modelData)
                            ToolTip.visible: legendHover.hovered
                            ToolTip.delay: 250
                            ToolTip.text: panel.description(legend.met, legend.modelData)
                            HoverHandler { id: legendHover }
                        }
                    }
                }
            }
            Rectangle {
                Layout.fillWidth: true; Layout.preferredHeight: 156
                Layout.minimumWidth: 0
                radius: 6; color: "#f9fafb"; border.color: FluentTheme.outline
                Canvas {
                    id: graph
                    objectName: "profilerChart_" + chart.metrics[0].key
                    anchors.fill: parent; anchors.margins: 2
                    renderTarget: Canvas.Image
                    readonly property real padLeft: 49
                    readonly property real padRight: 12
                    readonly property real padTop: 9
                    readonly property real padBottom: 23
                    readonly property real plotWidth: Math.max(1, width - padLeft - padRight)
                    readonly property real plotHeight: Math.max(1, height - padTop - padBottom)
                    property bool hasValues: false
                    function sampleX(row) {
                        return padLeft + (row.elapsed_ms - panel.windowStart) / panel.windowDuration * plotWidth
                    }
                    function sampleY(v) {
                        return padTop + plotHeight - (v - chart.axisMin) / (chart.axisMax - chart.axisMin) * plotHeight
                    }
                    onWidthChanged: chart.schedule()
                    onHeightChanged: chart.schedule()
                    onAvailableChanged: if (available) chart.schedule()
                    onPaint: {
                        if (!chart.visible) return
                        const rows = panel.samples
                        const c = getContext("2d")
                        c.reset()
                        c.clearRect(0, 0, width, height)
                        let low = chart.minimum, high = chart.minimum, any = false
                        for (const row of rows) {
                            if (row.elapsed_ms < panel.windowStart || row.elapsed_ms > panel.windowEnd) continue
                            for (const spec of chart.metrics) {
                                const met = panel.readMetric(row.metrics, spec.key)
                                if (panel.valid(met, spec)) { low = Math.min(low, met.value); high = Math.max(high, met.value); any = true }
                            }
                        }
                        chart.measuredMinimum = low
                        chart.measuredMaximum = high
                        hasValues = any
                        c.font = '10px "' + FluentTheme.uiFont + '"'
                        c.strokeStyle = "#e0e5eb"; c.lineWidth = 1; c.fillStyle = FluentTheme.secondary
                        for (let i = 0; i <= 4; ++i) {
                            const y = padTop + i * plotHeight / 4
                            const val = chart.axisMax - i * (chart.axisMax - chart.axisMin) / 4
                            c.beginPath(); c.moveTo(padLeft, y); c.lineTo(width - padRight, y); c.stroke()
                            c.textAlign = "right"; c.textBaseline = "middle"; c.fillText(String(Number(val.toFixed(1))), padLeft - 5, y)
                        }
                        for (let i = 0; i <= 4; ++i) {
                            const x = padLeft + i * plotWidth / 4
                            c.beginPath(); c.moveTo(x, padTop); c.lineTo(x, padTop + plotHeight); c.stroke()
                            c.textBaseline = "top"; c.textAlign = i === 0 ? "left" : i === 4 ? "right" : "center"
                            c.fillText(panel.relativeLabel((i / 4 - 1) * panel.windowDuration), x, padTop + plotHeight + 7)
                        }
                        // Min/max decimation in each real horizontal pixel, retaining
                        // endpoints and order; never join across null/stale/generation gaps.
                        c.save(); c.beginPath(); c.rect(padLeft, padTop, plotWidth, plotHeight); c.clip()
                        for (const spec of chart.metrics) {
                            c.strokeStyle = spec.color; c.fillStyle = spec.color
                            c.lineWidth = 1.8; c.lineJoin = "round"
                            c.setLineDash(spec.dashed ? [4, 4] : [])
                            let bucket = [], pixel = -1, last = null, pen = false
                            function flush() {
                                if (!bucket.length) return
                                let lo = 0, hi = 0
                                for (let j = 1; j < bucket.length; ++j) {
                                    if (bucket[j].value < bucket[lo].value) lo = j
                                    if (bucket[j].value > bucket[hi].value) hi = j
                                }
                                const indices = [0, lo, hi, bucket.length - 1].sort((a,b)=>a-b)
                                let prev = -1
                                for (const index of indices) {
                                    if (index === prev) continue
                                    const p = bucket[index], x = sampleX(p), y = sampleY(p.value)
                                    if (pen) c.lineTo(x, y)
                                    else { c.moveTo(x, y); pen = true }
                                    // A singleton segment remains visible as a dot.
                                    c.fillRect(x - 1, y - 1, 2, 2)
                                    prev = index
                                }
                                bucket = []
                            }
                            c.beginPath()
                            for (const row of rows) {
                                if (row.elapsed_ms < panel.windowStart || row.elapsed_ms > panel.windowEnd) continue
                                const met = panel.readMetric(row.metrics, spec.key)
                                const separated = last && (row.generation !== last.generation || row.elapsed_ms - last.elapsed_ms > 3 * spec.period)
                                if (!panel.valid(met, spec) || separated) {
                                    flush(); pen = false; last = null
                                }
                                if (!panel.valid(met, spec)) continue
                                const ix = Math.floor(sampleX(row))
                                if (bucket.length && pixel !== ix) flush()
                                pixel = ix
                                bucket.push({elapsed_ms:row.elapsed_ms, value:met.value})
                                last = row
                            }
                            flush(); c.stroke()
                        }
                        c.restore()
                    }
                    Label {
                        anchors.centerIn: parent; visible: !graph.hasValues
                        text: "N/A · Chưa có dữ liệu"; font.pixelSize: 12; color: FluentTheme.secondary
                    }
                    HoverHandler { id: pointer }
                    property string hoverDescription: {
                        if (!pointer.hovered || pointer.point.position.x < padLeft ||
                                pointer.point.position.x > width - padRight) return ""
                        const rows = panel.samples
                        if (!rows.length) return ""
                        const t = panel.windowStart + (pointer.point.position.x - padLeft) / plotWidth * panel.windowDuration
                        let lo = 0, hi = rows.length - 1
                        while (lo < hi) { const m = (lo + hi) >> 1; if (rows[m].elapsed_ms < t) lo = m + 1; else hi = m }
                        if (lo > 0 && Math.abs(rows[lo - 1].elapsed_ms - t) < Math.abs(rows[lo].elapsed_ms - t)) --lo
                        const row = rows[lo]
                        if (Math.abs(row.elapsed_ms - t) > 3000 || row.elapsed_ms < panel.windowStart || row.elapsed_ms > panel.windowEnd) return "N/A · Khoảng trống"
                        let lines = ["Thời gian phiên: " + (row.elapsed_ms / 1000).toFixed(1) + " s"]
                        for (const spec of chart.metrics) {
                            const met = panel.readMetric(row.metrics, spec.key)
                            lines.push(spec.name + ": " + panel.valueText(met, spec, chart.unit), panel.description(met, spec))
                        }
                        return lines.join("\n")
                    }
                    ToolTip.visible: hoverDescription.length > 0
                    ToolTip.delay: 250
                    ToolTip.text: hoverDescription
                    Accessible.name: chart.title + " (" + chart.unit + ")"
                    Accessible.description: "Biểu đồ theo thời gian; khoảng trống là mẫu thiếu hoặc quá hạn. Chú giải hiển thị giá trị mới nhất."
                }
            }
        }
    }

    GridLayout {
        Layout.fillWidth: true; Layout.minimumWidth: 0
        columns: panel.width >= 850 ? 2 : 1
        columnSpacing: 10; rowSpacing: 10
        TimelineChart { title: "Tốc độ khung hình"; unit: "fps"; metrics: panel.fpsMetrics; Layout.preferredWidth: 1; Layout.alignment: Qt.AlignTop }
        TimelineChart { title: "Mức sử dụng CPU"; unit: "%"; metrics: panel.cpuMetrics; fixedMaximum: 100; Layout.preferredWidth: 1; Layout.alignment: Qt.AlignTop }
        TimelineChart { title: "Bộ nhớ đang dùng"; unit: "MiB"; metrics: panel.ramMetrics; Layout.preferredWidth: 1; Layout.alignment: Qt.AlignTop }
        TimelineChart { title: "Nhiệt độ pin"; unit: "°C"; metrics: panel.temperatureMetrics; minimum: 0; Layout.preferredWidth: 1; Layout.alignment: Qt.AlignTop }
    }

    PanelCard {
        contentItem: ColumnLayout {
            spacing: 8
            Header { text: "Xuất dữ liệu CSV" }
            Caption { text: "Chỉ xuất khoảng đang xem, kể cả khi đang giữ biểu đồ. Không ghi serial hoặc đường dẫn cá nhân vào dữ liệu; không ghi đè tệp có sẵn." }
            FluentField {
                id: csvPath; objectName: "profilerExportPath"; Layout.fillWidth: true
                placeholderText: "Đường dẫn tuyệt đối tới tệp .csv mới"
                Accessible.name: "Đường dẫn lưu CSV hiệu năng"
                selectByMouse: true
            }
            FluentButton {
                objectName: "profilerExport"; text: "Xuất CSV"; symbol: "\uE896"
                enabled: panel.collector && panel.samples.length > 0 && csvPath.text.trim().length > 0
                onClicked: {
                    const success = panel.collector.exportWindow(csvPath.text.trim())
                    exportResult.text = success ? "Đã lưu tệp CSV." : "Không lưu được CSV. Hãy kiểm tra thư mục và chọn tên tệp mới."
                    exportResult.color = success ? FluentTheme.success : FluentTheme.danger
                }
            }
            Caption { id: exportResult; objectName: "profilerExportResult"; visible: text.length > 0; text: "" }
        }
    }
}
