pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import QtQuick.Layouts
import QtQuick.Window
import Zalos

Rectangle {
    id: root
    readonly property bool compactWindow: (Window.window ? Window.window.width : 1000) < Theme.dp(720)
    readonly property bool shortWindow: (Window.window ? Window.window.height : 800) < Theme.dp(600)
    readonly property real menuMaxWidth: (Window.window ? Window.window.width : 1000) - Theme.dp(16)
    readonly property int rowHeight: root.shortWindow ? Theme.dp(60) : Theme.dp(72)
    readonly property bool windowShowing: UiWindow.showing
    readonly property real unboundedHeight: 1e9
    objectName: "sidebar"
    width: Theme.sidebarWidth
    color: ThemeManager.surfaceColor

    property string menuConvId: ""
    property bool menuConvPinned: false
    property bool menuConvMuted: false
    property bool menuConvUnread: false
    property bool menuConvMarked: false
    property int menuConvLabelId: 0
    property bool menuConvRevealed: false
    property string filterMode: "type"

    function placeFilterMenu(menu: ZPopupMenu, anchor: Item): void {
        const gap = Theme.menuGap;
        const origin = anchor.mapToItem(root, 0, 0);
        const h = Math.max(menu.height, menu.implicitHeight);
        const w = menu.width;
        const left = Math.max(8, Math.min(origin.x + anchor.width - w, root.width - w - Theme.menuGap));
        let top = origin.y + anchor.height + gap;
        if (top + h > root.height - 8) top = origin.y - h - gap;
        top = Math.max(8, Math.min(top, root.height - h - 8));
        menu.x = left - origin.x;
        menu.y = top - origin.y;
    }
    function refreshFilterMenu(): void {
        if (typeFilterMenu.opened) root.placeFilterMenu(typeFilterMenu, typeFilterButton);
    }
    Timer {
        id: filterMenuRefreshTimer
        interval: 0
        onTriggered: root.refreshFilterMenu()
    }
    Connections {
        target: ThemeManager
        function onUiScaleChanged(): void { filterMenuRefreshTimer.restart(); }
    }
    Connections {
        target: typeFilterButton
        function onXChanged(): void { root.refreshFilterMenu(); }
        function onYChanged(): void { root.refreshFilterMenu(); }
        function onWidthChanged(): void { root.refreshFilterMenu(); }
        function onHeightChanged(): void { root.refreshFilterMenu(); }
    }
    function openFilterMenu(mode: string): void {
        root.filterMode = mode;
        if (!typeFilterMenu.opened) {
            root.placeFilterMenu(typeFilterMenu, typeFilterButton);
            typeFilterMenu.open();
        }
    }
    function openConvMenuFor(id: string, revealed: bool, p: point): void {
        const state = (ZaloClient.menuStateOf(id) as ConversationMenuState);
        const pinned = state.pinned;
        const muted = state.muted;
        const unread = state.unread;
        const labelId = state.labelId;
        const marked = ZaloClient.isMarkedUnread(id);
        root.openConvMenu(id, pinned, muted, unread, marked, labelId, revealed, p);
    }
    function openConvMenu(id: string, pinned: bool, muted: bool, unread: bool, marked: bool, labelId: int,
                          revealed: bool, p: point): void {
        root.menuConvId = id;
        root.menuConvPinned = pinned;
        root.menuConvMuted = muted;
        root.menuConvUnread = unread;
        root.menuConvMarked = marked;
        root.menuConvLabelId = labelId;
        root.menuConvRevealed = revealed;
        root.menuRevision++;
        root.placeConvMenu(p);
        convMenu.open();
    }
    function placeConvMenu(p: point): void {
        const h = Math.max(convMenu.height, convMenu.implicitHeight);
        const w = convMenu.width;
        const rootW = root.width;
        const rootH = root.height;
        convMenu.x = Math.max(8, Math.min(p.x, rootW - w - 8));
        convMenu.y = Math.max(8, p.y + h > rootH - 8 ? p.y - h : p.y);
    }
    property int menuRevision: 0
    readonly property string trimmedSearchQuery: TextUtils.trimmed(ZaloClient.conversationModel.searchQuery)
    readonly property bool searching: root.trimmedSearchQuery.length > 0
    readonly property bool lookupEligible: root.searching && (ZaloClient.social.looksLikePhone(root.trimmedSearchQuery)
                                                              || TextUtils.startsWith(root.trimmedSearchQuery, "@"))
    property string searchTab: "chats"
    property bool searchTabPicked: false
    readonly property int searchChatCount: convList.count + ZaloClient.hiddenSearch.count
    property bool pendingFirstHit: false

    function openFirstPersonHit(): void {
        if (root.lookupEligible && root.searchTabCount(root.searchTab) === 0
            && !ZaloClient.sidebarLookupHasResult && !ZaloClient.sidebarLookupBusy) {
            ZaloClient.lookupSidebarUser(root.trimmedSearchQuery);
            return;
        }
        if (!root.searching || root.searchTab !== "people") {
            root.pendingFirstHit = false;
            return;
        }
        if (ZaloClient.openFirstPeopleHit()) {
            root.pendingFirstHit = false;
            searchInput.text = "";
        } else {
            root.pendingFirstHit = true;
        }
    }

    Connections {
        target: ZaloClient.peopleSearch
        function onCountChanged(): void {
            if (root.pendingFirstHit) root.openFirstPersonHit();
        }
    }

    function searchTabCount(tab: string): int {
        if (tab === "people") return ZaloClient.peopleSearch.count;
        if (tab === "messages") return ZaloClient.messageSearch.count;
        return root.searchChatCount;
    }
    function pickSearchTab(): void {
        if (!root.searching) {
            root.searchTab = "chats";
            root.searchTabPicked = false;
            return;
        }
        if (root.searchTabPicked || root.searchTabCount(root.searchTab) > 0) return;
        if (root.searchTabCount("chats") > 0) root.searchTab = "chats";
        else if (root.searchTabCount("people") > 0) root.searchTab = "people";
        else if (root.searchTabCount("messages") > 0) root.searchTab = "messages";
    }
    onSearchingChanged: root.pickSearchTab()
    Timer {
        id: pickSearchTabTimer
        interval: 0
        onTriggered: root.pickSearchTab()
    }
    onSearchChatCountChanged: pickSearchTabTimer.restart()
    Connections {
        target: ZaloClient.peopleSearch
        function onCountChanged(): void { pickSearchTabTimer.restart(); }
    }
    Connections {
        target: ZaloClient.messageSearch
        function onCountChanged(): void { pickSearchTabTimer.restart(); }
    }

    component ViewCategoryTab: Item {
        id: ctab
        property string categoryKey: ""
        property string title: ""
        property int fontPx: Theme.fontBody
        readonly property bool selected: ZaloClient.conversationModel.viewMode === "normal"
                                         && ZaloClient.conversationModel.activeCategory === ctab.categoryKey
        height: parent ? parent.height : 36
        width: ctabLabel.implicitWidth

        Text {
            textFormat: Text.PlainText
            id: ctabLabel
            anchors.centerIn: parent
            text: ctab.title
            font.family: Theme.fontFamily
            font.weight: ctab.selected ? Font.DemiBold : Font.Normal
            font.pixelSize: ctab.fontPx
            color: ctab.selected ? Theme.zaloBlue : ThemeManager.secondaryTextColor
        }

        Rectangle {
            anchors.bottom: parent.bottom
            width: parent.width
            height: 2
            color: ctab.selected ? Theme.zaloBlue : "transparent"
        }

        MouseArea {
            anchors.fill: parent
            cursorShape: Qt.PointingHandCursor
            onClicked: {
                ZaloClient.conversationModel.setViewMode("normal");
                ZaloClient.conversationModel.setCategoryFilter(ctab.categoryKey);
            }
        }
    }

    component SearchTab: Rectangle {
        id: stab
        property string tabKey: ""
        property string title: ""
        readonly property bool selected: root.searchTab === stab.tabKey
        readonly property int hits: root.searchTabCount(stab.tabKey)
        objectName: "searchTab_" + stab.tabKey
        anchors.verticalCenter: parent ? parent.verticalCenter : undefined
        height: Theme.dp(28)
        width: stabRow.implicitWidth + Theme.dp(18)
        radius: Theme.radiusRound
        color: stab.selected ? Theme.zaloBlueLight : (stabMouse.containsMouse ? ThemeManager.hoverColor : ThemeManager.hoverClearColor)
        border.width: stab.selected ? 1 : 0
        border.color: stab.selected ? Theme.zaloBlue : ThemeManager.borderColor

        Row {
            id: stabRow
            anchors.centerIn: parent
            spacing: Theme.dp(5)

            Text {
                textFormat: Text.PlainText
                anchors.verticalCenter: parent.verticalCenter
                text: stab.title
                font.family: Theme.fontFamily
                font.weight: stab.selected ? Font.DemiBold : Font.Normal
                font.pixelSize: Theme.fontSmall
                color: stab.selected ? Theme.zaloBlueTonalText : ThemeManager.secondaryTextColor
            }

            Rectangle {
                visible: stab.hits > 0
                anchors.verticalCenter: parent.verticalCenter
                width: Math.max(Theme.dp(18), stabHitText.implicitWidth + Theme.dp(8))
                height: Theme.dp(16)
                radius: Theme.radiusRound
                color: stab.selected ? Theme.zaloBlue : ThemeManager.controlFillColor

                Text {
                    id: stabHitText
                    textFormat: Text.PlainText
                    anchors.centerIn: parent
                    text: stab.hits > 99 ? "99+" : String(stab.hits)
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.fontMicro
                    font.weight: Font.DemiBold
                    color: stab.selected ? "#FFFFFF" : ThemeManager.secondaryTextColor
                }
            }
        }

        MouseArea {
            id: stabMouse
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: {
                root.searchTab = stab.tabKey;
                root.searchTabPicked = true;
            }
        }
    }
    component TabDivider: Rectangle {
        anchors.verticalCenter: parent.verticalCenter
        width: 1
        height: 12
        color: ThemeManager.borderColor
        opacity: 0.85
    }

    component ViewTab: Item {
        id: vtab
        property string viewKey: ""
        property string title: ""
        property int badgeCount: 0
        property int fontPx: Theme.fontBody
        readonly property bool selected: ZaloClient.conversationModel.viewMode === vtab.viewKey
        signal clicked()
        height: parent ? parent.height : 36
        width: vtabRow.implicitWidth
        Row {
            id: vtabRow
            anchors.centerIn: parent
            spacing: Theme.dp(4)
            Text {
                textFormat: Text.PlainText
                anchors.verticalCenter: parent.verticalCenter
                text: vtab.title
                font.family: Theme.fontFamily
                font.weight: vtab.selected ? Font.DemiBold : Font.Normal
                font.pixelSize: vtab.fontPx
                color: vtab.selected ? Theme.zaloBlue : ThemeManager.secondaryTextColor
            }
            Rectangle {
                visible: vtab.badgeCount > 0
                anchors.verticalCenter: parent.verticalCenter
                width: Math.max(Theme.dp(16), vtabBadgeText.implicitWidth + Theme.dp(8))
                height: Theme.dp(15)
                radius: height / 2
                color: Theme.badgeRed
                Text {
                    id: vtabBadgeText
                    textFormat: Text.PlainText
                    anchors.centerIn: parent
                    text: vtab.badgeCount > 99 ? "99+" : String(vtab.badgeCount)
                    font.family: Theme.fontFamily
                    font.weight: Font.DemiBold
                    font.pixelSize: Theme.fontMicro
                    color: Theme.textOnColor
                }
            }
        }
        Rectangle {
            anchors.bottom: parent.bottom
            width: parent.width
            height: 2
            color: vtab.selected ? Theme.zaloBlue : "transparent"
        }
        MouseArea {
            anchors.fill: parent
            cursorShape: Qt.PointingHandCursor
            onClicked: vtab.clicked()
        }
    }

    Shortcut {
        sequences: ZaloClient.chatSearchShortcut.sequences
        enabled: root.visible && (ZaloClient.isLoggedIn || ZaloClient.isOfflineMode)
        onActivated: { searchInput.forceActiveFocus(); searchInput.selectAll(); }
    }

    Rectangle {
        anchors.right: parent.right
        width: 1
        height: parent.height
        color: ThemeManager.borderColor
        z: 5
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: Theme.dp(64)
            color: "transparent"

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: Theme.dp(16)
                anchors.rightMargin: Theme.dp(12)
                spacing: Theme.dp(4)

                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: Theme.dp(32)
                    radius: Theme.dp(8)
                    color: searchInput.activeFocus ? ThemeManager.surfaceColor : ThemeManager.inputFillColor
                    border.color: searchInput.activeFocus ? Theme.zaloBlue : "transparent"
                    border.width: 1

                    MouseArea {
                        objectName: "sidebarSearchBox"
                        anchors.fill: parent
                        cursorShape: Qt.IBeamCursor
                        acceptedButtons: Qt.LeftButton
                        onPressed: searchInput.forceActiveFocus()
                    }

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 10
                        anchors.rightMargin: 10
                        spacing: 6

                        ZIcon {
                            name: "search"
                            size: 14
                            color: ThemeManager.secondaryTextColor

                            ZIcon {
                                objectName: "hiddenUnreadDot"
                                visible: ZaloClient.hiddenChats.hiddenUnread
                                anchors.top: parent.top
                                anchors.right: parent.right
                                anchors.topMargin: -2
                                anchors.rightMargin: -3
                                name: "dot"
                                size: 7
                                color: Theme.badgeRed
                            }
                        }

                        TextInput {
                            id: searchInput
                            onTextEdited: root.pendingFirstHit = false
                            ZEditMenu {
                                id: searchInputEditMenu
                                target: searchInput
                            }
                            TapHandler {
                                acceptedButtons: Qt.RightButton

                                enabled: !mainWindow.isMobile
                                onTapped: (point) => searchInputEditMenu.openAt(point.position)
                            }
                            objectName: "sidebarSearchInput"
                            Layout.fillWidth: true
                            color: ThemeManager.textColor
                            font.family: Theme.fontFamily
                            font.pixelSize: Theme.fontSmall
                            clip: true
                            function effectiveQuery(): string {
                                if (!searchInput.preeditText || searchInput.preeditText.length === 0) return searchInput.text;
                                const pos = Math.max(0, Math.min(searchInput.cursorPosition, searchInput.text.length));
                                return TextUtils.substring(searchInput.text, 0, pos) + searchInput.preeditText + TextUtils.substring(searchInput.text, pos, searchInput.text.length);
                            }
                            function syncQuery(): void {
                                const q = searchInput.effectiveQuery();
                                ZaloClient.clearSidebarLookup();
                                if (q.length === 0) {
                                    searchDebounce.stop();
                                    ZaloClient.conversationModel.setSearchFilter("");
                                    ZaloClient.messageSearch.setQuery("");
                                    ZaloClient.peopleSearch.setQuery("");
                                    ZaloClient.hiddenSearch.setQuery("");
                                } else {
                                    searchDebounce.restart();
                                }
                            }
                            onTextChanged: syncQuery()
                            onPreeditTextChanged: syncQuery()
                            Keys.onReturnPressed: function(event) { event.accepted = true; InputMethodControl.commit(); syncQuery(); root.openFirstPersonHit(); }
                            Keys.onEnterPressed: function(event) { event.accepted = true; InputMethodControl.commit(); syncQuery(); root.openFirstPersonHit(); }
                            Timer {
                                id: searchDebounce
                                interval: 150
                                onTriggered: {
                                    const q = searchInput.effectiveQuery();
                                    ZaloClient.conversationModel.setSearchFilter(q);
                                    ZaloClient.messageSearch.setQuery(q);
                                    ZaloClient.peopleSearch.setQuery(q);
                                    ZaloClient.hiddenSearch.setQuery(q);
                                }
                            }
                            onActiveFocusChanged: if (activeFocus && ZaloClient.hiddenChats.hiddenUnread) ZaloClient.hiddenChats.dismissUnread()
                            Keys.onEscapePressed: { InputMethodControl.reset(); text = ""; focus = false; }

                            Text {
                                anchors.verticalCenter: parent.verticalCenter
                                width: parent.width
                                elide: Text.ElideRight
                                textFormat: Text.PlainText
                                text: I18n.t("Tìm kiếm", "Search")
                                color: ThemeManager.secondaryTextColor
                                font.family: Theme.fontFamily
                                font.pixelSize: Theme.fontSmall
                                visible: !searchInput.text && !searchInput.preeditText && !searchInput.activeFocus
                            }
                        }

                        ZIconButton {
                            objectName: "sidebarSearchClear"
                            Layout.preferredWidth: Theme.dp(20)
                            Layout.preferredHeight: Theme.dp(20)
                            width: Theme.dp(20)
                            height: Theme.dp(20)
                            radius: width / 2
                            visible: searchInput.text.length > 0 || searchInput.preeditText.length > 0
                            iconName: "close"
                            iconSize: 12
                            iconColor: ThemeManager.secondaryTextColor
                            tooltip: I18n.t("Xóa tìm kiếm", "Clear search")
                            onClicked: {
                                InputMethodControl.reset();
                                searchInput.text = "";
                                searchInput.focus = false;
                            }
                        }
                    }
                }

                Rectangle {
                    Layout.preferredWidth: Theme.dp(32)
                    Layout.preferredHeight: Theme.dp(32)
                    radius: width / 2
                    color: addFriendMouse.containsMouse ? (ThemeManager.hoverColor) : ThemeManager.hoverClearColor
                    Behavior on color { ColorAnimation { duration: 140 } }
                    scale: addFriendMouse.pressed ? 0.92 : (addFriendMouse.containsMouse ? 1.08 : 1.0)
                    Behavior on scale { NumberAnimation { duration: 120; easing.type: Easing.OutQuad } }

                    ZIcon {
                        anchors.centerIn: parent
                        name: "user_add"
                        size: 18
                        color: ThemeManager.textColor
                    }

                    MouseArea {
                        id: addFriendMouse
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        hoverEnabled: true
                        onClicked: ZaloClient.ui.openAddFriend()
                        ZTip {
                            shown: addFriendMouse.containsMouse
                            text: I18n.t("Thêm bạn", "Add friend")
                        }
                    }
                }

                Rectangle {
                    Layout.preferredWidth: Theme.dp(32)
                    Layout.preferredHeight: Theme.dp(32)
                    radius: width / 2
                    color: addGroupMouse.containsMouse ? (ThemeManager.hoverColor) : ThemeManager.hoverClearColor
                    Behavior on color { ColorAnimation { duration: 140 } }
                    scale: addGroupMouse.pressed ? 0.92 : (addGroupMouse.containsMouse ? 1.08 : 1.0)
                    Behavior on scale { NumberAnimation { duration: 120; easing.type: Easing.OutQuad } }

                    ZIcon {
                        anchors.centerIn: parent
                        name: "group_add"
                        size: 18
                        color: ThemeManager.textColor
                    }

                    MouseArea {
                        id: addGroupMouse
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        hoverEnabled: true
                        onClicked: groupMenu.open()
                        ZTip {
                            shown: addGroupMouse.containsMouse && !groupMenu.opened
                            text: I18n.t("Nhóm", "Groups")
                        }
                    }

                    ZPopupMenu {
                        id: groupMenu
                        y: parent.height + Theme.dp(4)
                        x: parent.width - width
                        contentItem: ColumnLayout {
                            spacing: Theme.dp(2)
                            ZMenuRow {
                                icon: "group_add"
                                label: I18n.t("Tạo nhóm", "Create group")
                                onTriggered: { groupMenu.close(); ZaloClient.ui.openCreateGroup(); }
                            }
                            ZMenuRow {
                                icon: "link"
                                label: I18n.t("Tham gia nhóm bằng link", "Join a group by link")
                                onTriggered: { groupMenu.close(); ZaloClient.groupAdmin.openJoin(""); }
                            }
                        }
                    }
                }
            }
        }

        Flickable {
            objectName: "searchTabBar"
            visible: root.searching
            Layout.fillWidth: true
            Layout.preferredHeight: 36
            Layout.leftMargin: 14
            Layout.rightMargin: 14
            clip: true
            contentWidth: searchTabRow.implicitWidth
            contentHeight: height
            flickableDirection: Flickable.HorizontalFlick
            boundsBehavior: Flickable.StopAtBounds
            interactive: contentWidth > width

            Row {
                id: searchTabRow
                height: parent.height
                spacing: Theme.dp(6)

                SearchTab {
                    tabKey: "chats"
                    title: I18n.t("Trò chuyện", "Chats")
                }

                SearchTab {
                    tabKey: "people"
                    title: I18n.t("Liên hệ & nhóm", "Contacts & groups")
                }

                SearchTab {
                    tabKey: "messages"
                    title: I18n.t("Tin nhắn", "Messages")
                }
            }
        }

        Rectangle {
            id: sidebarQuickLookupCard
            objectName: "sidebarQuickLookupCard"
            visible: root.lookupEligible
            Layout.fillWidth: true
            Layout.leftMargin: Theme.dp(12)
            Layout.rightMargin: Theme.dp(12)
            Layout.topMargin: Theme.dp(6)
            Layout.bottomMargin: Theme.dp(4)
            implicitHeight: lookupCardCol.implicitHeight + Theme.dp(20)
            radius: Theme.radiusMedium
            color: ThemeManager.cardBackgroundColor
            border.color: ZaloClient.sidebarLookupHasResult ? Theme.zaloBlue : ThemeManager.borderColor
            border.width: 1

            readonly property bool phoneQuery: ZaloClient.social.looksLikePhone(root.trimmedSearchQuery)

            ColumnLayout {
                id: lookupCardCol
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                anchors.margins: Theme.dp(10)
                spacing: Theme.dp(8)

                RowLayout {
                    visible: !ZaloClient.sidebarLookupHasResult && !ZaloClient.sidebarLookupBusy
                    Layout.fillWidth: true
                    spacing: Theme.dp(8)

                    Rectangle {
                        Layout.preferredWidth: Theme.dp(32)
                        Layout.preferredHeight: Theme.dp(32)
                        radius: Theme.radiusSmall
                        color: Theme.zaloBlueLight

                        ZIcon {
                            anchors.centerIn: parent
                            name: sidebarQuickLookupCard.phoneQuery ? "phone" : "user"
                            size: 16
                            color: Theme.zaloBlueTonalText
                        }
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: Theme.dp(1)

                        Text {
                            textFormat: Text.PlainText
                            Layout.fillWidth: true
                            elide: Text.ElideRight
                            text: sidebarQuickLookupCard.phoneQuery
                                  ? I18n.t("Tìm số điện thoại trên Zalo", "Find phone on Zalo")
                                  : I18n.t("Tìm tên người dùng trên Zalo", "Find username on Zalo")
                            font.family: Theme.fontFamily
                            font.pixelSize: Theme.fontSmall
                            font.weight: Font.DemiBold
                            color: ThemeManager.textColor
                        }

                        Text {
                            textFormat: Text.PlainText
                            Layout.fillWidth: true
                            elide: Text.ElideRight
                            text: root.trimmedSearchQuery
                            font.family: Theme.fontFamily
                            font.pixelSize: Theme.fontCaption
                            color: ThemeManager.secondaryTextColor
                        }
                    }

                    ZButton {
                        objectName: "sidebarLookupTriggerButton"
                        variant: "tonal"
                        implicitHeight: Theme.dp(28)
                        text: I18n.t("Tìm", "Find")
                        onClicked: ZaloClient.lookupSidebarUser(root.trimmedSearchQuery)
                    }
                }

                RowLayout {
                    visible: ZaloClient.sidebarLookupBusy
                    Layout.fillWidth: true
                    spacing: Theme.dp(8)

                    ZBusyIndicator {
                        Layout.preferredWidth: Theme.dp(20)
                        Layout.preferredHeight: Theme.dp(20)
                        running: ZaloClient.sidebarLookupBusy && root.windowShowing
                    }

                    Text {
                        textFormat: Text.PlainText
                        Layout.fillWidth: true
                        elide: Text.ElideRight
                        text: I18n.t("Đang tìm trên Zalo…", "Searching on Zalo…")
                        font.family: Theme.fontFamily
                        font.pixelSize: Theme.fontSmall
                        color: ThemeManager.secondaryTextColor
                    }
                }

                Text {
                    visible: ZaloClient.sidebarLookupError.length > 0 && !ZaloClient.sidebarLookupBusy
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    text: ZaloClient.sidebarLookupError
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.fontCaption
                    color: Theme.badgeRed
                }

                RowLayout {
                    visible: ZaloClient.sidebarLookupHasResult
                    Layout.fillWidth: true
                    spacing: Theme.dp(10)

                    ZAvatar {
                        size: 38
                        avatarUrl: ZaloClient.sidebarLookupUser.avatar
                        name: ZaloClient.sidebarLookupUser.name
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: Theme.dp(2)

                        Text {
                            textFormat: Text.PlainText
                            Layout.fillWidth: true
                            elide: Text.ElideRight
                            text: ZaloClient.sidebarLookupUser.name
                            font.family: Theme.fontFamily
                            font.pixelSize: Theme.fontBody
                            font.weight: Font.DemiBold
                            color: ThemeManager.textColor
                        }

                        Text {
                            textFormat: Text.PlainText
                            Layout.fillWidth: true
                            elide: Text.ElideRight
                            text: ZaloClient.sidebarLookupUser.isFriend
                                  ? I18n.t("Bạn bè", "Friend")
                                  : (ZaloClient.sidebarLookupUser.subtitle.length > 0
                                     ? ZaloClient.sidebarLookupUser.subtitle
                                     : I18n.t("Người dùng Zalo", "Zalo user"))
                            font.family: Theme.fontFamily
                            font.pixelSize: Theme.fontCaption
                            color: ThemeManager.secondaryTextColor
                        }
                    }

                    ZButton {
                        variant: "primary"
                        implicitHeight: Theme.dp(28)
                        text: I18n.t("Nhắn tin", "Chat")
                        onClicked: {
                            ZaloClient.openConversationWithContact(
                                ZaloClient.sidebarLookupUser.uid,
                                ZaloClient.sidebarLookupUser.name,
                                ZaloClient.sidebarLookupUser.avatar
                            );
                            searchInput.text = "";
                        }
                    }

                    ZIconButton {
                        iconName: "user"
                        iconSize: 16
                        tooltip: I18n.t("Xem hồ sơ", "View profile")
                        onClicked: ZaloClient.viewProfile(ZaloClient.sidebarLookupUser.uid)
                    }
                }
            }
        }

        Item {
            id: tabBar
            visible: !root.searching
            Layout.fillWidth: true
            readonly property list<string> tabTitles: [
                ZaloClient.splitPriorityInbox ? I18n.t("Ưu tiên", "Priority") : I18n.t("Tất cả", "All"),
                I18n.t("Chưa đọc", "Unread"),
                I18n.t("Khác", "Other"),
                I18n.t("Nhắn tôi", "Direct")
            ]
            Layout.preferredHeight: Theme.dp(36)

            Flickable {
                anchors.left: parent.left
                anchors.leftMargin: Theme.dp(14)
                anchors.right: labelFilterButton.left
                anchors.rightMargin: Theme.dp(6)
                anchors.top: parent.top
                height: Theme.dp(36)
                clip: true
                contentWidth: tabRow.implicitWidth
                contentHeight: height
                flickableDirection: Flickable.HorizontalFlick
                boundsBehavior: Flickable.StopAtBounds
                interactive: contentWidth > width

                Row {
                    id: tabRow
                    height: parent.height
                    spacing: Theme.dp(8)

                    ViewCategoryTab {
                        categoryKey: ""
                        title: tabBar.tabTitles[0]
                    }

                    TabDivider {}

                    ViewCategoryTab {
                        categoryKey: "unread"
                        title: tabBar.tabTitles[1]
                    }

                    TabDivider { visible: ZaloClient.splitPriorityInbox }

                    ViewTab {
                        visible: ZaloClient.splitPriorityInbox
                        viewKey: "archived"
                        title: tabBar.tabTitles[2]
                        badgeCount: ZaloClient.conversationModel.archivedUnreadCount
                        onClicked: ZaloClient.conversationModel.setViewMode("archived")
                    }

                    TabDivider {}

                    ViewTab {
                        viewKey: "direct"
                        title: tabBar.tabTitles[3]
                        onClicked: ZaloClient.conversationModel.setViewMode("direct")
                    }
                }
            }

            Rectangle {
                id: labelFilterButton
                objectName: "labelFilterButton"
                anchors.right: typeFilterButton.left
                anchors.rightMargin: Theme.dp(4)
                y: Math.round((tabBar.height - height) / 2)
                readonly property LabelView currentLabel: {
                    ZaloClient.labelRows.revision;
                    return ZaloClient.labelRows.labelById(ZaloClient.conversationModel.labelFilter);
                }
                readonly property bool hasCurrent: currentText.length > 0
                readonly property string currentText: labelFilterButton.currentLabel ? labelFilterButton.currentLabel.text : ""
                readonly property color currentColor: labelFilterButton.currentLabel ? labelFilterButton.currentLabel.dotColor : "transparent"
                readonly property bool currentHasColor: labelFilterButton.currentLabel ? labelFilterButton.currentLabel.hasColor : false
                height: Theme.dp(26)
                width: labelFilterRow.implicitWidth + Theme.dp(14)
                radius: height / 2
                color: labelFilterMouse.containsMouse || (typeFilterMenu.opened && root.filterMode === "label") ? ThemeManager.hoverColor : ThemeManager.hoverClearColor

                Row {
                    id: labelFilterRow
                    anchors.centerIn: parent
                    spacing: 4

                    ZIcon {
                        visible: labelFilterButton.hasCurrent
                        anchors.verticalCenter: parent.verticalCenter
                        name: "dot"
                        size: 7
                        color: labelFilterButton.hasCurrent ? labelFilterButton.currentColor : "transparent"
                    }

                    ZIcon {
                        anchors.verticalCenter: parent.verticalCenter
                        name: "tag"
                        size: 15
                        color: labelFilterButton.hasCurrent
                               ? (labelFilterButton.currentHasColor ? labelFilterButton.currentColor : Theme.zaloBlue)
                               : (labelFilterMouse.containsMouse ? Theme.zaloBlue : ThemeManager.secondaryTextColor)
                    }

                }

                MouseArea {
                    id: labelFilterMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: root.openFilterMenu("label")
                    Timer {
                        id: labelOpenTimer
                        interval: 180
                        onTriggered: if (labelFilterMouse.containsMouse) root.openFilterMenu("label")
                    }
                    onContainsMouseChanged: {
                        if (containsMouse) labelOpenTimer.restart();
                        else {
                            labelOpenTimer.stop();
                            typeFilterMenu.scheduleClose();
                        }
                    }
                    ZTip {
                        shown: labelFilterMouse.containsMouse
                        openDelay: 350
                        text: labelFilterButton.hasCurrent
                                  ? (I18n.t("Thẻ: ", "Label: ") + labelFilterButton.currentText)
                                  : I18n.t("Phân loại thẻ", "Filter by label")
                    }
                }
            }

            Rectangle {
                id: typeFilterButton
                objectName: "typeFilterButton"
                anchors.right: parent.right
                anchors.rightMargin: Theme.dp(10)
                y: Math.round((tabBar.height - height) / 2)
                width: typeFilterRow.implicitWidth + Theme.dp(14)
                height: Theme.dp(26)
                radius: height / 2
                readonly property string currentType: ZaloClient.conversationModel.typeFilter
                readonly property bool hasCurrent: currentType !== "all"
                color: (typeFilterMenu.opened && root.filterMode === "type") ? ThemeManager.selectedColor
                     : (hasCurrent ? Theme.zaloBlueLight
                     : (typeFilterMouse.containsMouse ? ThemeManager.hoverColor : ThemeManager.hoverClearColor))

                Row {
                    id: typeFilterRow
                    anchors.centerIn: parent
                    spacing: 4

                    ZIcon {
                        anchors.verticalCenter: parent.verticalCenter
                        name: "filter"
                        size: 17
                        color: typeFilterButton.hasCurrent || typeFilterMouse.containsMouse
                               ? Theme.zaloBlue : ThemeManager.secondaryTextColor
                    }

                }

                MouseArea {
                    id: typeFilterMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: root.openFilterMenu("type")
                    onContainsMouseChanged: {
                        if (containsMouse) root.openFilterMenu("type");
                        else typeFilterMenu.scheduleClose();
                    }
                    ZTip {
                        shown: typeFilterMouse.containsMouse
                        openDelay: 350
                        text: typeFilterButton.currentType === "group"
                                  ? I18n.t("Phân loại hội thoại: Chỉ hội thoại nhóm", "Conversation filter: Groups only")
                                  : (typeFilterButton.currentType === "direct"
                                     ? I18n.t("Phân loại hội thoại: Chỉ hội thoại cá nhân", "Conversation filter: Direct chats only")
                                     : (typeFilterButton.currentType === "friend"
                                        ? I18n.t("Phân loại hội thoại: Chỉ hội thoại bạn bè", "Conversation filter: Friends only")
                                        : (typeFilterButton.currentType === "stranger"
                                           ? I18n.t("Phân loại hội thoại: Chỉ hội thoại người lạ", "Conversation filter: Strangers only")
                                           : I18n.t("Phân loại hội thoại", "Filter conversations"))))
                    }
                }

                ZPopupMenu {
                    id: typeFilterMenu
                    objectName: "typeFilterMenu"
                    Timer {
                        id: filterLeaveTimer
                        interval: 220
                        onTriggered: if (!typeFilterMouse.containsMouse && !labelFilterMouse.containsMouse && !filterMenuHover.hovered) typeFilterMenu.close()
                    }
                    function scheduleClose(): void {
                        filterLeaveTimer.restart();
                    }
                    Connections {
                        target: root
                        function onWidthChanged(): void { if (typeFilterMenu.opened) root.placeFilterMenu(typeFilterMenu, typeFilterButton); }
                        function onHeightChanged(): void { if (typeFilterMenu.opened) root.placeFilterMenu(typeFilterMenu, typeFilterButton); }
                    }
                    width: Math.max(Theme.dp(200), Math.min(root.menuMaxWidth, Math.max(labelProbe.item ? (labelProbe.item as Item).implicitWidth : 0, typeProbe.item ? (typeProbe.item as Item).implicitWidth : 0) + leftPadding + rightPadding))
                    height: Math.min(filterLoader.implicitHeight + topPadding + bottomPadding, Math.max(Theme.dp(120), root.height - Theme.dp(32)))
                    contentItem: Flickable {
                        implicitWidth: filterLoader.implicitWidth
                        clip: true
                        contentWidth: width
                        contentHeight: filterLoader.implicitHeight
                        boundsBehavior: Flickable.StopAtBounds
                        HoverHandler {
                            id: filterMenuHover
                            onHoveredChanged: if (!hovered) filterLeaveTimer.restart()
                        }

                        Loader {
                            id: filterLoader
                            width: parent.width
                            sourceComponent: root.filterMode === "label" ? labelFilterContent : typeFilterContent
                        }
                        Loader {
                            id: labelProbe
                            visible: false
                            sourceComponent: labelFilterContent
                        }
                        Loader {
                            id: typeProbe
                            visible: false
                            sourceComponent: typeFilterContent
                        }
                    }

                    Component {
                        id: labelFilterContent
                        ColumnLayout {
                            width: parent.width
                            spacing: Theme.dp(2)
                            ZMenuRow {
                                showDot: true
                                checkable: true
                                label: I18n.t("Tất cả hội thoại", "All conversations")
                                checked: ZaloClient.conversationModel.labelFilter === 0
                                onTriggered: { ZaloClient.conversationModel.setLabelFilter(0); typeFilterMenu.close(); }
                            }
                            Repeater {
                                model: ZaloClient.labelRows.rows
                                ZMenuRow {
                                    id: labelRow
                                    required property LabelView modelData
                                    showDot: true
                                    checkable: true
                                    dotColor: labelRow.modelData.dotColor
                                    label: labelRow.modelData.text
                                    checked: ZaloClient.conversationModel.labelFilter === labelRow.modelData.id
                                    onTriggered: { ZaloClient.conversationModel.setLabelFilter(labelRow.modelData.id); typeFilterMenu.close(); }
                                }
                            }
                            ZMenuDivider {}
                            ZMenuRow {
                                icon: "edit"
                                label: I18n.t("Quản lý thẻ phân loại", "Manage labels")
                                onTriggered: { typeFilterMenu.close(); ZaloClient.labels.manageOpen = true; }
                            }
                        }
                    }

                    Component {
                        id: typeFilterContent
                        ColumnLayout {
                            width: parent.width
                            spacing: Theme.dp(2)
                            ZMenuRow {
                                showDot: true
                                checkable: true
                                label: I18n.t("Tất cả hội thoại", "All conversations")
                                checked: typeFilterButton.currentType === "all"
                                onTriggered: { ZaloClient.conversationModel.setTypeFilter("all"); typeFilterMenu.close(); }
                            }
                            ZMenuRow {
                                showDot: true
                                checkable: true
                                objectName: "typeFilterGroup"
                                label: I18n.t("Chỉ hội thoại nhóm", "Groups only")
                                checked: typeFilterButton.currentType === "group"
                                onTriggered: { ZaloClient.conversationModel.setTypeFilter("group"); typeFilterMenu.close(); }
                            }
                            ZMenuRow {
                                showDot: true
                                checkable: true
                                label: I18n.t("Chỉ hội thoại cá nhân", "Direct chats only")
                                checked: typeFilterButton.currentType === "direct"
                                onTriggered: { ZaloClient.conversationModel.setTypeFilter("direct"); typeFilterMenu.close(); }
                            }
                            ZMenuRow {
                                showDot: true
                                checkable: true
                                objectName: "typeFilterFriend"
                                label: I18n.t("Chỉ hội thoại bạn bè", "Friends only")
                                checked: typeFilterButton.currentType === "friend"
                                onTriggered: { ZaloClient.conversationModel.setTypeFilter("friend"); typeFilterMenu.close(); }
                            }
                            ZMenuRow {
                                showDot: true
                                checkable: true
                                objectName: "typeFilterStranger"
                                label: I18n.t("Chỉ hội thoại người lạ", "Strangers only")
                                checked: typeFilterButton.currentType === "stranger"
                                onTriggered: { ZaloClient.conversationModel.setTypeFilter("stranger"); typeFilterMenu.close(); }
                            }
                            ZMenuDivider {}
                            ZMenuRow {
                                objectName: "markAllReadRow"
                                enabled: ZaloClient.conversationModel.totalUnreadCount > 0
                                icon: "check"
                                label: I18n.t("Đánh dấu đã đọc", "Mark as read")
                                onTriggered: { typeFilterMenu.close(); markAllReadDialog.open(); }
                            }
                        }
                    }
                }
            }
        }


        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 1
            color: ThemeManager.borderColor
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: visible ? 28 : 0
            visible: ZaloClient.isOfflineMode || (ZaloClient.isLoggedIn && (!ZaloClient.isConnected || ZaloClient.isSyncing))
            color: ZaloClient.isConnected ? (ThemeManager.infoBackgroundColor)
                                          : (ThemeManager.warningBackgroundColor)

            Text {
                textFormat: Text.PlainText
                anchors.centerIn: parent
                width: parent.width - 24
                horizontalAlignment: Text.AlignHCenter
                elide: Text.ElideRight
                text: ZaloClient.isOfflineMode
                      ? I18n.t("Ngoại tuyến · đang xem tin đã lưu trên máy", "Offline · showing messages saved on this computer")
                      : ZaloClient.isConnected ? I18n.t("Đang đồng bộ tin nhắn...", "Syncing messages...")
                                               : I18n.t("Đang kết nối máy chủ...", "Connecting to server...")
                font.family: Theme.fontFamily
                font.pixelSize: Theme.fontCaption
                color: ZaloClient.isConnected && !ZaloClient.isOfflineMode ? Theme.zaloBlue : "#B26A00"
            }
        }

        UpdateBanner {
            Layout.fillWidth: true
            Layout.preferredHeight: implicitHeight
            visible: !root.searching && (ZaloClient.updates.updateBannerVisible || ZaloClient.updates.whatsNewVersion.length > 0)
        }

        Text {
            visible: root.searching && root.searchTab === "chats" && ZaloClient.hiddenSearch.count > 0
            Layout.fillWidth: true
            Layout.leftMargin: 16
            Layout.topMargin: 8
            Layout.bottomMargin: 4
            text: I18n.t("Trò chuyện ẩn", "Hidden conversations")
            font.family: Theme.fontFamily
            font.pixelSize: Theme.fontBody
            font.weight: Font.DemiBold
            color: ThemeManager.textColor
        }
        ListView {
            id: hiddenHitList
            objectName: "hiddenHitList"
            T.ScrollBar.vertical: ZScrollBar { policy: T.ScrollBar.AsNeeded }
            visible: root.searching && root.searchTab === "chats" && ZaloClient.hiddenSearch.count > 0
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.maximumHeight: convList.count > 0 ? Math.min(hiddenHitList.contentHeight, Theme.dp(64) * 4) : root.unboundedHeight
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            model: ZaloClient.hiddenSearch
            delegate: Rectangle {
                id: hiddenRow
                required property string convId
                required property string convName
                required property string avatar
                required property bool isGroup
                required property string text
                width: ListView.view.width
                height: Theme.dp(64)
                color: hiddenHover.hovered ? ThemeManager.hoverColor : ThemeManager.hoverClearColor
                HoverHandler { id: hiddenHover }
                TapHandler {
                    acceptedButtons: Qt.LeftButton
                    onTapped: ZaloClient.openHiddenConversation(hiddenRow.convId, "")
                }
                TapHandler {
                    acceptedButtons: Qt.RightButton

                    enabled: !mainWindow.isMobile
                    onTapped: (point) => root.openConvMenuFor(hiddenRow.convId, true,
                                                              hiddenRow.mapToItem(root, point.position.x, point.position.y))
                }
                SearchHitRow {
                    anchors.fill: parent
                    avatarSize: 40
                    avatarUrl: hiddenRow.avatar
                    title: hiddenRow.convName
                    subtitle: hiddenRow.text
                    isGroup: hiddenRow.isGroup
                }
            }
        }

        Text {
            visible: root.searching && root.searchTab === "chats" && convList.count > 0 && ZaloClient.hiddenSearch.count > 0
            Layout.fillWidth: true
            Layout.leftMargin: 16
            Layout.topMargin: 8
            Layout.bottomMargin: 4
            text: I18n.t("Trò chuyện (%1)", "Chats (%1)").arg(convList.count)
            font.family: Theme.fontFamily
            font.pixelSize: Theme.fontBody
            font.weight: Font.DemiBold
            color: ThemeManager.textColor
        }

        ListView {
            id: convList
            T.ScrollBar.vertical: ZScrollBar { policy: T.ScrollBar.AsNeeded }
            visible: convList.count > 0 && (!root.searching || root.searchTab === "chats")
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            model: ZaloClient.conversationModel
            spacing: 0
            reuseItems: true
            cacheBuffer: 300

            property bool pinnedToTop: true
            onMovementEnded: convList.pinnedToTop = convList.atYBeginning
            Timer {
                id: beginningTimer
                interval: 0
                onTriggered: convList.positionViewAtBeginning()
            }
            Connections {
                target: ZaloClient.conversationModel
                function onRowsMoved(parent: var, start: int, end: int, destination: var, row: int) {
                    if (row === 0 && convList.pinnedToTop) beginningTimer.restart();
                }
                function onRowsInserted(parent: var, first: int, last: int) {
                    if (first === 0 && convList.pinnedToTop) beginningTimer.restart();
                }
            }

            property double now: TextUtils.nowMs()
            Timer {
                interval: 60000
                running: convList.visible && root.windowShowing
                repeat: true
                onTriggered: convList.now = TextUtils.nowMs()
            }

            function relativeTime(ts: real, fallback: string): string {
                if (!ts || ts < 946684800000) return fallback || "";
                var diffMin = Math.floor((convList.now - ts) / 60000);
                if (diffMin < 1) return I18n.t("Vừa xong", "Now");
                if (diffMin < 60) return diffMin + I18n.t(" phút", " min");
                var diffHour = Math.floor(diffMin / 60);
                if (diffHour < 24) return diffHour + I18n.t(" giờ", " h");
                var diffDay = Math.floor(diffHour / 24);
                if (diffDay < 7) return diffDay + I18n.t(" ngày", " d");
                return Qt.formatDate(new Date(ts), "dd/MM");
            }

            delegate: Rectangle {
                id: itemDelegate
                required property string id
                required property string name
                required property string avatarUrl
                required property bool isOnline
                required property bool isGroup
                required property int memberCount
                required property var memberAvatars
                required property int unreadCount
                required property bool hasUnreadMention
                required property bool isPinned
                required property bool isMuted
                required property bool isHidden
                required property bool isOfficial
                required property bool isTyping
                required property string draft
                required property string lastMessage
                required property string senderPrefix
                required property string tag
                required property string tagColor
                required property double lastTs
                required property string timestamp
                required property int labelId
                property bool reusing: false

                ListView.onPooled: itemDelegate.reusing = true
                ListView.onReused: itemDelegate.reusing = false

                width: convList.width
                height: root.rowHeight
                color: "transparent"

                Item {
                    id: rowBackground
                    readonly property bool selected: ZaloClient.currentConversationId === itemDelegate.id
                    anchors.fill: parent
                    anchors.leftMargin: 6
                    anchors.rightMargin: 6
                    anchors.topMargin: 2
                    anchors.bottomMargin: 2

                    Rectangle {
                        anchors.fill: parent
                        radius: 8
                        color: ThemeManager.pinnedColor
                        opacity: itemDelegate.isPinned && !rowBackground.selected && !mouseArea.containsMouse ? 1 : 0
                        visible: opacity > 0
                        Behavior on opacity {
                            enabled: !itemDelegate.reusing
                            NumberAnimation { duration: 130 }
                        }
                    }
                    Rectangle {
                        anchors.fill: parent
                        radius: 8
                        color: ThemeManager.hoverColor
                        opacity: mouseArea.containsMouse && !rowBackground.selected ? 1 : 0
                        visible: opacity > 0
                        Behavior on opacity {
                            enabled: !itemDelegate.reusing
                            NumberAnimation { duration: 130 }
                        }
                    }
                    Rectangle {
                        anchors.fill: parent
                        radius: 8
                        color: ThemeManager.selectedColor
                        opacity: rowBackground.selected ? 1 : 0
                        visible: opacity > 0
                        Behavior on opacity {
                            enabled: !itemDelegate.reusing
                            NumberAnimation { duration: 130 }
                        }
                    }
                }

                MouseArea {
                    id: mouseArea
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    acceptedButtons: Qt.LeftButton | Qt.RightButton
                    onClicked: function(mouse) {
                        if (mouse.button === Qt.RightButton) {
                            const convId = itemDelegate.id;
                            const pinned = itemDelegate.isPinned;
                            const muted = itemDelegate.isMuted;
                            const unread = itemDelegate.unreadCount > 0;
                            const labelId = itemDelegate.labelId;
                            const pos = mouseArea.mapToItem(root, mouse.x, mouse.y);
                            const marked = ZaloClient.isMarkedUnread(convId);
                            root.openConvMenu(convId, pinned, muted, unread, marked, labelId, false, pos);
                            return;
                        }
                        if (ZaloClient.needsHiddenPin(itemDelegate.id)) ZaloClient.requestHiddenFlow("open", itemDelegate.id, false);
                        else ZaloClient.selectConversation(itemDelegate.id, itemDelegate.name, itemDelegate.avatarUrl);
                    }
                }

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 12
                    anchors.rightMargin: 12
                    spacing: 12

                    ZAvatar {
                        Layout.alignment: Qt.AlignVCenter
                        size: root.shortWindow ? 40 : 48
                        avatarUrl: (itemDelegate.avatarUrl && itemDelegate.avatarUrl.length > 0) ? itemDelegate.avatarUrl : ""
                        name: itemDelegate.name
                        isOnline: itemDelegate.isOnline
                        isGroup: itemDelegate.isGroup
                        isVerified: itemDelegate.isOfficial
                        memberCount: itemDelegate.memberCount
                        memberAvatars: itemDelegate.memberAvatars
                        showStatusDot: !itemDelegate.isGroup && !itemDelegate.isOfficial
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        Layout.alignment: Qt.AlignVCenter
                        spacing: 4

                        RowLayout {
                            Layout.fillWidth: true
                            Layout.preferredHeight: Theme.dp(20)

                            Text {
                                text: itemDelegate.name && itemDelegate.name.length > 0
                                      ? itemDelegate.name
                                      : (itemDelegate.isGroup ? I18n.t("Nhóm chưa đặt tên", "Unnamed group") : I18n.t("Người dùng Zalo", "Zalo user"))
                                textFormat: Text.PlainText
                                font.family: Theme.fontFamily
                                font.weight: (itemDelegate.unreadCount > 0) ? Font.DemiBold : Font.Normal
                                font.pixelSize: Theme.fontBodyLarge
                                color: ThemeManager.textColor
                                elide: Text.ElideRight
                                Layout.fillWidth: true
                            }

                            Text {
                                textFormat: Text.PlainText
                                visible: text.length > 0
                                text: convList.relativeTime(itemDelegate.lastTs, itemDelegate.timestamp)
                                font.family: Theme.fontFamily
                                font.pixelSize: Theme.fontCaption
                                color: itemDelegate.unreadCount > 0 ? Theme.zaloBlue : ThemeManager.secondaryTextColor
                                Layout.alignment: Qt.AlignRight | Qt.AlignVCenter
                            }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            Layout.preferredHeight: Theme.dp(18)
                            spacing: Theme.dp(6)

                            Text {
                                text: {
                                    if (itemDelegate.isHidden) return I18n.t("Trò chuyện ẩn", "Hidden conversation");
                                    if (itemDelegate.isTyping) return I18n.t("Đang soạn tin...", "Typing...");
                                    if (ZaloClient.antiPeeking && !mouseArea.containsMouse) return I18n.t("Nội dung đang được ẩn", "Content hidden");
                                    if (itemDelegate.draft.length > 0 && itemDelegate.id !== ZaloClient.currentConversationId) {
                                        return I18n.t("[Bản nháp] ", "[Draft] ") + TextUtils.flattenLines(itemDelegate.draft);
                                    }
                                    if (itemDelegate.lastMessage && itemDelegate.lastMessage.length > 0) {
                                        return TextUtils.flattenLines(TextUtils.localizeNotice((itemDelegate.senderPrefix ? itemDelegate.senderPrefix : "") + itemDelegate.lastMessage,
                                                                                               I18n.currentLanguage === "en"));
                                    }
                                    if (itemDelegate.isGroup) {
                                        return itemDelegate.memberCount > 0
                                               ? (itemDelegate.memberCount + I18n.t(" thành viên", " members"))
                                               : I18n.t("Chưa có tin nhắn", "No messages yet");
                                    }
                                    if (itemDelegate.isOnline) {
                                        return I18n.t("Đang hoạt động", "Active now");
                                    }
                                    return I18n.t("Chưa có tin nhắn", "No messages yet");
                                }
                                textFormat: Text.PlainText
                                font.italic: itemDelegate.isTyping
                                font.family: Theme.fontFamily
                                font.pixelSize: Theme.fontBody
                                color: itemDelegate.isTyping ? Theme.zaloBlue
                                     : (itemDelegate.draft.length > 0 && itemDelegate.id !== ZaloClient.currentConversationId) ? Theme.badgeRed
                                     : (!itemDelegate.lastMessage && itemDelegate.isOnline) ? Theme.onlineGreen
                                     : (itemDelegate.unreadCount > 0 ? ThemeManager.textColor : ThemeManager.secondaryTextColor)
                                font.weight: Font.Normal
                                elide: Text.ElideRight
                                wrapMode: Text.NoWrap
                                maximumLineCount: 1
                                Layout.fillWidth: true
                            }

                            Rectangle {
                                objectName: "convTagPill"
                                visible: itemDelegate.tag && itemDelegate.tag.length > 0
                                readonly property real pillWidth: Math.min(tagText.implicitWidth + Theme.dp(8), Theme.dp(96))
                                Layout.preferredWidth: pillWidth
                                Layout.minimumWidth: pillWidth
                                Layout.maximumWidth: pillWidth
                                Layout.preferredHeight: Theme.dp(16)
                                Layout.alignment: Qt.AlignVCenter
                                radius: Theme.dp(3)
                                color: (itemDelegate.tagColor && itemDelegate.tagColor.length > 0) ? itemDelegate.tagColor : Theme.zaloBlue

                                Text {
                                    id: tagText
                                    objectName: "convTagText"
                                    anchors.verticalCenter: parent.verticalCenter
                                    anchors.left: parent.left
                                    anchors.right: parent.right
                                    anchors.leftMargin: Theme.dp(4)
                                    anchors.rightMargin: Theme.dp(4)
                                    horizontalAlignment: Text.AlignHCenter
                                    text: itemDelegate.tag ? itemDelegate.tag : ""
                                    textFormat: Text.PlainText
                                    elide: Text.ElideRight
                                    font.family: Theme.fontFamily
                                    font.pixelSize: Theme.fontMicro
                                    font.weight: Font.DemiBold
                                    color: "#FFFFFF"
                                }
                            }

                            ZIcon {
                                name: "bell_off"
                                size: 12
                                visible: itemDelegate.isMuted
                                color: ThemeManager.secondaryTextColor
                            }

                            ZIcon {
                                name: "pin"
                                size: 12
                                visible: itemDelegate.isPinned
                                color: ThemeManager.secondaryTextColor
                            }

                            Rectangle {
                                objectName: "mentionBadge"
                                Layout.preferredWidth: Theme.dp(20)
                                Layout.minimumWidth: Theme.dp(20)
                                Layout.preferredHeight: Theme.dp(20)
                                Layout.alignment: Qt.AlignVCenter
                                radius: Theme.dp(10)
                                color: Theme.zaloBlue
                                visible: itemDelegate.hasUnreadMention && itemDelegate.unreadCount > 0
                                Text {
                                    anchors.centerIn: parent
                                    text: "@"
                                    font.family: Theme.fontFamily
                                    font.pixelSize: Theme.fontSmall
                                    font.weight: Font.DemiBold
                                    color: "#FFFFFF"
                                }
                            }

                            Rectangle {
                                objectName: "convUnreadBadge"
                                readonly property real badgeWidth: Math.max(unreadBadgeText.implicitWidth + Theme.dp(10), Theme.dp(20))
                                Layout.preferredWidth: badgeWidth
                                Layout.minimumWidth: badgeWidth
                                Layout.preferredHeight: Theme.dp(20)
                                Layout.alignment: Qt.AlignVCenter
                                radius: Theme.dp(10)
                                color: Theme.badgeRed
                                visible: itemDelegate.unreadCount > 0
                                scale: itemDelegate.unreadCount > 0 ? 1.0 : 0.0
                                Behavior on scale {
                                    enabled: !itemDelegate.reusing
                                    NumberAnimation { duration: 180; easing.type: Easing.OutBack }
                                }

                                Text {
                                    textFormat: Text.PlainText
                                    id: unreadBadgeText
                                    anchors.centerIn: parent
                                    text: itemDelegate.unreadCount > 99 ? "99+" : itemDelegate.unreadCount
                                    font.family: Theme.fontFamily
                                    font.pixelSize: Theme.fontCaption
                                    font.weight: Font.DemiBold
                                    color: "#FFFFFF"
                                }
                            }
                        }
                    }
                }
            }
        }

        ListView {
            id: peopleHitList
            T.ScrollBar.vertical: ZScrollBar { policy: T.ScrollBar.AsNeeded }
            objectName: "peopleHitList"
            visible: root.searching && root.searchTab === "people" && ZaloClient.peopleSearch.count > 0
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            model: ZaloClient.peopleSearch
            delegate: Rectangle {
                id: personRow
                required property string convId
                required property string convName
                required property string avatar
                required property bool isGroup
                required property string text
                width: ListView.view.width
                height: Theme.dp(56)
                color: personHover.hovered ? ThemeManager.hoverColor : ThemeManager.hoverClearColor
                HoverHandler { id: personHover }
                TapHandler {
                    onTapped: {
                        ZaloClient.openSearchResult(personRow.convId, personRow.convName, personRow.avatar, personRow.isGroup);
                        searchInput.text = "";
                    }
                }
                TapHandler {
                    acceptedButtons: Qt.RightButton

                    enabled: !mainWindow.isMobile
                    onTapped: (point) => root.openConvMenuFor(personRow.convId, false,
                                                              personRow.mapToItem(root, point.position.x, point.position.y))
                }
                SearchHitRow {
                    anchors.fill: parent
                    avatarUrl: personRow.avatar
                    title: personRow.convName
                    subtitle: personRow.text
                    isGroup: personRow.isGroup
                }
            }
        }
        ListView {
            id: messageHitList
            objectName: "messageHitList"
            T.ScrollBar.vertical: ZScrollBar { policy: T.ScrollBar.AsNeeded }
            visible: root.searching && root.searchTab === "messages" && ZaloClient.messageSearch.count > 0
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            model: ZaloClient.messageSearch
            delegate: Rectangle {
                id: hitRow
                required property string msgId
                required property string convId
                required property string convName
                required property string avatar
                required property bool isGroup
                required property string senderName
                required property string text
                required property real ts
                width: ListView.view.width
                height: Theme.dp(60)
                color: hitHover.hovered ? ThemeManager.hoverColor : ThemeManager.hoverClearColor
                HoverHandler { id: hitHover }
                TapHandler { onTapped: ZaloClient.openMessageFromSearch(hitRow.convId, hitRow.msgId) }
                TapHandler {
                    acceptedButtons: Qt.RightButton
                    enabled: !mainWindow.isMobile
                    onTapped: function(point) {
                        const pos = hitRow.mapToItem(root, point.position.x, point.position.y);
                        root.openHitMenu(hitRow.msgId, hitRow.convId, hitRow.text, pos);
                    }
                }
                SearchHitRow {
                    anchors.fill: parent
                    avatarUrl: hitRow.avatar
                    title: hitRow.convName
                    subtitle: (hitRow.senderName.length > 0 ? hitRow.senderName + ": " : "") + hitRow.text
                    dateText: hitRow.ts >= 946684800000 ? Qt.formatDate(new Date(hitRow.ts), "dd/MM/yy") : ""
                    isGroup: hitRow.isGroup
                }
            }
        }

        Item {
            visible: root.searching ? root.searchTabCount(root.searchTab) === 0 : convList.count === 0
            Layout.fillWidth: true
            Layout.fillHeight: true

            ColumnLayout {
                anchors.centerIn: parent
                width: Math.min(parent.width - Theme.dp(32), Theme.dp(270))
                spacing: Theme.dp(10)

                ZEmptyState {
                    objectName: "conversationsEmptyState"
                    Layout.fillWidth: true
                    busy: ZaloClient.isSyncing
                    iconName: ZaloClient.conversationModel.searchQuery.length > 0 ? "search" : "chat"
                    title: ZaloClient.conversationModel.searchQuery.length > 0 ? I18n.t("Không tìm thấy kết quả phù hợp", "No matching results")
                           : ZaloClient.conversationModel.viewMode === "archived" ? I18n.t("Không có hội thoại trong mục khác", "No conversations in other")
                           : ZaloClient.conversationModel.viewMode === "direct" ? I18n.t("Không có tin nhắn trực tiếp", "No direct messages")
                           : ZaloClient.conversationModel.activeCategory === "unread" ? I18n.t("Không có tin nhắn chưa đọc", "No unread messages")
                           : I18n.tr("no_conversations")
                    subtitle: ZaloClient.isSyncing ? I18n.t("Đang tải danh sách trò chuyện...", "Loading your conversations...")
                              : (ZaloClient.conversationModel.searchQuery.length > 0
                                 ? (root.lookupEligible
                                    ? ""
                                    : I18n.t("Nhập số điện thoại hoặc @username để tìm người mới trên Zalo.",
                                             "Enter a phone number or @username to find new people on Zalo."))
                                 : I18n.t("Bấm biểu tượng thêm bạn ở trên để bắt đầu trò chuyện", "Use the add-friend button above to start chatting"))
                }

                ZButton {
                    visible: root.searching && !root.lookupEligible && ZaloClient.isLoggedIn
                    Layout.alignment: Qt.AlignHCenter
                    variant: "tonal"
                    iconName: "user_add"
                    text: I18n.t("Tìm & thêm bạn", "Find & add people")
                    onClicked: ZaloClient.ui.openAddFriend()
                }
            }
        }
    }

    property string menuHitMsgId: ""
    property string menuHitConvId: ""
    property string menuHitText: ""
    function openHitMenu(msgId: string, convId: string, text: string, p: point): void {
        root.menuHitMsgId = msgId;
        root.menuHitConvId = convId;
        root.menuHitText = text;
        root.placeHitMenu(p);
        hitMenu.open();
    }
    function placeHitMenu(p: point): void {
        const h = Math.max(hitMenu.height, hitMenu.implicitHeight);
        const w = hitMenu.width;
        const rootW = root.width;
        const rootH = root.height;
        hitMenu.x = Math.max(8, Math.min(p.x, rootW - w - 8));
        hitMenu.y = Math.max(8, p.y + h > rootH - 8 ? p.y - h : p.y);
    }

    ZPopupMenu {
        id: hitMenu
        contentItem: ColumnLayout {
            id: hitMenuCol
            spacing: Theme.dp(2)
            ZMenuRow {
                icon: "open_external"
                label: I18n.t("Mở tin nhắn", "Open message")
                onTriggered: { hitMenu.close(); ZaloClient.openMessageFromSearch(root.menuHitConvId, root.menuHitMsgId); }
            }
            ZMenuRow {
                visible: root.menuHitConvId === ZaloClient.currentConversationId
                icon: "reply"
                label: I18n.t("Trả lời", "Reply")
                onTriggered: { hitMenu.close(); ZaloClient.setReplyTarget(root.menuHitMsgId); }
            }
            ZMenuRow {
                visible: root.menuHitConvId === ZaloClient.currentConversationId
                icon: "forward"
                label: I18n.t("Chuyển tiếp", "Forward")
                onTriggered: { hitMenu.close(); ZaloClient.openForwardModal(root.menuHitMsgId, root.menuHitText); }
            }
            ZMenuRow {
                visible: root.menuHitText.length > 0
                icon: "copy"
                label: I18n.t("Sao chép", "Copy")
                onTriggered: { hitMenu.close(); ZaloClient.copyText(root.menuHitText); }
            }
        }
    }

    function openLabelSubMenu(): void {
        const p = labelParentRow.mapToItem(root, 0, 0);
        const gap = Theme.dp(4);
        const dp6 = Theme.dp(6);
        const rootW = root.width;
        const rootH = root.height;
        const parentX = convMenu.x;
        const parentW = convMenu.width;
        const subW = labelSubMenu.width;
        const subH = labelSubMenu.height;
        const subOpened = labelSubMenu.opened;
        const rightX = parentX + parentW + gap;
        labelSubMenu.x = rightX + subW <= rootW ? rightX : Math.max(8, parentX - subW - gap);
        labelSubMenu.y = Math.max(8, Math.min(p.y - dp6, rootH - subH - 8));
        if (!subOpened) labelSubMenu.open();
    }

    ZPopupMenu {
        id: labelSubMenu
        objectName: "labelSubMenu"

        Timer {
            id: labelSubLeaveTimer
            interval: 220
            onTriggered: if (!labelParentHover.hovered && !labelSubHover.hovered) labelSubMenu.close()
        }
        function scheduleClose(): void {
            labelSubLeaveTimer.restart();
        }

        contentItem: ColumnLayout {
            spacing: Theme.dp(2)
            HoverHandler {
                id: labelSubHover
                onHoveredChanged: if (!hovered) labelSubLeaveTimer.restart()
            }
            Repeater {
                model: (labelSubMenu.opened && ZaloClient.labels.loaded) ? ZaloClient.labelRows.rows : 0
                ZMenuRow {
                    required property LabelView modelData
                    showDot: true
                    checkable: true
                    dotColor: modelData.dotColor
                    label: modelData.text
                    checked: root.menuConvLabelId === modelData.id
                    onTriggered: { ZaloClient.labels.assign(root.menuConvId, modelData.id); labelSubMenu.close(); convMenu.close(); }
                }
            }
            ZMenuDivider {}
            ZMenuRow {
                icon: "edit"
                label: I18n.t("Quản lý thẻ phân loại", "Manage labels")
                onTriggered: { labelSubMenu.close(); convMenu.close(); ZaloClient.labels.manageOpen = true; }
            }
        }
    }

    ZPopupMenu {
        id: convMenu
        onClosed: labelSubMenu.close()
        height: Math.min(convMenuCol.implicitHeight + topPadding + bottomPadding, Math.max(Theme.dp(140), root.height - Theme.dp(24)))

        contentItem: Flickable {
            implicitWidth: convMenuCol.implicitWidth
            clip: true
            contentWidth: width
            contentHeight: convMenuCol.implicitHeight
            boundsBehavior: Flickable.StopAtBounds

            ColumnLayout {
                id: convMenuCol
                width: parent.width
                spacing: Theme.dp(2)
            ZMenuRow {
                icon: "pin"
                label: root.menuConvPinned ? I18n.t("Bỏ ghim hội thoại", "Unpin conversation")
                                              : I18n.t("Ghim hội thoại", "Pin conversation")
                onTriggered: { ZaloClient.pinConversation(root.menuConvId); convMenu.close(); }
            }
            ZMenuRow {
                objectName: "markReadRow"
                visible: root.menuConvUnread === true && root.menuConvMarked !== true
                icon: "check"
                label: I18n.t("Đánh dấu đã đọc", "Mark as read")
                onTriggered: { ZaloClient.markConversationRead(root.menuConvId); convMenu.close(); }
            }
            ZMenuRow {
                readonly property bool marked: root.menuConvMarked === true
                visible: marked || !root.menuConvUnread
                icon: "mark_unread"
                label: marked ? I18n.t("Bỏ đánh dấu chưa đọc", "Remove unread mark")
                              : I18n.t("Đánh dấu chưa đọc", "Mark as unread")
                onTriggered: { ZaloClient.toggleUnreadMark(root.menuConvId); convMenu.close(); }
            }
            ZMenuRow {
                visible: root.menuConvMuted === true
                icon: "bell"
                label: I18n.t("Bật thông báo", "Unmute")
                onTriggered: { ZaloClient.muteConversationFor(root.menuConvId, 0); convMenu.close(); }
            }
            ListModel {
                id: muteOptionModel
                ListElement { vi: "Tắt thông báo 1 giờ"; en: "Mute for 1 hour"; seconds: 3600 }
                ListElement { vi: "Tắt thông báo 4 giờ"; en: "Mute for 4 hours"; seconds: 14400 }
                ListElement { vi: "Tắt đến 8 giờ sáng"; en: "Mute until 8 AM"; seconds: -2 }
                ListElement { vi: "Tắt cho đến khi mở lại"; en: "Mute until I turn it back on"; seconds: -1 }
            }
            Repeater {
                model: convMenu.opened ? muteOptionModel : null
                ZMenuRow {
                    required property string vi
                    required property string en
                    required property int seconds
                    visible: root.menuConvMuted !== true
                    icon: "bell_off"
                    label: I18n.t(vi, en)
                    onTriggered: { ZaloClient.muteConversationFor(root.menuConvId, seconds); convMenu.close(); }
                }
            }
            ZMenuDivider {
                visible: ZaloClient.labels.loaded
            }
            ZMenuRow {
                id: labelParentRow
                visible: ZaloClient.labels.loaded
                icon: "label"
                label: I18n.t("Phân loại", "Label")
                hasSubmenu: true
                onTriggered: root.openLabelSubMenu()
                HoverHandler {
                    id: labelParentHover
                    onHoveredChanged: {
                        if (hovered) root.openLabelSubMenu();
                        else labelSubMenu.scheduleClose();
                    }
                }
            }
            ZMenuDivider { visible: ZaloClient.splitPriorityInbox }
            ZMenuRow {
                visible: ZaloClient.splitPriorityInbox
                readonly property bool archived: (root.menuRevision >= 0 && ZaloClient.isConversationArchived(root.menuConvId))
                icon: "archive"
                label: archived ? I18n.t("Đưa về hội thoại chính", "Move back to main chats")
                                : I18n.t("Chuyển vào Hội thoại khác", "Move to Other conversations")
                onTriggered: { ZaloClient.archiveConversation(root.menuConvId, !archived); convMenu.close(); }
            }
            ZMenuRow {
                readonly property bool hidden: (root.menuRevision >= 0 && ZaloClient.isConversationHidden(root.menuConvId))
                visible: hidden || (root.menuRevision >= 0 && ZaloClient.canHideConversation(root.menuConvId))
                icon: "eye_off"
                label: hidden ? I18n.t("Bỏ ẩn trò chuyện", "Unhide conversation")
                              : I18n.t("Ẩn trò chuyện", "Hide conversation")
                onTriggered: {
                    const id = root.menuConvId;
                    const bypass = !!root.menuConvRevealed || id === ZaloClient.currentConversationId;
                    convMenu.close();
                    ZaloClient.requestHiddenFlow(hidden ? "unhide" : "hide", id, bypass);
                }
            }
            ZMenuDivider {}
            ZMenuRow {
                icon: "trash"
                danger: true
                label: I18n.t("Xóa hội thoại", "Delete conversation")
                onTriggered: { convMenu.close(); deleteConfirm.open(); }
            }
            }
        }
    }

    ZConfirmDialog {
        id: deleteConfirm
        maxWidth: 340
        danger: true
        title: I18n.t("Xóa hội thoại", "Delete conversation")
        okText: I18n.t("Xóa", "Delete")
        Text {
            textFormat: Text.PlainText
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            text: I18n.t("Toàn bộ tin nhắn của hội thoại này sẽ bị xóa ở phía bạn trên mọi thiết bị. Người kia vẫn giữ tin nhắn.",
                         "All messages of this conversation will be deleted for you on every device. The other side keeps them.")
            font.family: Theme.fontFamily
            font.pixelSize: Theme.fontBody
            color: ThemeManager.textColor
        }
        onAccepted: ZaloClient.deleteConversationWithUndo(root.menuConvId)
    }

    ZConfirmDialog {
        id: markAllReadDialog
        objectName: "markAllReadDialog"
        title: I18n.t("Đánh dấu đã đọc?", "Mark as read?")
        okText: I18n.t("Đánh dấu", "Mark")
        Text {
            textFormat: Text.PlainText
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            text: I18n.t("Mọi tin nhắn trong danh sách đang hiển thị sẽ được đánh dấu là đã đọc.",
                         "All messages in the conversations shown will be marked as read.")
            font.family: Theme.fontFamily
            font.pixelSize: Theme.fontBody
            color: ThemeManager.textColor
        }
        onAccepted: ZaloClient.markAllConversationsRead()
    }
}
