import QtQuick

// The owning control supplies the localized accessible name.
Text {
    required property string glyph
    text: glyph
    font.family: FluentTheme.symbolFont
    font.pixelSize: 16
    color: "#323232"
    horizontalAlignment: Text.AlignHCenter
    verticalAlignment: Text.AlignVCenter
    Accessible.ignored: true
}
