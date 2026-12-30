pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import Zalos

Rectangle {
    id: root
    readonly property bool compactWindow: (Window.window ? Window.window.width : 1000) < Theme.dp(720)
    readonly property bool shortWindow: (Window.window ? Window.window.height : 800) < Theme.dp(600)
    readonly property real menuMaxWidth: (Window.window ? Window.window.width : 1000) - Theme.dp(16)
    readonly property int rowHeight: root.shortWindow ? Theme.dp(60) : Theme.dp(72)
    readonly property real unboundedHeight: 1e9
    objectName: "sidebar"
    width: Theme.sidebarWidth
    color: ThemeManager.surfaceColor
    signal focusChatRequested()
    function focusConversationList(): void {
        if (convList.visible) convList.forceActiveFocus();
    }

    property string filterMode: "type"
    property bool notificationCenterOpen: false
    readonly property bool filterMenuOpen: filterMenuLazy.opened

    function placeFilterMenu(menu: ZPopupMenu, anchor: Item): void {
        PopupPlacement.placeDropdownMenu(menu, anchor, root, true, Theme.menuGap);
    }
    function refreshFilterMenu(): void {
        if (root.filterMenuOpen) root.placeFilterMenu(root.filterMenu(), typeFilterButton);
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
        if (root.filterMenuOpen) return;
        root.placeFilterMenu(root.filterMenu(), typeFilterButton);
        filterMenuLazy.open();
    }
    function filterMenu(): SidebarFilterMenus { return filterMenuLazy.ensure() as SidebarFilterMenus; }
    function closeFilterMenuSoon(): void {
        if (filterMenuLazy.item) root.filterMenu().scheduleClose();
    }
    function openMarkAllRead(): void {
        markAllReadLazy.open();
    }
    function openConvMenuFor(id: string, revealed: bool, source: Item, x: real, y: real): void {
        PopupPlacement.mapItemToOverlay(source, root, x, y);
        convMenus.openConvMenuForId(id, revealed, PopupPlacement.mappedX, PopupPlacement.mappedY);
    }
    function openLookupChat(uid: string, name: string, avatar: string): void {
        ZaloClient.openConversationWithContact(uid, name, avatar);
        sidebarHeader.clearSearch();
    }
    ConversationSelection {
        id: convSelection
    }

    SidebarSearchController {
        id: sidebarSearch
        client: ZaloClient
        listCount: convList.count
        onClearRequested: sidebarHeader.clearSearch()
    }
    readonly property string trimmedSearchQuery: sidebarSearch.query
    readonly property bool searching: sidebarSearch.searching
    readonly property bool lookupEligible: sidebarSearch.lookupEligible
    readonly property string searchTab: sidebarSearch.tab

    component ViewCategoryTab: LayerTab {
        id: ctab
        property string categoryKey: ""
        selected: ZaloClient.conversationModel.viewMode === "normal"
                  && ZaloClient.conversationModel.activeCategory === ctab.categoryKey
        onClicked: {
            ZaloClient.conversationModel.setViewMode("normal");
            ZaloClient.conversationModel.setCategoryFilter(ctab.categoryKey);
        }
    }

    component TabDivider: Rectangle {
        anchors.verticalCenter: tabRow.verticalCenter
        width: 1
        height: 12
        color: ThemeManager.borderColor
        opacity: 0.85
    }

    component FilterButton: ZIconButton {
        id: filterButton
        required property string mode
        property int hoverOpenDelay: 0
        property real leading: 0
        readonly property bool menuShown: root.filterMenuOpen && root.filterMode === filterButton.mode
        y: Math.round((tabBar.height - height) / 2)
        width: Theme.dp(filterButton.iconSize) + filterButton.leading + Theme.dp(14)
        height: Theme.dp(26)
        radius: height / 2
        iconShift: filterButton.leading / 2
        pressTint: false
        pressedScale: 1.0
        activeFocusOnTab: false

        onClicked: {
            // Touch: hover never sticks, so a tap must toggle the menu.
            if (mainWindow.isMobile) {
                if (root.filterMenuOpen && root.filterMode === filterButton.mode) root.closeFilterMenuSoon();
                else root.openFilterMenu(filterButton.mode);
                return;
            }
            root.openFilterMenu(filterButton.mode);
        }
        onHoveredChanged: {
            // Touch: a press reports "hovered" and the release clears it, which
            // would open the menu and immediately schedule its close.
            if (mainWindow.isMobile) return;
            if (!filterButton.hovered) {
                hoverOpenTimer.stop();
                root.closeFilterMenuSoon();
            } else if (filterButton.hoverOpenDelay > 0) hoverOpenTimer.restart();
            else root.openFilterMenu(filterButton.mode);
        }
        Timer {
            id: hoverOpenTimer
            interval: filterButton.hoverOpenDelay
            onTriggered: if (!mainWindow.isMobile && filterButton.hovered) root.openFilterMenu(filterButton.mode)
        }
    }

    component ViewTab: LayerTab {
        id: vtab
        property string viewKey: ""
        selected: ZaloClient.conversationModel.viewMode === vtab.viewKey
    }

    Shortcut {
        sequences: ZaloClient.chatSearchShortcut.sequences
        enabled: root.visible && (ZaloClient.isLoggedIn || ZaloClient.isOfflineMode)
        onActivated: sidebarHeader.focusSearch()
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        SidebarHeader {
            id: sidebarHeader
            Layout.fillWidth: true
            Layout.preferredHeight: Theme.dp(56)
            canFocusConversationList: convList.visible && convList.count > 0
            onQueryChanged: function(text: string, preedit: string, cursorPos: int): void {
                sidebarSearch.setInput(text, preedit, cursorPos);
            }
            onCancelPendingHitRequested: sidebarSearch.cancelPendingHit()
            onOpenFirstPersonHitRequested: sidebarSearch.openFirstPersonHit()
            onFocusConversationListRequested: {
                convList.forceActiveFocus();
                if (ZaloClient.currentConversationId === "") convList.selectRow(0);
            }
            onNotificationsRequested: root.notificationCenterOpen = true
        }

        Loader {
            active: root.searching
            visible: active
            Layout.fillWidth: true
            Layout.preferredHeight: 36
            Layout.leftMargin: 14
            Layout.rightMargin: 14
            sourceComponent: SidebarSearchTabs {
                objectName: "searchTabBar"
                currentTab: root.searchTab
                chatCount: sidebarSearch.chatCount
                peopleCount: sidebarSearch.peopleCount
                messageCount: sidebarSearch.messageCount
                onTabSelected: function(tab: string): void { sidebarSearch.selectTab(tab); }
            }
        }

        Loader {
            active: root.lookupEligible
            visible: active
            Layout.fillWidth: true
            Layout.leftMargin: Theme.dp(12)
            Layout.rightMargin: Theme.dp(12)
            Layout.topMargin: Theme.dp(6)
            Layout.bottomMargin: Theme.dp(4)
            sourceComponent: SidebarLookupCard {
                objectName: "sidebarQuickLookupCard"
                query: root.trimmedSearchQuery
                onChatRequested: function(uid: string, name: string, avatar: string): void { root.openLookupChat(uid, name, avatar); }
            }
        }

        Loader {
            id: selectionBarLoader
            active: convSelection.selectionMode
            visible: active
            Layout.fillWidth: true
            Layout.preferredHeight: Theme.dp(44)
            Layout.leftMargin: Theme.dp(10)
            Layout.rightMargin: Theme.dp(10)
            Layout.bottomMargin: Theme.dp(4)
            sourceComponent: SidebarSelectionBar {
                selectionMode: convSelection.selectionMode
                count: convSelection.count
                limit: convSelection.limit
                onActionsRequested: function(anchor: Item): void { convMenus.openBulkMenuAt(convSelection.selectedIds, anchor); }
                onCancelRequested: convSelection.exit()
            }
        }

        Item {
            id: tabBar
            visible: !root.searching
            Layout.fillWidth: true
            readonly property list<string> tabTitles: [
                ZaloClient.serverSettings.splitPriorityInbox ? I18n.t("Ưu tiên", "Priority") : I18n.t("Tất cả", "All"),
                I18n.t("Chưa đọc", "Unread"),
                I18n.t("Khác", "Other"),
                I18n.t("Nhắn tôi", "Direct")
            ]
            Layout.preferredHeight: Theme.dp(36)

            Flickable {
                id: tabScroll
                anchors.left: tabBar.left
                anchors.leftMargin: Theme.dp(14)
                anchors.right: labelFilterButton.left
                anchors.rightMargin: Theme.dp(6)
                anchors.top: tabBar.top
                height: Theme.dp(36)
                clip: true
                contentWidth: tabRow.implicitWidth
                contentHeight: height
                flickableDirection: Flickable.HorizontalFlick
                boundsBehavior: Flickable.StopAtBounds
                interactive: contentWidth > width

                Row {
                    id: tabRow
                    height: tabScroll.contentItem.height
                    spacing: Theme.dp(8)

                    ViewCategoryTab {
                        categoryKey: ""
                        title: tabBar.tabTitles[0]
                    }

                    TabDivider {}

                    ViewTab {
                        visible: ZaloClient.serverSettings.splitPriorityInbox
                        viewKey: "archived"
                        title: tabBar.tabTitles[2]
                        badgeCount: ZaloClient.conversationModel.archivedUnreadCount
                        onClicked: ZaloClient.conversationModel.setViewMode("archived")
                    }

                    TabDivider { visible: ZaloClient.serverSettings.splitPriorityInbox }

                    ViewCategoryTab {
                        categoryKey: "unread"
                        title: tabBar.tabTitles[1]
                    }

                    TabDivider {}

                    ViewTab {
                        viewKey: "direct"
                        title: tabBar.tabTitles[3]
                        onClicked: ZaloClient.conversationModel.setViewMode("direct")
                    }
                }
            }

            FilterButton {
                id: labelFilterButton
                objectName: "labelFilterButton"
                mode: "label"
                hoverOpenDelay: 180
                iconName: "tag"
                iconSize: 15
                leading: labelFilterButton.hasCurrent ? labelFilterDot.width + 4 : 0
                anchors.right: typeFilterButton.left
                anchors.rightMargin: Theme.dp(4)
                readonly property LabelView currentLabel: {
                    ZaloClient.labelRows.revision;
                    return ZaloClient.labelRows.labelById(ZaloClient.conversationModel.labelFilter);
                }
                readonly property bool hasCurrent: currentText !== ""
                readonly property string currentText: labelFilterButton.currentLabel ? labelFilterButton.currentLabel.text : ""
                readonly property color currentColor: labelFilterButton.currentLabel ? labelFilterButton.currentLabel.dotColor : "transparent"
                readonly property bool currentHasColor: labelFilterButton.currentLabel ? labelFilterButton.currentLabel.hasColor : false
                color: labelFilterButton.hovered || labelFilterButton.menuShown ? ThemeManager.hoverColor : ThemeManager.hoverClearColor
                iconColor: labelFilterButton.hasCurrent
                           ? (labelFilterButton.currentHasColor ? labelFilterButton.currentColor : Theme.zaloBlue)
                           : (labelFilterButton.hovered ? Theme.zaloBlue : ThemeManager.secondaryTextColor)
                tooltip: labelFilterButton.hasCurrent
                     ? (I18n.t("Thẻ: ", "Label: ") + labelFilterButton.currentText)
                     : I18n.t("Phân loại thẻ", "Filter by label")

                ZIcon {
                    id: labelFilterDot
                    visible: labelFilterButton.hasCurrent
                    anchors.left: labelFilterButton.left
                    anchors.leftMargin: Theme.dp(14) / 2
                    anchors.verticalCenter: labelFilterButton.verticalCenter
                    name: "dot"
                    size: 7
                    color: labelFilterButton.hasCurrent ? labelFilterButton.currentColor : "transparent"
                }
            }

            FilterButton {
                id: typeFilterButton
                objectName: "typeFilterButton"
                mode: "type"
                iconName: "filter"
                iconSize: 17
                anchors.right: tabBar.right
                anchors.rightMargin: Theme.dp(10)
                readonly property string currentType: ZaloClient.conversationModel.typeFilter
                readonly property bool hasCurrent: currentType !== "all"
                color: typeFilterButton.menuShown ? ThemeManager.selectedColor
                     : (hasCurrent ? Theme.zaloBlueLight
                     : (typeFilterButton.hovered ? ThemeManager.hoverColor : ThemeManager.hoverClearColor))
                iconColor: typeFilterButton.hasCurrent || typeFilterButton.hovered ? Theme.zaloBlue : ThemeManager.secondaryTextColor
                tooltip: typeFilterButton.currentType === "group"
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

        ZDivider { color: "transparent" }

        Rectangle {
            id: connBanner
            objectName: "connectionBanner"
            readonly property bool paused: ZaloClient.connectionPaused && ZaloClient.isLoggedIn && !ZaloClient.isOfflineMode
            readonly property bool live: ZaloClient.isConnected && !connBanner.paused
            Layout.fillWidth: true
            Layout.preferredHeight: connBanner.visible ? (connBanner.paused ? Theme.dp(40) : Theme.dp(28)) : 0
            visible: ZaloClient.isOfflineMode || (ZaloClient.isLoggedIn && (!connBanner.live || ZaloClient.isSyncing))
            color: connBanner.live ? ThemeManager.infoBackgroundColor
                                   : ThemeManager.warningBackgroundColor

            ZText {
                objectName: "connectionBannerText"
                anchors.left: connBanner.left
                anchors.right: connBanner.right
                anchors.verticalCenter: connBanner.verticalCenter
                anchors.leftMargin: Theme.dp(12)
                anchors.rightMargin: connBanner.paused ? resumeButton.width + Theme.dp(16) : Theme.dp(12)
                horizontalAlignment: connBanner.paused ? Text.AlignLeft : Text.AlignHCenter
                wrapMode: connBanner.paused ? Text.WordWrap : Text.NoWrap
                maximumLineCount: connBanner.paused ? 2 : 1
                elide: Text.ElideRight
                text: ZaloClient.isOfflineMode
                      ? I18n.t("Ngoại tuyến · đang xem tin đã lưu trên máy", "Offline · showing messages saved on this computer")
                      : connBanner.paused ? I18n.t("Tạm dừng vì Zalo đang mở ở nơi khác", "Paused because Zalo is open elsewhere")
                      : ZaloClient.isConnected ? I18n.t("Đang đồng bộ tin nhắn…", "Syncing messages…")
                                               : I18n.t("Đang kết nối máy chủ…", "Connecting to server…")
                font.pixelSize: Theme.fontCaption
                color: connBanner.live && !ZaloClient.isOfflineMode
                       ? Theme.zaloBlueTonalText
                       : (ThemeManager.isDarkMode ? Theme.goldStar : Theme.textOnWarning)
            }

            ZButton {
                id: resumeButton
                objectName: "resumeConnectionButton"
                visible: connBanner.paused
                anchors.right: connBanner.right
                anchors.rightMargin: Theme.dp(8)
                anchors.verticalCenter: connBanner.verticalCenter
                height: Theme.dp(28)
                variant: "secondary"
                text: I18n.t("Kết nối lại", "Reconnect")
                onClicked: ZaloClient.resumeConnection()
            }
        }

        Loader {
            id: backgroundTaskLoader
            Layout.fillWidth: true
            Layout.preferredHeight: backgroundTaskLoader.item ? (backgroundTaskLoader.item as Item).implicitHeight : 0
            Layout.leftMargin: Theme.dp(10)
            Layout.rightMargin: Theme.dp(10)
            Layout.topMargin: active ? Theme.dp(4) : 0
            Layout.bottomMargin: active ? Theme.dp(4) : 0
            active: (ZaloClient.mobileSyncState >= 1 && ZaloClient.mobileSyncState <= 3) || ZaloClient.dataTransfer.busy
            visible: active
            sourceComponent: Component {
                BackgroundTaskBanner {}
            }
        }

        Loader {
            id: updateBannerLoader
            readonly property bool due: ZaloClient.updates.updateBannerVisible || ZaloClient.updates.whatsNewVersion !== ""
            property bool notesOpen: false
            active: updateBannerLoader.due || updateBannerLoader.notesOpen
            visible: updateBannerLoader.due && !root.searching
            Layout.fillWidth: true
            Layout.preferredHeight: updateBannerLoader.implicitHeight
            sourceComponent: UpdateBanner {
                id: updateBanner
                onNotesOpenChanged: updateBannerLoader.notesOpen = updateBanner.notesOpen
            }
        }

        ZText {
            visible: root.searching && root.searchTab === "chats" && ZaloClient.hiddenSearch.count > 0
            Layout.fillWidth: true
            Layout.leftMargin: 16
            Layout.topMargin: 8
            Layout.bottomMargin: 4
            text: I18n.t("Trò chuyện ẩn", "Hidden conversations")
            font.weight: Font.DemiBold
        }
        Loader {
            id: hiddenHitListLoader
            active: root.searching && root.searchTab === "chats" && ZaloClient.hiddenSearch.count > 0
            visible: active
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.maximumHeight: convList.count > 0 ? Math.min(hiddenHitListLoader.item ? (hiddenHitListLoader.item as ListView).contentHeight : 0, Theme.dp(64) * 4) : root.unboundedHeight
            sourceComponent: ListView {
                id: hiddenHitList
                objectName: "hiddenHitList"
                ZScroll.vertical: ZScrollBar { policy: ZScroll.AsNeeded }
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                model: ZaloClient.hiddenSearch
                reuseItems: true
                delegate: SidebarSearchHitDelegate {
                    id: hiddenRow
                    required property string convId
                    required property string convName
                    required property string avatar
                    required property bool isGroup
                    required property list<var> memberAvatars
                    required property int memberCount
                    required property string text
                    width: hiddenHitList.width
                    height: Theme.dp(64)
                    hitAvatarSize: 40
                    hitAvatar: hiddenRow.avatar
                    hitTitle: hiddenRow.convName
                    hitSubtitle: hiddenRow.text
                    hitIsGroup: hiddenRow.isGroup
                    hitMemberAvatars: hiddenRow.memberAvatars
                    hitMemberCount: hiddenRow.memberCount
                    onActivated: ZaloClient.openHiddenConversation(hiddenRow.convId, "")
                    onContextRequested: function(x: real, y: real): void {
                        root.openConvMenuFor(hiddenRow.convId, true, hiddenRow, x, y);
                    }
                }
            }
        }

        ZText {
            visible: root.searching && root.searchTab === "chats" && convList.count > 0 && ZaloClient.hiddenSearch.count > 0
            Layout.fillWidth: true
            Layout.leftMargin: 16
            Layout.topMargin: 8
            Layout.bottomMargin: 4
            text: I18n.t("Trò chuyện (%1)", "Chats (%1)").arg(convList.count)
            font.weight: Font.DemiBold
        }

        ZKeyList {
            id: convList
            objectName: "convList"
            focus: true
            pageRowHeight: root.rowHeight
            pageOverlap: 1
            onRowRequested: function(row: int) { if (!convSelection.selectionMode) convList.selectRow(row); }
            onExtendRequested: function(delta: int): void { convSelection.extendBy(delta, convList.count); }
            onActivated: function(index: int) { if (!convSelection.selectionMode && ZaloClient.currentConversationId !== "") root.focusChatRequested(); }
            Keys.onEscapePressed: function(event: KeyEvent) {
                event.accepted = convSelection.selectionMode;
                if (convSelection.selectionMode) convSelection.exit();
            }
            ZScroll.smooth: true
            ZScroll.vertical: ZScrollBar { policy: ZScroll.AsNeeded }
            visible: convList.count > 0 && (!root.searching || root.searchTab === "chats")
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            model: ZaloClient.conversationModel
            spacing: 0
            reuseItems: true
            cacheBuffer: 300

            function ensureSelectedVisible(): void {
                const row = ZaloClient.conversationModel.rowOfConversation(ZaloClient.currentConversationId);
                if (row >= 0 && row < convList.count) convList.positionViewAtIndex(row, ListView.Contain);
            }
            function syncAnchor(): void {
                convList.anchorRow = ZaloClient.conversationModel.rowOfConversation(ZaloClient.currentConversationId);
            }
            Component.onCompleted: convList.syncAnchor()
            Connections {
                target: ZaloClient.conversationModel
                function onRowsInserted(parent: var, first: int, last: int): void {
                    convList.syncAnchor();
                    if (first === 0 && convList.pinnedToTop) beginningTimer.restart();
                }
                function onRowsRemoved(): void { convList.syncAnchor(); }
                function onRowsMoved(parent: var, start: int, end: int, destination: var, row: int): void {
                    convList.syncAnchor();
                    if (row === 0 && convList.pinnedToTop) beginningTimer.restart();
                }
                function onLayoutChanged(): void { convList.syncAnchor(); }
                function onModelReset(): void { convList.syncAnchor(); }
            }
            function selectRow(row: int): void {
                if (convList.count <= 0) return;
                const maxRow = convList.count - 1;
                const clamped = row < 0 ? 0 : (row > maxRow ? maxRow : row);
                convList.positionViewAtIndex(clamped, ListView.Contain);
                ZaloClient.openConversationAtRow(clamped);
            }
            Connections {
                target: ZaloClient
                function onCurrentConversationChanged(): void { convList.ensureSelectedVisible(); convList.syncAnchor(); }
            }
            Keys.onRightPressed: function(event: KeyEvent) {
                if (ZaloClient.currentConversationId !== "") { root.focusChatRequested(); event.accepted = true; }
            }
            onVisibleChanged: if (convList.visible) convList.claimIdleFocus()
            function claimIdleFocus(): void {
                const current = convList.Window.activeFocusItem;
                if (current === null || current === convList.Window.contentItem) convList.forceActiveFocus();
            }

            property bool pinnedToTop: true
            ZScroll.onScrollEnded: convList.pinnedToTop = convList.atYBeginning
            Timer {
                id: beginningTimer
                interval: 0
                onTriggered: convList.positionViewAtBeginning()
            }

            property double now: TextUtils.nowMs()
            readonly property double initialNow: TextUtils.nowMs()
            Timer {
                interval: 60000
                running: convList.visible && UiWindow.showing
                repeat: true
                onTriggered: convList.now = TextUtils.nowMs()
            }

            delegate: ConversationRow {
                id: convRow
                listWidth: convList.width
                rowHeight: root.rowHeight
                shortWindow: root.shortWindow
                now: convList.now
                initialNow: convList.initialNow
                selectionMode: convSelection.selectionMode
                picked: convSelection.selectionMode && convSelection.contains(convRow.id)
                onOpenRequested: function(convId: string, convName: string, convAvatar: string): void {
                    convList.forceActiveFocus();
                    if (ZaloClient.needsHiddenPin(convId)) ZaloClient.requestHiddenFlow("open", convId, false);
                    else ZaloClient.selectConversation(convId, convName, convAvatar);
                }
                onPickToggled: function(convId: string): void {
                    convList.forceActiveFocus();
                    if (convSelection.selectionMode) convSelection.toggle(convId);
                    else convSelection.enter(convId);
                }
                onRangePickRequested: function(convId: string): void {
                    convList.forceActiveFocus();
                    convSelection.selectRangeTo(convId);
                }
                onContextMenuRequested: function(x: real, y: real): void {
                    PopupPlacement.mapItemToOverlay(convRow, root, x, y);
                    if (convSelection.selectionMode) {
                        if (convSelection.count === 0) convSelection.toggle(convRow.id);
                        convMenus.openBulkMenu(convSelection.selectedIds, PopupPlacement.mappedX, PopupPlacement.mappedY);
                        return;
                    }
                    convMenus.openConvMenu(convRow.id, convRow.isPinned, convRow.isMuted,
                                           convRow.unreadCount > 0, convRow.labelId, false,
                                           PopupPlacement.mappedX, PopupPlacement.mappedY);
                }
            }
        }

        Loader {
            id: searchResultsLoader
            active: root.searching
            visible: root.searching && root.searchTab !== "chats"
            Layout.fillWidth: true
            Layout.fillHeight: true
            sourceComponent: SidebarSearchResults {
                searching: root.searching
                searchTab: root.searchTab
                onSearchClearRequested: sidebarHeader.clearSearch()
                onConversationMenuRequested: function(convId: string, source: Item, x: real, y: real): void {
                    root.openConvMenuFor(convId, false, source, x, y);
                }
                onMessageMenuRequested: function(msgId: string, convId: string, text: string, source: Item, x: real, y: real): void {
                    root.openHitMenu(msgId, convId, text, source, x, y);
                }
            }
        }

        Loader {
            id: conversationEmptyLoader
            active: root.searching ? sidebarSearch.tabHits === 0 : convList.count === 0
            visible: active
            Layout.fillWidth: true
            Layout.fillHeight: true
            sourceComponent: Item {
                id: conversationEmptyArea

                Loader {
                    anchors.fill: parent
                    active: ZaloClient.isSyncing
                    sourceComponent: ZSkeletonRows { objectName: "conversationsSkeleton" }
                }

                ColumnLayout {
                    anchors.centerIn: parent
                    width: Math.min(conversationEmptyArea.width - Theme.dp(32), Theme.dp(270))
                    spacing: Theme.dp(10)
                    visible: !ZaloClient.isSyncing

                    ZEmptyState {
                        objectName: "conversationsEmptyState"
                        Layout.fillWidth: true
                        busy: ZaloClient.isSyncing
                        iconName: ZaloClient.conversationModel.searchQuery !== "" ? "search" : "chat"
                        title: ZaloClient.isSyncing ? I18n.t("Đang tải danh sách trò chuyện…", "Loading conversations…")
                               : ZaloClient.conversationModel.searchQuery !== "" ? I18n.t("Không tìm thấy kết quả phù hợp", "No matching results")
                               : ZaloClient.conversationModel.viewMode === "archived" ? I18n.t("Không có hội thoại trong mục khác", "No conversations in other")
                               : ZaloClient.conversationModel.viewMode === "direct" ? I18n.t("Không có tin nhắn trực tiếp", "No direct messages")
                               : ZaloClient.conversationModel.activeCategory === "unread" ? I18n.t("Không có tin nhắn chưa đọc", "No unread messages")
                               : I18n.t("Chưa có cuộc trò chuyện nào", "No conversations yet")
                        subtitle: ZaloClient.isSyncing ? ""
                                  : (ZaloClient.conversationModel.searchQuery !== ""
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
    }

    function openHitMenu(msgId: string, convId: string, text: string, source: Item, x: real, y: real): void {
        PopupPlacement.mapItemToOverlay(source, root, x, y);
        convMenus.openHitMenu(msgId, convId, text, PopupPlacement.mappedX, PopupPlacement.mappedY);
    }

    ConversationContextMenus {
        id: convMenus
        objectName: "conversationContextMenus"
        anchors.fill: root
        onSelectRequested: function(convId: string): void { convSelection.enter(convId); }
        onBulkFinished: convSelection.exit()
        onBulkExitRequested: convSelection.exit()
    }

    LazyPopup {
        id: filterMenuLazy
        SidebarFilterMenus {
            id: typeFilterMenu
            parent: typeFilterButton
            filterMode: root.filterMode
            currentType: typeFilterButton.currentType
            triggerHovered: typeFilterButton.hovered || labelFilterButton.hovered
            maxWidth: root.menuMaxWidth
            maxHeight: Math.max(Theme.dp(120), root.height - Theme.dp(32))
            onMarkAllReadRequested: root.openMarkAllRead()
            Connections {
                target: root
                function onWidthChanged(): void { if (typeFilterMenu.opened) root.placeFilterMenu(typeFilterMenu, typeFilterButton); }
                function onHeightChanged(): void { if (typeFilterMenu.opened) root.placeFilterMenu(typeFilterMenu, typeFilterButton); }
            }
            onOpenedChanged: if (opened) root.placeFilterMenu(typeFilterMenu, typeFilterButton)
            onWidthChanged: if (opened) root.placeFilterMenu(typeFilterMenu, typeFilterButton)
            onHeightChanged: if (opened) root.placeFilterMenu(typeFilterMenu, typeFilterButton)
        }
    }

    LazyPopup {
        id: markAllReadLazy
        destroyOnClose: true
        ZConfirmDialog {
            id: markAllReadDialog
            objectName: "markAllReadDialog"
            title: I18n.t("Đánh dấu đã đọc?", "Mark as read?")
            message: I18n.t("Mọi tin nhắn trong danh sách đang hiển thị sẽ được đánh dấu là đã đọc.",
                            "All messages in the conversations shown will be marked as read.")
            okText: I18n.t("Đánh dấu", "Mark")
            onAccepted: ZaloClient.conversationActions.markAllConversationsRead()
        }
    }

    Loader {
        anchors.fill: root
        z: 4
        active: root.notificationCenterOpen
        visible: active
        sourceComponent: NotificationCenterPane {
            onCloseRequested: root.notificationCenterOpen = false
        }
    }
}
