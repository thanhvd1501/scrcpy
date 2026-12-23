import QtQuick

// Samples the prefiltered static canvas in window coordinates. Only the two
// outer panels have a backing store; scroll/telemetry never redraw the blur.
Item {
    id: panel
    required property Item canvasItem
    property real radius: GlassTheme.panelRadius
    Canvas {
        id: frost
        anchors.fill: parent
        readonly property url plate: Qt.resolvedUrl("art/studio-frost.jpg")
        Component.onCompleted: loadImage(plate)
        onImageLoaded: requestPaint()
        onWidthChanged: requestPaint()
        onHeightChanged: requestPaint()
        Connections {
            target: panel
            function onXChanged() { frost.requestPaint() }
            function onYChanged() { frost.requestPaint() }
        }
        Connections {
            target: panel.canvasItem
            function onWidthChanged() { frost.requestPaint() }
            function onHeightChanged() { frost.requestPaint() }
        }
        onPaint: {
            if (!isImageLoaded(plate) || !panel.canvasItem || !width || !height) return
            let p = mapToItem(panel.canvasItem, 0, 0)
            let c = getContext("2d"); c.reset()
            c.save(); c.beginPath(); c.roundedRect(0, 0, width, height, panel.radius, panel.radius); c.clip()
            c.drawImage(plate, -p.x, -p.y, panel.canvasItem.width, panel.canvasItem.height)
            c.restore()
        }
    }
    GlassSurface { anchors.fill: parent; radius: panel.radius }
}
