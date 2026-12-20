import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import IgittStyle as Styles
import Bookii

// What an empty list says in its middle
ColumnLayout {
    id: note

    property string iconName
    property string title
    property string text

    spacing: Styles.Primitives.spacing.sp075

    Icon {
        Layout.alignment: Qt.AlignHCenter
        Layout.bottomMargin: Styles.Primitives.spacing.sp050
        visible: note.iconName !== ""
        name: note.iconName
        size: 32
        color: Theme.textMuted
    }
    Label {
        Layout.alignment: Qt.AlignHCenter
        text: note.title
        font.weight: Styles.Primitives.fontWeight.semiBold
    }
    Hint {
        Layout.alignment: Qt.AlignHCenter
        Layout.maximumWidth: 360
        visible: text !== ""
        horizontalAlignment: Text.AlignHCenter
        text: note.text
    }
}
