import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import IgittStyle as Styles
import Bookii

// A framed list: titles of its columns, the rows, and a bar below. The
// rows are RowDelegates; several can be chosen with Ctrl, Shift, Ctrl+A and
// the arrow keys.
Panel {
    id: panel

    required property RowModel rows
    property alias delegate: list.delegate
    property alias columns: columnRow.data
    property alias bar: barRow.data
    property alias view: list

    signal activated()
    signal deleteRequested()

    padding: 1
    filled: true

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        RowLayout {
            id: columnRow
            Layout.fillWidth: true
            Layout.fillHeight: false // a layout in a layout would take its share
            Layout.leftMargin: Theme.rowInsetX + 8
            Layout.rightMargin: Theme.rowInsetX + 8
            spacing: Styles.Primitives.spacing.sp150
        }
        Line { Layout.fillWidth: true }

        ListView {
            id: list
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            topMargin: Theme.listMargin
            bottomMargin: Theme.listMargin
            model: panel.rows
            activeFocusOnTab: true
            ScrollBar.vertical: ScrollBar { }

            function activate() { panel.activated() }
            function go(by) {
                const row = panel.rows.move(by)
                if (row >= 0)
                    positionViewAtIndex(row, ListView.Contain)
            }
            Keys.onUpPressed: go(-1)
            Keys.onDownPressed: go(1)
            Keys.onReturnPressed: panel.activated()
            Keys.onDeletePressed: panel.deleteRequested()
            Keys.onPressed: event => {
                if (event.matches(StandardKey.SelectAll)) {
                    panel.rows.selectAll()
                    event.accepted = true
                }
            }
        }

        Line { Layout.fillWidth: true; visible: barRow.children.length > 0 }
        RowLayout {
            id: barRow
            Layout.fillWidth: true
            Layout.fillHeight: false
            Layout.margins: Theme.gap
            visible: children.length > 0
            spacing: Styles.Primitives.spacing.sp100
        }
    }
}
