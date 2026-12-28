import QtQuick

QtObject {
    property var themeManager: null
    property var appConfig: null
    property var appController: null

    function tok(key, fallback) {
        if (themeManager && themeManager.tokens && themeManager.tokens[key] !== undefined) {
            return themeManager.tokens[key];
        }
        return fallback;
    }

    readonly property real uiScale: appConfig ? appConfig.uiScale : 1.0
    function sp(px) { return Math.max(1, Math.round(px * uiScale)); }

    readonly property bool dynamicHeroColorEnabled: Boolean(appConfig ? appConfig.dynamicBannerColors : true)
    readonly property bool usingHeroAccent: dynamicHeroColorEnabled && Boolean(appController && appController.hasHeroBannerAccent)
    readonly property color defaultSelectorBorder: tok("cardSelectedBorder", tok("accent", "#FFFFFF"))
    readonly property color targetSelectionRing: (usingHeroAccent && appController)
                                               ? appController.heroBannerAccent
                                               : defaultSelectorBorder
    property color selectionRing: targetSelectionRing
    Behavior on selectionRing {
        ColorAnimation {
            duration: 420
            easing.type: Easing.OutCubic
        }
    }

    readonly property int animFast: 150
    readonly property int animMedium: 220
    readonly property int animSlide: 260
    readonly property var curveEnter: [0.16, 1.0, 0.3, 1.0, 1, 1]
    readonly property var curveStandard: [0.25, 0.1, 0.25, 1.0, 1, 1]
    readonly property var curveMicro: [0.2, 0.8, 0.2, 1.0, 1, 1]

    readonly property color bgCanvas: tok("bgCanvas", "#000000")
    readonly property color surfaceDialog: tok("surfaceDialog", "#141416")
    readonly property color surfaceMenu: tok("surfaceMenu", "#171719")
    readonly property color surfaceElevated: tok("surfaceElevated", "#202023")
    readonly property color surfaceActiveRow: tok("surfaceActiveRow", "#343438")
    readonly property color surfaceBorder: tok("surfaceBorder", "#3A3A40")
    readonly property color surfaceDialogBorder: tok("surfaceDialogBorder", "#363639")
    readonly property color surfaceBorderStrong: tok("surfaceBorderStrong", "#66666E")

    readonly property color navPillBg: tok("navPillBg", "#00000000")
    readonly property color navActivePill: tok("navActivePill", "#26FFFFFF")
    readonly property color navActiveText: tok("navActiveText", "#FFFFFF")
    readonly property color navInactiveText: tok("navInactiveText", "#D4D4DC")

    readonly property color modalScrim: tok("modalScrim", "#9E000000")
    readonly property color primaryCtaBg: tok("primaryCtaBg", "#FFFFFF")
    readonly property color primaryCtaFg: tok("primaryCtaFg", "#000000")
    readonly property color accent: tok("accent", "#FFFFFF")

    readonly property color textPrimary: tok("textPrimary", "#FFFFFF")
    readonly property color textSecondary: tok("textSecondary", "#D4D4DC")
    readonly property color textMuted: tok("textMuted", "#ADADB5")
    readonly property color textMutedAlt: tok("textMutedAlt", "#BDBDC5")

    readonly property color cardBorder: tok("cardBorder", "#878787")
    readonly property color cardSelectedBorder: tok("cardSelectedBorder", "#FFFFFF")

    readonly property color osdBg: tok("osdBg", "#CC141416")
    readonly property color osdText: tok("osdText", "#FFFFFF")
    readonly property color osdAccent: tok("osdAccent", "#FFFFFF")

    readonly property color dangerBg: tok("dangerBg", "#2E1518")
    readonly property color dangerBorder: tok("dangerBorder", "#7F2D35")
    readonly property color warningBg: tok("warningBg", "#2C2210")
    readonly property color warningBorder: tok("warningBorder", "#8B6926")

    readonly property string fontFamilyBody: String(tok("fontFamilyBody", "Manrope"))
    readonly property string fontFamilyHeading: String(tok("fontFamilyHeading", Qt.platform.os === "osx" ? "SF Compact Rounded" : "Manrope"))

    readonly property int radiusPoster: Number(tok("radiusPoster", 18))
    readonly property int radiusCard: Number(tok("radiusCard", 20))
    readonly property int radiusDialog: Number(tok("radiusDialog", 20))
    readonly property int radiusOption: Number(tok("radiusOption", 12))
    readonly property int radiusDropdown: Number(tok("radiusDropdown", 10))
    readonly property int radiusPill: Number(tok("radiusPill", 20))
}
