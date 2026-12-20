import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import IgittStyle as Styles
import Bookii

// The titles on the pen
RowLayout {
    id: page

    signal removeRequested()

    spacing: Theme.gap

    TitleList {
        id: list
        Layout.fillWidth: true
        Layout.fillHeight: true
        rows: PenManager.titles
        onDeleteRequested: if (removeButton.enabled) page.removeRequested()
        bar: [
            Button {
                text: qsTr("Get new titles and updates")
                icon.source: Icons.source("cloud-download")
                highlighted: true
                enabled: PenManager.connected && !PenManager.busy
                onClicked: PenManager.planSync()
            },
            Label {
                Layout.fillWidth: true
                elide: Text.ElideRight
                color: Theme.textMuted
                text: PenManager.pendingCount === 0 ? ""
                    : PenManager.pendingCount === 1 ? qsTr("1 title you tapped is waiting")
                    : qsTr("%1 titles you tapped are waiting").arg(PenManager.pendingCount)
            }
        ]

        EmptyNote {
            parent: list.view
            anchors.centerIn: parent
            visible: list.rows.count === 0
            iconName: PenManager.connected ? "book-open" : "unplug"
            title: PenManager.connected ? qsTr("No titles on the pen") : qsTr("No pen connected")
            text: PenManager.connected ? qsTr("Tap a book's activation symbol with the pen, or pick a title from the catalogue.")
                                       : qsTr("Plug the pen in with its cable and wait a moment.")
        }
    }

    TitleDetails {
        Layout.fillHeight: true
        rows: PenManager.titles
        emptyText: PenManager.connected ? qsTr("Choose a title to see more about it.") : ""
        actions: Button {
            id: removeButton
            Layout.fillWidth: true
            visible: PenManager.titles.selected.length > 0
            enabled: visible && PenManager.connected && !PenManager.busy
            text: qsTr("Remove from the pen…")
            icon.source: Icons.source("trash-2")
            onClicked: page.removeRequested()
        }
    }
}
