pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import IgittStyle as Styles
import Bookii

// The chosen title beside the list: its cover, what is known about it, and
// what can be done with it.
Panel {
    id: panel

    required property RowModel rows
    property string emptyText
    property alias actions: actionColumn.data
    readonly property var title: rows.current
    readonly property bool one: title.id !== undefined

    implicitWidth: 280

    ColumnLayout {
        anchors.fill: parent
        spacing: Styles.Primitives.spacing.sp100

        Item {
            id: coverBox
            Layout.fillWidth: true
            Layout.preferredHeight: Math.min(260, panel.height * 0.42)
            visible: panel.one && cover.status !== Image.Null && cover.status !== Image.Error
            Image {
                id: cover
                anchors.fill: parent
                source: panel.one ? panel.title.cover : ""
                asynchronous: true
                fillMode: Image.PreserveAspectFit
                sourceSize.height: 520
                mipmap: true
            }
        }
        Label {
            Layout.fillWidth: true
            visible: panel.one
            text: panel.one ? panel.title.name : ""
            font.pixelSize: Styles.Primitives.fontSize.title
            font.weight: Styles.Primitives.fontWeight.semiBold
            wrapMode: Text.Wrap
            maximumLineCount: 4
            elide: Text.ElideRight
        }
        GridLayout {
            Layout.fillWidth: true
            visible: panel.one
            columns: 2
            columnSpacing: Styles.Primitives.spacing.sp150
            rowSpacing: Styles.Primitives.spacing.sp050
            Repeater {
                model: {
                    if (!panel.one)
                        return []
                    const t = panel.title
                    const version = t.version === 0 ? qsTr("unknown")
                                  : t.onPen > 0 && t.onPen < t.version ? qsTr("%1 (on the pen: %2)").arg(t.version).arg(t.onPen)
                                  : String(t.version)
                    const facts = [[qsTr("Number"), t.number], [qsTr("Publisher"), t.publisher], [qsTr("Author"), t.author],
                                   [qsTr("Type"), t.kind], [qsTr("ISBN"), t.isbn], [qsTr("Version"), version],
                                   [qsTr("Size"), t.sizeText]]
                    // Label by label, value by value, as the grid takes them
                    return facts.filter(f => f[1] !== "").reduce((all, f) => all.concat([{ name: true, text: f[0] },
                                                                                         { name: false, text: f[1] }]), [])
                }
                delegate: Label {
                    required property var modelData
                    Layout.fillWidth: !modelData.name
                    Layout.alignment: Qt.AlignTop
                    text: modelData.text
                    color: modelData.name ? Theme.textMuted : Theme.s.text_default
                    wrapMode: modelData.name ? Text.NoWrap : Text.Wrap
                }
            }
        }
        Label {
            Layout.fillWidth: true
            visible: panel.rows.selected.length > 1
            text: qsTr("%1 titles chosen").arg(panel.rows.selected.length)
            font.weight: Styles.Primitives.fontWeight.semiBold
        }
        Hint {
            Layout.fillWidth: true
            visible: panel.rows.selected.length === 0
            text: panel.emptyText
        }
        Item { Layout.fillHeight: true }
        ColumnLayout {
            id: actionColumn
            Layout.fillWidth: true
            spacing: Styles.Primitives.spacing.sp100
        }
    }
}
