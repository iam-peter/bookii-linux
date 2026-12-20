import QtQuick
import QtQuick.Controls
import Bookii
import IgittStyle as Styles

// A tool button with a Lucide icon, tinted like its text, and a tooltip.
ToolButton {
    id: button

    property string iconName
    property string toolTip
    property bool quiet: false // no tooltip now: something is open over it

    styles: [Styles.ButtonStyle.medium]
    icon.source: iconName !== "" ? Icons.source(iconName) : ""
    display: text === "" ? AbstractButton.IconOnly : AbstractButton.TextBesideIcon

    Accessible.name: text !== "" ? text : toolTip
    ToolTip.visible: hovered && !quiet && toolTip !== ""
    ToolTip.delay: 500
    ToolTip.text: toolTip
}
