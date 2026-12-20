pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import IgittStyle as Styles
import Bookii

// Your own files on the pen: music, or recordings made with stickers
ColumnLayout {
    id: page

    required property string folder // as PenManager names it
    required property RowModel rows
    required property ConfirmDialog confirm
    property string hint
    property string emptyTitle
    readonly property bool ready: PenManager.connected && !PenManager.busy

    spacing: Theme.gap

    function add(files) {
        const twice = PenManager.alreadyOnPen(folder, files)
        if (twice.length === 0)
            PenManager.addAudio(folder, files)
        else
            confirm.ask(qsTr("Replace files on the pen?"), confirm.some(twice), qsTr("Replace"), true,
                        () => PenManager.addAudio(folder, files))
    }
    function save(target) {
        const names = rows.selected
        const twice = PenManager.alreadyIn(target, names)
        if (twice.length === 0)
            PenManager.saveAudio(folder, names, target)
        else
            confirm.ask(qsTr("Replace files in this folder?"), confirm.some(twice), qsTr("Replace"), true,
                        () => PenManager.saveAudio(folder, names, target))
    }
    function remove() {
        const names = rows.selected
        if (names.length === 0 || !ready)
            return
        confirm.ask(names.length === 1 ? qsTr("Delete this file from the pen?") : qsTr("Delete %1 files from the pen?").arg(names.length),
                    confirm.some(names) + "\n\n" + qsTr("This cannot be undone."), qsTr("Delete"), true,
                    () => PenManager.deleteAudio(folder, names))
    }

    Hint {
        Layout.fillWidth: true
        Layout.leftMargin: Styles.Primitives.spacing.sp050
        text: page.hint
    }

    RowList {
        id: list
        Layout.fillWidth: true
        Layout.fillHeight: true
        rows: page.rows
        onActivated: if (rows.current.url) Qt.openUrlExternally(rows.current.url)
        onDeleteRequested: page.remove()

        columns: [
            ColumnTitle { rows: page.rows; sortKey: "name"; text: qsTr("File"); Layout.fillWidth: true },
            ColumnTitle { rows: page.rows; sortKey: "changed"; text: qsTr("Changed"); alignRight: true; Layout.preferredWidth: 100 },
            ColumnTitle { rows: page.rows; sortKey: "size"; text: qsTr("Size"); alignRight: true; Layout.preferredWidth: 90 }
        ]
        delegate: RowDelegate {
            id: row
            required property string name
            required property string sizeText
            required property string changedText
            Label { Layout.fillWidth: true; text: row.name; elide: Text.ElideMiddle }
            Label {
                Layout.preferredWidth: 100
                horizontalAlignment: Text.AlignRight
                text: row.changedText
                color: Theme.textMuted
            }
            Label { Layout.preferredWidth: 90; horizontalAlignment: Text.AlignRight; text: row.sizeText }
        }
        bar: [
            Button {
                text: qsTr("Add files…")
                icon.source: Icons.source("plus")
                highlighted: true
                enabled: page.ready
                onClicked: openDialog.open()
            },
            Item { Layout.fillWidth: true },
            Button {
                text: qsTr("Play")
                icon.source: Icons.source("play")
                enabled: page.rows.current.url !== undefined
                onClicked: Qt.openUrlExternally(page.rows.current.url)
            },
            Button {
                text: qsTr("Save copies…")
                icon.source: Icons.source("save")
                enabled: page.ready && page.rows.selected.length > 0
                onClicked: folderDialog.open()
            },
            Button {
                text: qsTr("Delete…")
                icon.source: Icons.source("trash-2")
                enabled: page.ready && page.rows.selected.length > 0
                onClicked: page.remove()
            }
        ]

        EmptyNote {
            parent: list.view
            anchors.centerIn: parent
            visible: page.rows.count === 0
            iconName: PenManager.connected ? (page.folder === "music" ? "music" : "mic") : "unplug"
            title: PenManager.connected ? page.emptyTitle : qsTr("No pen connected")
            text: PenManager.connected ? qsTr("Add MP3 or WAV files, or drop them here.")
                                       : qsTr("Plug the pen in with its cable and wait a moment.")
        }
        DropArea {
            id: drop
            parent: list.view
            anchors.fill: parent
            enabled: page.ready
            keys: ["text/uri-list"]
            onDropped: event => page.add(event.urls)
            Rectangle {
                anchors.fill: parent
                anchors.margins: 4
                visible: drop.containsDrag
                color: "transparent"
                radius: Theme.radius
                border.width: 2
                border.color: Theme.s.stroke_focus
            }
        }
    }

    FileDialog {
        id: openDialog
        title: qsTr("Add files to the pen")
        fileMode: FileDialog.OpenFiles
        nameFilters: [qsTr("MP3 and WAV (*.mp3 *.wav *.MP3 *.WAV)")]
        onAccepted: page.add(selectedFiles)
    }
    FolderDialog {
        id: folderDialog
        title: qsTr("Save copies in")
        onAccepted: page.save(selectedFolder)
    }
}
