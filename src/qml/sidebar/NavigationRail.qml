pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import QtQuick.Layouts
import Zalos

Rectangle {
    id: root

    signal shortcutsRequested()
    signal logoutRequested()
    color: ThemeManager.railBackgroundColor

    readonly property string currentTab: ZaloClient.currentNavigationTab
    readonly property bool compact: width < Theme.railWidth
    readonly property int buttonSize: compact ? Theme.dp(40) : Theme.dp(48)
    readonly property int iconSize: compact ? 22 : 24
    readonly property bool foldersShown: ZaloClient.showLabelFolders && ZaloClient.labelRows.count > 0
    readonly property string folderStyle: ZaloClient.labelFolderStyle
    readonly property string folderBadge: ZaloClient.labelFolderBadge
    readonly property bool folderShowCount: ZaloClient.labelFolderShowCount

    component RailButton: Rectangle {
        id: btn
        property string icon: ""
        property string tip: ""
        property bool active: false
        property int badge: 0
        readonly property bool hovered: btnMouse.containsMouse
        signal clicked()

        Layout.alignment: Qt.AlignHCenter
        Layout.preferredWidth: root.compact ? Theme.dp(40) : Theme.dp(44)
        Layout.preferredHeight: root.compact ? Theme.dp(40) : Theme.dp(44)
        radius: width / 2
        color: "transparent"
        Accessible.role: Accessible.PageTab
        Accessible.name: btn.tip
        Accessible.checkable: true
        Accessible.checked: btn.active
        Accessible.focusable: true
        Accessible.onPressAction: btn.clicked()
        scale: btnMouse.pressed ? 0.93 : (btnMouse.containsMouse ? 1.05 : 1.0)
        Behavior on scale { NumberAnimation { duration: 120; easing.type: Easing.OutQuad } }

        Rectangle {
            anchors.fill: parent
            radius: btn.radius
            color: ThemeManager.railSurfaceTint
            opacity: btnMouse.containsMouse && !btn.active ? 1 : 0
            visible: opacity > 0
            Behavior on opacity { NumberAnimation { duration: 140 } }
        }
        Rectangle {
            anchors.fill: parent
            radius: btn.radius
            color: ThemeManager.isDarkMode ? Qt.alpha(Theme.zaloBlue, 0.26) : "#F2FFFFFF"
            opacity: btn.active ? 1 : 0
            visible: opacity > 0
            Behavior on opacity { NumberAnimation { duration: 140 } }
        }

        ZIcon {
            anchors.centerIn: parent
            name: btn.icon
            size: root.iconSize
            color: btn.active ? (ThemeManager.isDarkMode ? ThemeManager.railForegroundColor : Theme.zaloBlue) : ThemeManager.railForegroundColor
            opacity: ThemeManager.isDarkMode && !btn.active && !btnMouse.containsMouse ? 0.75 : 1.0
        }

        Rectangle {
            visible: btn.badge > 0
            scale: btn.badge > 0 ? 1.0 : 0.0
            Behavior on scale { NumberAnimation { duration: 180; easing.type: Easing.OutBack } }
            anchors.top: parent.top
            anchors.right: parent.right
            anchors.topMargin: 2
            anchors.rightMargin: 2
            height: Theme.dp(20)
            width: Math.max(Theme.dp(20), badgeText.implicitWidth + Theme.dp(10))
            radius: Theme.dp(10)
            color: Theme.badgeRed
            border.color: root.color
            border.width: 1.5

            Text {
                textFormat: Text.PlainText
                id: badgeText
                anchors.centerIn: parent
                text: btn.badge > 99 ? "99+" : btn.badge
                color: "#FFFFFF"
                font.family: Theme.fontFamily
                font.pixelSize: Theme.fontSmall
                font.weight: Font.DemiBold
            }
        }

        MouseArea {
            id: btnMouse
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: btn.clicked()
        }

        ZTip {
            shown: btnMouse.containsMouse && btn.tip.length > 0
            openDelay: 400
            text: btn.tip
        }
    }

    component LabelFolder: Item {
        id: folder
        objectName: "labelFolderItem"
        required property LabelView row
        property bool active: false
        signal clicked()

        Layout.alignment: Qt.AlignHCenter
        Layout.preferredWidth: root.compact ? Theme.dp(40) : Theme.dp(44)
        Layout.preferredHeight: root.compact ? Theme.dp(40) : Theme.dp(44)

        Rectangle {
            visible: root.folderStyle === "squircle" && (folder.active || folderMouse.containsMouse)
            anchors.left: parent.left
            anchors.leftMargin: root.compact ? -Theme.dp(4) : -Theme.dp(8)
            anchors.verticalCenter: parent.verticalCenter
            width: Theme.dp(3)
            height: folder.active ? Theme.dp(20) : Theme.dp(10)
            radius: width / 2
            color: ThemeManager.railForegroundColor
            Behavior on height { NumberAnimation { duration: 120; easing.type: Easing.OutQuad } }
        }

        Rectangle {
            id: folderDisc
            anchors.centerIn: parent
            width: root.compact ? Theme.dp(40) : Theme.dp(44)
            height: width
            radius: root.folderStyle === "squircle" ? Theme.dp(12) : width / 2
            color: {
                if (root.folderStyle === "outline")
                    return folder.active ? ThemeManager.railSurfaceActiveTint : (folderMouse.containsMouse ? ThemeManager.railSurfaceTint : ThemeManager.railHoverClearColor);
                if (root.folderStyle === "glass")
                    return folder.active ? ThemeManager.railSurfaceActiveTint : (folderMouse.containsMouse ? ThemeManager.railSurfaceTint : ThemeManager.railHoverClearColor);
                if (root.folderStyle === "squircle") {
                    if (folder.active) return ThemeManager.isDarkMode ? folder.row.dotOnDark : folder.row.dotColor;
                    return folderMouse.containsMouse ? ThemeManager.railSurfaceActiveTint : ThemeManager.railSurfaceTint;
                }
                return ThemeManager.isDarkMode
                       ? (folder.active ? folder.row.dotFillStrong
                          : (folderMouse.containsMouse ? folder.row.dotFillSoft : folder.row.dotFillClear))
                       : (folderMouse.containsMouse ? folder.row.dotLighter : folder.row.dotColor);
            }
            border.color: {
                if (root.folderStyle === "outline")
                    return ThemeManager.railIsLight ? folder.row.dotColor : (ThemeManager.isDarkMode ? folder.row.dotOnDark : folder.row.dotOnRail);
                if (root.folderStyle === "glass")
                    return folder.active ? ThemeManager.railForegroundColor : ThemeManager.railSurfaceTint;
                return folder.active ? ThemeManager.railForegroundColor : (!ThemeManager.railIsLight ? "#59FFFFFF" : "#33000000");
            }
            border.width: {
                if (root.folderStyle === "outline") return folder.active ? Theme.dp(3) : Theme.dp(2);
                if (root.folderStyle === "glass") return folder.active ? 2 : 1;
                return folder.active ? 2 : (root.folderStyle === "classic" && !ThemeManager.isDarkMode ? 1 : 0);
            }
            Behavior on color { ColorAnimation { duration: 140 } }

            readonly property color fgColor: {
                if (root.folderStyle === "classic")
                    return ThemeManager.isDarkMode ? folder.row.dotOnDark : (folder.row.lightDot ? "#1F2937" : "#FFFFFF");
                if (root.folderStyle === "squircle")
                    return folder.active ? (folder.row.lightDot ? "#1F2937" : "#FFFFFF") : ThemeManager.railForegroundColor;
                if (root.folderStyle === "outline")
                    return ThemeManager.railIsLight ? folder.row.dotColor : (ThemeManager.isDarkMode ? folder.row.dotOnDark : ThemeManager.railForegroundColor);
                return ThemeManager.railForegroundColor;
            }

            Text {
                visible: root.folderBadge === "initials"
                anchors.centerIn: parent
                width: folderDisc.width - 6
                horizontalAlignment: Text.AlignHCenter
                elide: Text.ElideRight
                text: folder.row.initials
                textFormat: Text.PlainText
                color: folderDisc.fgColor
                font.family: Theme.fontFamily
                font.pixelSize: Math.max(11, Math.floor(folderDisc.width * 0.34))
                font.weight: Font.Medium
            }

            ZIcon {
                visible: root.folderBadge !== "initials"
                anchors.centerIn: parent
                name: root.folderBadge === "folder" ? "folder" : "label"
                size: root.compact ? 18 : 20
                color: folderDisc.fgColor
            }
        }

        Rectangle {
            visible: root.folderStyle === "glass"
            anchors.right: folderDisc.right
            anchors.bottom: folderDisc.bottom
            width: Theme.dp(11)
            height: Theme.dp(11)
            radius: width / 2
            color: ThemeManager.isDarkMode ? folder.row.dotOnDark : folder.row.dotColor
            border.width: 1.5
            border.color: ThemeManager.railBackgroundColor
        }

        Rectangle {
            visible: root.folderShowCount && folder.row.count > 0
            anchors.top: folderDisc.top
            anchors.right: folderDisc.right
            anchors.topMargin: -Theme.dp(2)
            anchors.rightMargin: -Theme.dp(2)
            height: Theme.dp(16)
            width: Math.max(Theme.dp(16), folderCountText.implicitWidth + Theme.dp(8))
            radius: Theme.dp(8)
            color: ThemeManager.surfaceColor
            border.color: ThemeManager.railBackgroundColor
            border.width: 1

            Text {
                id: folderCountText
                anchors.centerIn: parent
                textFormat: Text.PlainText
                text: folder.row.count > 99 ? "99+" : "" + folder.row.count
                color: ThemeManager.textColor
                font.family: Theme.fontFamily
                font.pixelSize: Theme.fontMicro
                font.weight: Font.DemiBold
            }
        }

        MouseArea {
            id: folderMouse
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: folder.clicked()
        }

        ZTip {
            shown: folderMouse.containsMouse
            openDelay: 400
            text: folder.row.count > 0 ? folder.row.text + " (" + folder.row.count + ")" : folder.row.text
        }
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.topMargin: Theme.dp(20)
        anchors.bottomMargin: Theme.dp(12)
        spacing: Theme.dp(4)

        Item {
            Layout.alignment: Qt.AlignHCenter
            Layout.preferredWidth: root.buttonSize
            Layout.preferredHeight: root.buttonSize
            Layout.bottomMargin: Theme.dp(16)

            ZAvatar {
                anchors.centerIn: parent
                size: root.compact ? 36 : 44
                avatarUrl: ZaloClient.currentUserAvatar
                name: ZaloClient.currentUserName
                isOnline: ZaloClient.isConnected && ZaloClient.showOnlineStatus
                showStatusDot: true
            }

            MouseArea {
                id: avatarMouse
                anchors.fill: parent
                cursorShape: Qt.PointingHandCursor
                hoverEnabled: true
                onClicked: {
                    if (mainWindow.isMobile) {
                        // Touch: hover never sticks, so a tap must toggle the
                        // menu; the hover-driven open/close below would open it
                        // and immediately schedule its close.
                        if (accountMenu.opened) accountMenu.close();
                        else accountMenu.open();
                    } else if (!accountMenu.opened) {
                        accountMenu.open();
                    }
                }
                onContainsMouseChanged: {
                    if (mainWindow.isMobile) return;
                    if (containsMouse) {
                        if (!accountMenu.opened) accountMenu.open();
                    } else {
                        accountMenu.scheduleClose();
                    }
                }
            }
            ZTip {
                shown: avatarMouse.containsMouse && !accountMenu.opened && ZaloClient.currentUserName.length > 0
                openDelay: 400
                text: ZaloClient.currentUserName
            }
        }

        RailButton {
            icon: "chat"
            tip: I18n.t("Tin nhắn", "Messages")
            active: root.currentTab === "messages" && (!root.foldersShown || ZaloClient.conversationModel.labelFilter === 0)
                    && !(ZaloClient.currentConversationId !== "" && ZaloClient.currentConversationId === ZaloClient.myCloudId)
            badge: ZaloClient.conversationModel.totalUnreadCount
            onClicked: {
                ZaloClient.openMessagesTab();
                if (root.foldersShown) ZaloClient.conversationModel.setLabelFilter(0);
            }
        }

        RailButton {
            icon: "my_docs"
            tip: I18n.t("Tài liệu của tôi", "My Documents")
            active: root.currentTab === "cloud" || (root.currentTab === "messages" && ZaloClient.currentConversationId !== "" && ZaloClient.currentConversationId === ZaloClient.myCloudId)
            onClicked: {
                ZaloClient.openMyCloud();
            }
        }

        RailButton {
            objectName: "contactsRailButton"
            icon: "contacts"
            tip: I18n.t("Danh bạ", "Contacts")
            active: root.currentTab === "contacts"
            badge: ZaloClient.unreadFriendRequestCount
            onClicked: {
                ZaloClient.setCurrentNavigationTab("contacts");
                if (ZaloClient.contactModel.activeCategory.length === 0) {
                    ZaloClient.contactModel.setCategoryFilter("friends");
                }
            }
        }

        RailButton {
            id: snipButton
            icon: "screenshot"
            tip: I18n.t("Chụp màn hình", "Capture screenshot") + (ZaloClient.screenshotShortcut.count > 0 ? " (" + ZaloClient.screenshotShortcut.primary + ")" : "")
            active: snipMenu.opened
            onHoveredChanged: {
                // Touch: a press reports "hovered" and the release clears it, so hover
                // would open the menu and immediately schedule its close.
                if (mainWindow.isMobile) return;
                if (hovered) {
                    if (!snipMenu.opened) snipMenu.open();
                } else {
                    snipMenu.scheduleClose();
                }
            }
            onClicked: {
                if (mainWindow.isMobile) {
                    if (snipMenu.opened) snipMenu.close();
                    else snipMenu.open();
                } else if (!snipMenu.opened) {
                    snipMenu.open();
                }
            }
        }

        ZMenuDivider { visible: root.foldersShown; Layout.leftMargin: Theme.dp(10); Layout.rightMargin: Theme.dp(10); Layout.topMargin: Theme.dp(4); Layout.bottomMargin: Theme.dp(4) }

        Flickable {
            id: folderFlick
            visible: root.foldersShown
            Layout.fillWidth: true
            Layout.fillHeight: true
            contentWidth: width
            contentHeight: folderColumn.implicitHeight + 8
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            flickDeceleration: 6000
            maximumFlickVelocity: 2500
            T.ScrollBar.vertical: ZScrollBar {
                id: folderScroll
                policy: T.ScrollBar.AsNeeded
            }

            ColumnLayout {
                id: folderColumn
                y: 4
                width: parent.width
                spacing: 4
                Repeater {
                    model: ZaloClient.labelRows.rows
                    LabelFolder {
                        required property LabelView modelData
                        row: modelData
                        active: ZaloClient.currentNavigationTab === "messages" && ZaloClient.conversationModel.labelFilter === modelData.id
                        onClicked: {
                            ZaloClient.setCurrentNavigationTab("messages");
                            ZaloClient.conversationModel.setLabelFilter(modelData.id);
                        }
                    }
                }
            }
        }

        Item { visible: !root.foldersShown; Layout.fillHeight: true }

        RailButton {
            visible: ZaloClient.showKikiButton
            icon: "kiki"
            tip: I18n.t("Trợ lý Kiki", "Kiki Assistant")
            active: root.currentTab === "kiki"
            badge: 0
            onClicked: {
                ZaloClient.setCurrentNavigationTab("kiki");
            }
        }

        RailButton {
            id: bizButton
            visible: ZaloClient.showBusinessButton
            icon: "biz_tools"
            tip: I18n.t("Công cụ zBusiness", "zBusiness Tools")
            active: bizMenu.opened
            onHoveredChanged: {
                if (mainWindow.isMobile) return;
                if (hovered) {
                    if (!bizMenu.opened) bizMenu.open();
                } else {
                    bizMenu.scheduleClose();
                }
            }
            onClicked: {
                if (mainWindow.isMobile) {
                    if (bizMenu.opened) bizMenu.close();
                    else bizMenu.open();
                } else if (!bizMenu.opened) {
                    bizMenu.open();
                }
            }
        }
    }

    ZPopupMenu {
        id: accountMenu
        objectName: "accountMenu"
        x: root.width + Theme.dp(6)
        y: Theme.dp(12)

        Timer {
            id: accountLeaveTimer
            interval: 220
            onTriggered: if (!mainWindow.isMobile && !avatarMouse.containsMouse && !accountMenuHover.hovered) accountMenu.close()
        }
        function scheduleClose(): void {
            accountLeaveTimer.restart();
        }

        contentItem: ColumnLayout {
            spacing: Theme.dp(2)
            HoverHandler {
                id: accountMenuHover
                onHoveredChanged: if (!mainWindow.isMobile && !hovered) accountLeaveTimer.restart()
            }

                Rectangle {
                    id: accountHeader
                    objectName: "accountMenuHeader"
                    Layout.fillWidth: true
                    Layout.preferredHeight: Theme.dp(60)
                    implicitWidth: Math.ceil(accountHeaderRow.implicitWidth) + Theme.dp(20)
                    radius: Theme.radiusSmall
                    color: accountHeaderMouse.containsMouse ? ThemeManager.hoverColor : ThemeManager.hoverClearColor
                    Accessible.role: Accessible.Button
                    Accessible.name: I18n.t("Hồ sơ của bạn", "Profile")
                    Accessible.onPressAction: { accountMenu.close(); ZaloClient.openUserProfile(); }

                    RowLayout {
                        id: accountHeaderRow
                        anchors.fill: parent
                        anchors.leftMargin: Theme.dp(10)
                        anchors.rightMargin: Theme.dp(10)
                        spacing: Theme.dp(10)

                        ZAvatar {
                            size: 40
                            avatarUrl: ZaloClient.currentUserAvatar
                            name: ZaloClient.currentUserName
                            isOnline: ZaloClient.isConnected
                            showStatusDot: true
                        }

                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 2

                            Text {
                                textFormat: Text.PlainText
                                Layout.fillWidth: true
                                text: ZaloClient.currentUserName.length > 0 ? ZaloClient.currentUserName
                                                                            : I18n.t("Tài khoản Zalo", "Zalo account")
                                elide: Text.ElideRight
                                font.family: Theme.fontFamily
                                font.pixelSize: Theme.fontSubtitle
                                font.weight: Font.DemiBold
                                color: ThemeManager.textColor
                            }
                            Text {
                                textFormat: Text.PlainText
                                Layout.fillWidth: true
                                text: ZaloClient.currentUserPhone.length > 0 ? ZaloClient.currentUserPhone
                                                                             : I18n.t("Xem hồ sơ", "View profile")
                                elide: Text.ElideRight
                                font.family: Theme.fontFamily
                                font.pixelSize: Theme.fontSmall
                                color: ThemeManager.secondaryTextColor
                            }
                        }
                    }

                    MouseArea {
                        id: accountHeaderMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: { accountMenu.close(); ZaloClient.openUserProfile(); }
                    }
                }

                ZMenuDivider {}

                ZMenuRow {
                    icon: "user"
                    label: I18n.t("Hồ sơ của bạn", "Profile")
                    onTriggered: { accountMenu.close(); ZaloClient.openUserProfile(); }
                }
                ZMenuRow {
                    icon: "settings"
                    label: I18n.t("Cài đặt", "Settings")
                    onTriggered: { accountMenu.close(); ZaloClient.openSettings("general"); }
                }
                ZMenuRow {
                    icon: "help"
                    label: I18n.t("Hỗ trợ", "Help")
                    onTriggered: { accountMenu.close(); ZaloClient.openExternalUrl("https://help.zalo.me/"); }
                }
                ZMenuRow {
                    objectName: "accountMenuShortcuts"
                    icon: "keyboard"
                    label: I18n.t("Phím tắt", "Keyboard shortcuts")
                    onTriggered: { accountMenu.close(); root.shortcutsRequested(); }
                }

                ZMenuDivider {}

                ZMenuRow {
                    objectName: "accountMenuLogout"
                    icon: "logout"
                    label: I18n.t("Đăng xuất", "Log out")
                    danger: true
                    onTriggered: { accountMenu.close(); root.logoutRequested(); }
                }
        }
    }

    ZPopupMenu {
        id: snipMenu
        objectName: "snipMenu"
        x: root.width + Theme.dp(6)
        y: Math.min(root.height - height - Theme.dp(12), Math.max(Theme.dp(12), snipButton.y))

        Timer {
            id: snipLeaveTimer
            interval: 220
            onTriggered: if (!mainWindow.isMobile && !snipButton.hovered && !snipMenuHover.hovered) snipMenu.close()
        }
        function scheduleClose(): void {
            snipLeaveTimer.restart();
        }

        contentItem: ColumnLayout {
            spacing: Theme.dp(2)
            HoverHandler {
                id: snipMenuHover
                onHoveredChanged: if (!mainWindow.isMobile && !hovered) snipLeaveTimer.restart()
            }

                ZMenuHeader {
                    text: I18n.t("Chụp màn hình", "Capture Screenshot")
                }

                ZMenuDivider {}

                ZMenuRow {
                    icon: "screenshot"
                    label: I18n.t("Chụp cửa sổ Zalos", "Capture Zalos window")
                    shortcut: ZaloClient.shortcuts.primaryText("app.screenshotWindow")
                    onTriggered: {
                        snipMenu.close();
                        ZaloClient.screenshot.captureZalosWindow(0);
                    }
                }

                ZMenuRow {
                    icon: "chat"
                    enabled: ZaloClient.currentNavigationTab === "messages" && ZaloClient.currentConversationId.length > 0
                    label: I18n.t("Chụp khung trò chuyện", "Capture chat area")
                    onTriggered: {
                        snipMenu.close();
                        ZaloClient.screenshot.captureChatArea(0);
                    }
                }

                ZMenuDivider {}

                ZMenuRow {
                    icon: "crop"
                    label: I18n.t("Chụp vùng màn hình (kèm Zalos)", "Capture region (with Zalos)")
                    onTriggered: {
                        snipMenu.close();
                        ZaloClient.screenshot.captureRegion(false, 0);
                    }
                }

                ZMenuRow {
                    icon: "crop"
                    label: I18n.t("Chụp vùng màn hình (ẩn Zalos)", "Capture region (hide Zalos)")
                    onTriggered: {
                        snipMenu.close();
                        ZaloClient.screenshot.captureRegion(true, 0);
                    }
                }
        }
    }

    ZPopupMenu {
        id: bizMenu
        objectName: "bizMenu"
        x: root.width + Theme.dp(6)
        y: Math.min(root.height - height - Theme.dp(12), Math.max(Theme.dp(12), bizButton.y - height / 2))

        Timer {
            id: bizLeaveTimer
            interval: 220
            onTriggered: if (!mainWindow.isMobile && !bizButton.hovered && !bizMenuHover.hovered) bizMenu.close()
        }
        function scheduleClose(): void {
            bizLeaveTimer.restart();
        }

        contentItem: ColumnLayout {
            spacing: Theme.dp(2)
            HoverHandler {
                id: bizMenuHover
                onHoveredChanged: if (!mainWindow.isMobile && !hovered) bizLeaveTimer.restart()
            }

                ZMenuHeader {
                    text: I18n.t("Công cụ zBusiness", "zBusiness Tools")
                }

                ZMenuDivider {}

                ZMenuRow {
                    icon: "biz_tools"
                    label: I18n.t("Hồ sơ & Công cụ kinh doanh", "Business Profile & Tools")
                    onTriggered: {
                        bizMenu.close();
                        ZaloClient.business.open();
                    }
                }

                ZMenuRow {
                    icon: "catalog"
                    label: I18n.t("Danh mục sản phẩm", "Product Catalog")
                    onTriggered: {
                        bizMenu.close();
                        ZaloClient.business.openCatalog();
                    }
                }

                ZMenuRow {
                    icon: "autoreply"
                    label: I18n.t("Trả lời tự động", "Auto reply")
                    onTriggered: {
                        bizMenu.close();
                        ZaloClient.business.openAutoReply();
                    }
                }

                ZMenuRow {
                    icon: "briefcase"
                    label: I18n.t("Quản lý gói zBusiness", "Manage zBusiness Package")
                    onTriggered: {
                        bizMenu.close();
                        ZaloClient.business.openPackage();
                    }
                }
        }
    }
}
