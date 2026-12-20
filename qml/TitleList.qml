pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Bookii

// Titles on the pen or in the catalogue
RowList {
    id: list

    // The catalogue: whether the pen has a title, instead of its size
    property bool catalogue: false

    readonly property int numberWidth: 52
    readonly property int publisherWidth: width > 640 ? 170 : 0
    readonly property int versionWidth: 56
    readonly property int lastWidth: 78

    columns: [
        ColumnTitle { rows: list.rows; sortKey: "id"; text: qsTr("No."); Layout.preferredWidth: list.numberWidth },
        ColumnTitle { rows: list.rows; sortKey: "name"; text: qsTr("Title"); Layout.fillWidth: true },
        ColumnTitle {
            rows: list.rows
            sortKey: "publisher"
            text: qsTr("Publisher")
            visible: list.publisherWidth > 0
            Layout.preferredWidth: list.publisherWidth
        },
        ColumnTitle {
            rows: list.rows
            sortKey: "version"
            text: qsTr("Version")
            alignRight: true
            Layout.preferredWidth: list.versionWidth
        },
        ColumnTitle {
            rows: list.rows
            sortKey: list.catalogue ? "onPen" : "size"
            text: list.catalogue ? qsTr("Pen") : qsTr("Size")
            alignRight: true
            Layout.preferredWidth: list.lastWidth
        }
    ]

    delegate: RowDelegate {
        id: row
        required property string number
        required property string name
        required property string publisher
        required property int version
        required property string sizeText
        required property bool hasAudio
        required property int onPen

        Label {
            Layout.preferredWidth: list.numberWidth
            text: row.number
            color: Theme.textMuted
        }
        Label {
            Layout.fillWidth: true
            text: list.catalogue || row.hasAudio ? row.name : qsTr("%1 (audio missing)").arg(row.name)
            color: list.catalogue || row.hasAudio ? Theme.s.text_default : Theme.s.danger_default
            elide: Text.ElideRight
        }
        Label {
            Layout.preferredWidth: list.publisherWidth
            visible: list.publisherWidth > 0
            text: row.publisher
            color: Theme.textMuted
            elide: Text.ElideRight
        }
        Label {
            Layout.preferredWidth: list.versionWidth
            horizontalAlignment: Text.AlignRight
            text: row.version > 0 ? row.version : "?"
        }
        Label {
            Layout.preferredWidth: list.lastWidth
            horizontalAlignment: Text.AlignRight
            readonly property bool outdated: list.catalogue && row.onPen > 0 && row.onPen < row.version
            text: !list.catalogue ? row.sizeText : outdated ? qsTr("Update") : row.onPen > 0 ? qsTr("On the pen") : ""
            color: !list.catalogue ? Theme.s.text_default
                                   : outdated ? Theme.s.warning_default : Theme.s.success_default
        }
    }
}
