import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import IgittStyle as Styles
import Bookii

// A row of a RowList; its cells go into it. Chosen and hovered rows are
// rounded and inset, so they fit the list's border.
ItemDelegate {
    id: row

    required property int index
    required property bool selected
    default property alias cells: cellRow.data

    styles: [Styles.ItemStyle.listRow]
    width: ListView.view ? ListView.view.width : implicitWidth
    implicitHeight: 30
    highlighted: selected
    leftInset: Theme.rowInsetX
    rightInset: Theme.rowInsetX
    topInset: Theme.rowInsetY
    bottomInset: Theme.rowInsetY
    leftPadding: Theme.rowInsetX + 8
    rightPadding: Theme.rowInsetX + 8
    topPadding: 0
    bottomPadding: 0

    contentItem: RowLayout {
        id: cellRow
        spacing: Styles.Primitives.spacing.sp150
    }

    onClicked: {
        ListView.view.forceActiveFocus()
        ListView.view.model.click(index)
    }
    onDoubleClicked: ListView.view.activate()
}
