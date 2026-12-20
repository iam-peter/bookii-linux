import QtQuick
import QtQuick.Controls
import Bookii

// A framed area. filled: the color of a list instead of the window's.
Frame {
    id: control

    property bool filled: false

    padding: 9

    background: Rectangle {
        color: control.filled ? Theme.s.background_elevated : "transparent"
        border.color: Theme.s.stroke_subtle
        radius: Theme.radius
    }
}
