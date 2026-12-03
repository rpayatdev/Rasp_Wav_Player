import QtQuick
import QtQuick.Controls.Basic

Slider {
    id: control
    height: 28
    padding: 0
    from: 0
    to: 1
    stepSize: 0.01
    touchDragThreshold: 0
    background: Rectangle {
        x: control.leftPadding
        y: control.topPadding + control.availableHeight / 2 - height / 2
        width: control.availableWidth
        height: 6
        radius: 3
        color: control.enabled ? "#373c44" : "#292d34"
        Rectangle {
            width: control.visualPosition * parent.width
            height: parent.height
            radius: parent.radius
            color: control.enabled ? "#0172ad" : "#46515b"
        }
    }
    handle: Rectangle {
        x: control.leftPadding + control.visualPosition * (control.availableWidth - width)
        y: control.topPadding + control.availableHeight / 2 - height / 2
        width: 22
        height: 22
        radius: 11
        color: control.pressed ? "#029bd2" : control.enabled ? "#0172ad" : "#46515b"
        border.color: control.activeFocus ? "#ffdd55" : "transparent"
        border.width: 2
    }
}
