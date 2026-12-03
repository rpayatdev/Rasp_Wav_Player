import QtQuick
import QtQuick.Controls.Basic

ListView {
    id: list
    property bool directoryList: false
    property int selectedIndex: -1
    property string selectedPath: ""
    signal selected(int index, string path)
    clip: true
    spacing: directoryList ? 1.8 : 10
    boundsBehavior: Flickable.StopAtBounds
    flickableDirection: Flickable.VerticalFlick
    ScrollBar.vertical: ScrollBar { width: 6; policy: ScrollBar.AsNeeded }
    delegate: ItemDelegate {
        id: entry
        required property int index
        required property var modelData
        readonly property bool current: list.directoryList ? modelData.path === list.selectedPath : index === list.selectedIndex
        width: list.width - 6
        height: 28
        padding: 2
        Accessible.name: modelData.name
        contentItem: Row {
            spacing: 3.6
            Text { text: list.directoryList ? "📁" : "🎵"; font.pointSize: (13.5) * fontPointScale; anchors.verticalCenter: parent.verticalCenter }
            Text {
                text: entry.modelData.name
                textFormat: Text.PlainText
                width: entry.width - 27
                anchors.verticalCenter: parent.verticalCenter
                elide: Text.ElideRight
                font.pointSize: (entry.current && !list.directoryList ? 14.4 : 13.5) * fontPointScale
                font.bold: entry.current
                color: "#c2c7d0"
            }
        }
        background: Rectangle {
            radius: 10.8
            color: entry.current ? (list.directoryList ? "#383838" : "#422032") : entry.hovered ? "#292929" : "transparent"
            border.color: entry.activeFocus ? "#ffdd55" : "transparent"
            Rectangle {
                visible: entry.current
                x: 2.2; y: parent.height * 0.15
                width: 3; height: parent.height * 0.7; radius: 1.5
                gradient: Gradient {
                    GradientStop { position: 0; color: list.directoryList ? "#4ade80" : "#ff4bba" }
                    GradientStop { position: 1; color: list.directoryList ? "#22d3ee" : "#ffdd55" }
                }
            }
        }
        onClicked: list.selected(index, modelData.path)
        ToolTip {
            visible: entry.hovered || entry.down
            delay: 700
            width: Math.min(740, pathLabel.implicitWidth + 24)
            contentItem: Text {
                id: pathLabel
                text: entry.modelData.fullPath || entry.modelData.path
                textFormat: Text.PlainText
                wrapMode: Text.WrapAnywhere
                color: "#c2c7d0"
                font.pointSize: (13) * fontPointScale
            }
        }
    }
}
