pragma ComponentBehavior: Bound
import QtQuick
import Zalos

TapHandler {
    id: tap
    required property Item field
    property bool formattingEnabled: false
    signal formatStyleRequested(string style)
    signal formatListRequested(string listStyle)
    signal clearFormattingRequested()
    readonly property LazyPopup menu: LazyPopup {
        destroyOnClose: true
        ZEditMenu {
            objectName: "editMenu"
            target: tap.field
            formattingEnabled: tap.formattingEnabled
            onFormatStyleRequested: function(style: string): void { tap.formatStyleRequested(style); }
            onFormatListRequested: function(listStyle: string): void { tap.formatListRequested(listStyle); }
            onClearFormattingRequested: tap.clearFormattingRequested()
        }
    }
    acceptedButtons: Qt.RightButton
    // Touch: Android shows the native text-selection toolbar; the desktop
    // right-click edit menu must not open there.
    enabled: !mainWindow.isMobile
    onTapped: function(point: QEventPoint): void {
        const x = point.position.x;
        const y = point.position.y;
        const popup = tap.menu.ensure() as ZEditMenu;
        popup.openAt(Qt.point(x, y));
    }
}
