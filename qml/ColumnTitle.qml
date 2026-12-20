import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import IgittStyle as Styles
import Bookii

// The title of a list's column; a click sorts by it.
AbstractButton {
    id: control

    required property RowModel rows
    required property string sortKey
    property bool alignRight: false
    readonly property bool sorted: rows.sortKey === sortKey

    implicitWidth: line.implicitWidth
    implicitHeight: 28
    hoverEnabled: true
    Accessible.name: qsTr("Sort by %1").arg(text)
    onClicked: rows.sortBy(sortKey)

    contentItem: Item {
        Row {
            id: line
            anchors.verticalCenter: parent.verticalCenter
            x: control.alignRight ? parent.width - width : 0
            spacing: Styles.Primitives.spacing.sp025
            layoutDirection: control.alignRight ? Qt.RightToLeft : Qt.LeftToRight
            Label {
                text: control.text
                font.pixelSize: Theme.small
                font.weight: Styles.Primitives.fontWeight.semiBold
                color: control.hovered || control.sorted ? Theme.s.text_default : Theme.textMuted
            }
            Icon {
                anchors.verticalCenter: parent.verticalCenter
                visible: control.sorted
                name: control.rows.descending ? "chevron-down" : "chevron-up"
                size: 12
            }
        }
    }
}
