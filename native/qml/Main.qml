import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Dialogs
import QtQuick.Window

ApplicationWindow {
    id: window
    objectName: "mainWindow"
    width: 800
    height: 480
    minimumWidth: windowed ? 800 : 0
    maximumWidth: windowed ? 800 : 16777215
    minimumHeight: windowed ? 480 : 0
    maximumHeight: windowed ? 480 : 16777215
    flags: windowed ? Qt.Window : Qt.Window | Qt.FramelessWindowHint
    visibility: windowed ? Window.Windowed : Window.FullScreen
    title: "Wav - Player"
    color: "#13171f"
    font.pointSize: (18) * fontPointScale
    onClosing: function(event) { player.close() }

    FolderDialog {
        id: folderPicker
        title: "Root-Verzeichnis wählen"
        acceptLabel: "Auswählen"
        rejectLabel: "Abbrechen"
        onAccepted: player.loadRoot(selectedFolder)
    }
    Shortcut { sequence: "Space"; onActivated: gpio.simulatePress() }

    Item {
        id: canvas
        objectName: "designCanvas"
        anchors.left: parent.left
        anchors.top: parent.top
        width: 800
        height: 480
        transformOrigin: Item.TopLeft
        scale: Math.min(1, parent.width / width, parent.height / height)
        clip: true
        Button {
            objectName: "closeButton"
            x: 750; y: 9; width: 32; height: 32
            text: "✕"
            Accessible.name: "Anwendung schließen"
            background: Rectangle { radius: 18; color: parent.down ? "#353942" : "transparent"; border.color: "#66ffffff" }
            contentItem: Text { text: parent.text; color: "#c2c7d0"; font.pointSize: (19.8) * fontPointScale; horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter }
            onClicked: player.close()
        }
        Rectangle {
            id: playerCard
            objectName: "playerCard"
            x: 18; y: 43; width: 270; height: 420; radius: 21.6; color: "#1b1b1b"
            Rectangle { x: 0; y: 0; width: parent.width; height: 67; color: "#181c25"; radius: 21.6 }
            Rectangle { x: 0; y: 34; width: parent.width; height: 33; color: "#181c25" }
            Rectangle { x: 0; y: 66; width: parent.width; height: 1; color: "#202632" }
            Text { x: 27; y: 23; text: "🎵"; font.pointSize: (18) * fontPointScale}
            TitleText { x: 56; y: 12; width: 187; height: 43; text: player.currentName }
            Row {
                objectName: "playbackButtons"
                x: 27; y: 94; spacing: 18
                Repeater {
                    model: ["⏮", "", "⏭"]
                    delegate: Button {
                        required property int index
                        required property string modelData
                        objectName: index === 0 ? "previousButton" : index === 1 ? "playButton" : "nextButton"
                        width: 60; height: 60
                        enabled: index === 1 ? player.ready : player.tracks.length > 0
                        text: index === 1 ? (player.isPlaying ? "⏸" : "▶") : modelData
                        Accessible.name: index === 0 ? "Vorheriger Titel" : index === 1 ? (player.isPlaying ? "Pause" : "Wiedergabe") : "Nächster Titel"
                        background: Rectangle { radius: 30; color: !parent.enabled ? "#264453" : parent.down ? "#029bd2" : "#0172ad"; opacity: parent.enabled ? 1 : 0.5 }
                        contentItem: Text { text: parent.text; font.pointSize: (23.4) * fontPointScale; color: "white"; horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter }
                        onClicked: { if (index === 0) player.previous(); else if (index === 1) player.toggle(); else player.next() }
                    }
                }
            }
            TouchSlider {
                id: seek
                objectName: "seekSlider"
                x: 27; y: 172; width: 216
                from: 0; to: 100; stepSize: 0.1
                enabled: player.ready
                Accessible.name: "Abspielposition"
                onMoved: player.seekToFraction(value / 100)
                Binding { target: seek; property: "value"; value: player.durationSeconds > 0 ? player.positionSeconds / player.durationSeconds * 100 : 0; when: !seek.pressed; restoreMode: Binding.RestoreNone }
            }
            Text { objectName: "positionLabel"; x: 27; y: 210; text: player.timeText(player.positionSeconds); color: "#c2c7d0"; font.pointSize: (14.4) * fontPointScale}
            Text { objectName: "durationLabel"; x: 170; y: 210; width: 73; horizontalAlignment: Text.AlignRight; text: player.timeText(player.durationSeconds); color: "#c2c7d0"; font.pointSize: (14.4) * fontPointScale}
            Text { x: 27; y: 249; text: "Volume"; color: "#c2c7d0"; font.pointSize: (15.3) * fontPointScale}
            TouchSlider {
                id: volume
                objectName: "volumeSlider"
                x: 27; y: 278; width: 216
                Accessible.name: "Lautstärke"
                onMoved: player.setVolume(value)
                Binding { target: volume; property: "value"; value: player.volumeLinear; when: !volume.pressed; restoreMode: Binding.RestoreNone }
            }
            Text {
                objectName: "preloadStatus"
                x: 27; y: 340; width: 216
                text: player.statusText; textFormat: Text.PlainText
                color: "#a4a8af"; font.pointSize: (9) * fontPointScale; wrapMode: Text.Wrap
            }
            Text {
                objectName: "gpioStatus"
                x: 27; y: 382; width: 216
                text: "GPIO-Button: " + (player.gpioStatus === "verbunden" ? "🟢 " : player.gpioStatus === "Fehler" ? "🔴 " : "⚪ ") + player.gpioStatus
                textFormat: Text.PlainText; color: "#a4a8af"; font.pointSize: (9) * fontPointScale
            }
        }
        Rectangle {
            objectName: "folderCard"
            x: 306; y: 43; width: 230; height: 420; radius: 21.6; color: "#1b1b1b"
            Rectangle { width: parent.width; height: 67; color: "#181c25"; radius: 21.6 }
            Rectangle { y: 34; width: parent.width; height: 33; color: "#181c25" }
            Rectangle { y: 66; width: parent.width; height: 1; color: "#202632" }
            Text { x: 27; y: 23; text: "Ordner"; color: "#c2c7d0"; font.bold: true; font.pointSize: (18) * fontPointScale}
            Button {
                objectName: "pickFolderButton"
                x: 156; y: 14; width: 53; height: 39
                text: "📂"; enabled: !player.isScanning
                Accessible.name: "Root-Verzeichnis wählen"
                background: Rectangle { radius: 5; color: parent.down ? "#029bd2" : "#0172ad" }
                contentItem: Text { text: parent.text; font.pointSize: (18) * fontPointScale; horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter }
                onClicked: folderPicker.open()
            }
            FileList {
                objectName: "folderList"
                x: 27; y: 103; width: 176; height: 300
                visible: player.folders.length > 0
                model: player.folders
                directoryList: true
                selectedPath: player.selectedDirectory
                onSelected: function(index, path) { player.selectDirectory(path) }
            }
            Text {
                x: 27; y: 103; width: 176
                visible: player.folders.length === 0
                text: "Noch kein Ordner gewählt."; color: "#a4a8af"; font.pointSize: (14.4) * fontPointScale; wrapMode: Text.Wrap
            }
        }
        Rectangle {
            objectName: "playlistCard"
            x: 554; y: 43; width: 230; height: 420; radius: 21.6; color: "#1b1b1b"
            Rectangle { width: parent.width; height: 67; color: "#181c25"; radius: 21.6 }
            Rectangle { y: 34; width: parent.width; height: 33; color: "#181c25" }
            Rectangle { y: 66; width: parent.width; height: 1; color: "#202632" }
            Text { x: 27; y: 23; text: "Playlist"; color: "#c2c7d0"; font.bold: true; font.pointSize: (18) * fontPointScale}
            FileList {
                id: playlist
                objectName: "playlistList"
                x: 27; y: 103; width: 176; height: 300
                visible: player.tracks.length > 0
                model: player.tracks
                selectedIndex: player.currentIndex
                onSelected: function(index, path) { player.selectTrack(index) }
            }
            Text {
                x: 27; y: 103; width: 176
                visible: player.tracks.length === 0
                text: "Keine .wav-Dateien im gewählten Ordner gefunden."
                color: "#c2c7d0"; font.pointSize: (15.3) * fontPointScale; wrapMode: Text.Wrap
            }
        }
        Connections {
            target: player
            function onScrollRequested(where) {
                Qt.callLater(function() {
                    if (where === "top") playlist.positionViewAtBeginning()
                    else if (where === "bottom") playlist.positionViewAtEnd()
                    else if (player.currentIndex >= 0) playlist.positionViewAtIndex(player.currentIndex, ListView.Contain)
                })
            }
        }
    }
    Popup {
        id: errorPopup
        objectName: "errorPopup"
        parent: canvas
        anchors.centerIn: parent
        width: 420; height: 350
        z: 200
        modal: true; focus: true; closePolicy: Popup.CloseOnEscape
        padding: 18
        background: Rectangle { color: "#1d1d1d"; radius: 18; border.color: "#24ffffff" }
        onOpened: dismiss.forceActiveFocus()
        onClosed: {
            if (player.errors.length > 0) player.dismissError()
        }
        contentItem: Item {
            Text {
                id: errorTitle
                objectName: "errorTitle"
                width: parent.width; height: 50
                text: player.errors.length > 0 ? player.errors[0].title : ""
                textFormat: Text.PlainText; color: "#c2c7d0"; font.pointSize: (18) * fontPointScale; font.bold: true; wrapMode: Text.Wrap
            }
            ScrollView {
                x: 0; y: 55; width: parent.width; height: 170
                contentWidth: availableWidth
                TextArea {
                    objectName: "errorMessage"
                    readOnly: true
                    text: player.errors.length > 0 ? player.errors[0].message : ""
                    textFormat: TextEdit.PlainText; wrapMode: TextEdit.WrapAnywhere
                    color: "#c2c7d0"; font.pointSize: (15.5) * fontPointScale
                    background: null
                }
            }
            Text { y: 233; text: player.errors.length > 1 ? "Noch " + (player.errors.length - 1) + " weitere Meldungen." : ""; color: "#a4a8af"; font.pointSize: (13.5) * fontPointScale}
            Button {
                id: dismiss
                objectName: "dismissErrorButton"
                x: parent.width - width; y: 270; width: 125; height: 40
                text: "Schliessen"
                onClicked: player.dismissError()
            }
        }
    }
    Connections {
        target: player
        function onErrorsChanged() {
            if (player.errors.length > 0) Qt.callLater(function() { errorPopup.open() })
            else errorPopup.close()
        }
    }
    Component.onCompleted: {
        if (player.errors.length > 0) errorPopup.open()
    }
}
