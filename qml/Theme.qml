pragma Singleton

import QtCore
import QtQuick
import IgittStyle as Styles

// What the window's own elements share beyond the style: the font, and the
// insets of list rows (as in the Trainingsplaner). Colors are the theme's
// roles.
QtObject {
    id: theme

    readonly property Styles.Semantics s: Styles.TokenInterface.semantics
    readonly property color textMuted: s.text_muted
    readonly property int radius: Styles.Primitives.radius.r4
    readonly property int small: Styles.Primitives.fontSize.small

    readonly property Settings prefs: Settings {
        category: "appearance"
        property string uiFamily: "Inter"
        property int uiSize: 10
    }
    readonly property font uiFont: Qt.font({ family: prefs.uiFamily, pointSize: prefs.uiSize })

    // The gap between panels and to the window's edge
    readonly property int gap: Styles.Primitives.spacing.sp100
    // The chosen row keeps the same gap to the list's border on every side:
    // inset across, inset down plus the list's own margin
    readonly property int rowInsetX: 4
    readonly property int rowInsetY: 1
    readonly property int listMargin: rowInsetX - rowInsetY
}
