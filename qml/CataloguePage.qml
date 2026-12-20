import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import IgittStyle as Styles
import Bookii

// Every title the server offers
RowLayout {
    id: page

    readonly property bool empty: PenManager.catalogue.total === 0

    spacing: Theme.gap
    function load() {
        if (visible && empty)
            PenManager.loadCatalogue()
    }
    onVisibleChanged: load()

    ColumnLayout {
        Layout.fillWidth: true
        Layout.fillHeight: true
        spacing: Theme.gap

        RowLayout {
            Layout.fillWidth: true
            spacing: Styles.Primitives.spacing.sp150
            TextField {
                id: search
                objectName: "search"
                Layout.fillWidth: true
                placeholderText: qsTr("Search title, author, publisher, number or ISBN  (Ctrl+F)")
                leadingIcon: Icons.source("search")
                selectByMouse: true
                onTextChanged: PenManager.catalogue.filter = text
                Keys.onEscapePressed: clear()
                Keys.onDownPressed: {
                    list.view.forceActiveFocus()
                    list.view.go(1)
                }
                trailingItems: IconButton {
                    visible: search.text !== ""
                    styles: [Styles.ButtonStyle.small]
                    iconName: "x"
                    toolTip: qsTr("Clear the search")
                    focusPolicy: Qt.NoFocus
                    onClicked: search.clear()
                }
                Shortcut {
                    sequences: [StandardKey.Find]
                    enabled: page.visible
                    onActivated: {
                        search.forceActiveFocus()
                        search.selectAll()
                    }
                }
            }
            Label {
                visible: !page.empty
                color: Theme.textMuted
                text: search.text === "" ? qsTr("%1 titles").arg(PenManager.catalogue.total)
                                         : qsTr("%1 of %2 titles").arg(PenManager.catalogue.count).arg(PenManager.catalogue.total)
            }
        }

        TitleList {
            id: list
            Layout.fillWidth: true
            Layout.fillHeight: true
            rows: PenManager.catalogue
            catalogue: true
            onActivated: if (addButton.enabled) PenManager.installSelected()

            EmptyNote {
                parent: list.view
                anchors.centerIn: parent
                visible: list.rows.count === 0 && !PenManager.busy
                iconName: "search"
                title: page.empty ? qsTr("The catalogue is not loaded") : qsTr("Nothing found")
                text: page.empty ? "" : qsTr("Try fewer or other words.")
            }
            Button {
                parent: list.view
                anchors.horizontalCenter: parent.horizontalCenter
                y: parent.height / 2 + 52
                visible: page.empty && !PenManager.busy
                text: qsTr("Load the catalogue")
                onClicked: page.load()
            }
        }
    }

    TitleDetails {
        Layout.fillHeight: true
        rows: PenManager.catalogue
        emptyText: qsTr("Choose a title to see more about it, or several with Ctrl.")
        actions: [
            Hint {
                Layout.fillWidth: true
                visible: !PenManager.connected && addButton.visible
                text: qsTr("Plug in the pen to put titles on it.")
            },
            Button {
                id: addButton
                Layout.fillWidth: true
                readonly property var title: PenManager.catalogue.current
                visible: PenManager.catalogue.selected.length > 0
                enabled: visible && PenManager.connected && !PenManager.busy
                highlighted: true
                text: !title.id || title.onPen === 0 ? qsTr("Put on the pen")
                    : title.onPen < title.version ? qsTr("Update on the pen") : qsTr("Put on the pen again")
                icon.source: Icons.source("download")
                onClicked: PenManager.installSelected()
            }
        ]
    }
}
