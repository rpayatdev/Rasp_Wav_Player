import QtQuick

Item {
    id: root
    property string text: ""
    property string fontFamily: Qt.application.font.family
    readonly property bool small: normalMetrics.width > width
    readonly property bool overflow: smallMetrics.width > width
    clip: true
    TextMetrics { id: normalMetrics; text: root.text; font.family: root.fontFamily; font.pointSize: (18) * fontPointScale; font.bold: true }
    TextMetrics { id: smallMetrics; text: root.text; font.family: root.fontFamily; font.pointSize: (16.2) * fontPointScale; font.bold: true }
    Text {
        id: label
        objectName: "currentTitleText"
        text: root.text
        textFormat: Text.PlainText
        font.family: root.fontFamily
        font.pointSize: (root.small ? 16.2 : 18) * fontPointScale
        font.bold: true
        color: "#c2c7d0"
        anchors.verticalCenter: parent.verticalCenter
    }
    NumberAnimation {
        id: marquee
        target: label
        property: "x"
        from: 0
        to: -label.implicitWidth
        duration: 20000
        loops: Animation.Infinite
        running: root.overflow
    }
    onTextChanged: { label.x = 0; if (overflow) marquee.restart() }
    onOverflowChanged: { if (!overflow) { marquee.stop(); label.x = 0 } }
}
