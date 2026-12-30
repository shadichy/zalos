pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import Zalos

Rectangle {
    id: root
    readonly property bool compactWindow: (Window.window ? Window.window.width : 1000) < Theme.dp(720)
    property bool docsView: false
    readonly property bool docsMode: root.docsView && ZaloClient.currentConversationId === ZaloClient.myCloudId
    objectName: "chatArea"
    color: ThemeManager.chatBackgroundColor
    signal focusSidebarRequested()
    function focusComposer(): void {
        composerBox.focusInput();
    }

    property bool showInChatSearch: false
    property alias isFormattingActive: composerBox.formattingActive
    ConversationSwitchView { id: switchSource }
    ChatScrollPolicy {
        id: scrollPolicy
        contentY: messageList.contentY
        originY: messageList.originY
        contentHeight: messageList.contentHeight
        topMargin: messageList.topMargin
        bottomMargin: messageList.bottomMargin
        viewHeight: messageList.height
        count: messageList.count
        moving: messageList.ZScroll.scrolling
        flicking: messageList.flicking
        atYBeginning: messageList.atYBeginning
        loadingHistory: ZaloClient.isLoadingHistory
        historyExhausted: ZaloClient.historyExhausted
        onLoadOlderRequested: ZaloClient.loadOlderMessages()
        onFollowEndRequested: function(deferred: bool): void {
            if (deferred) stickyFollowTimer.restart();
            else messageList.scrollToEnd();
        }
        onRevealSettleRequested: function(row: int): void {
            revealSettleTimer.row = row;
            revealSettleTimer.restart();
        }
        onDateRefreshRequested: root.updateFloatingDate(messageList.distanceToEnd)
        onRowScrollRequested: function(row: int): void {
            convScrollTimer.row = row;
            convScrollTimer.restart();
        }
    }
    Timer { id: followEndTimer; interval: 0; onTriggered: messageList.scrollToEnd() }
    function updateFloatingDate(distance: real): void {
        if (!scrollPolicy.wantsDate(distance, messageList.count)) return;
        const viewTop = messageList.contentY + floatingDatePill.anchors.topMargin;
        const row = messageList.itemAt(messageList.width / 2, viewTop + floatingDatePill.height + 4) as ChatMessageRow;
        if (!row) return;
        const label = TextUtils.dayLabel(row.ts, I18n.currentLanguage === "en");
        if (scrollPolicy.showDate(row.ts, label, row.dateSeparator && row.y >= viewTop - 8)) floatingDateTimer.restart();
    }

    Timer { id: resettingClearTimer; interval: 0; onTriggered: scrollPolicy.endReset() }
    component DeferredRowScroll: Timer {
        property int row: 0
        interval: 0
        onTriggered: messageList.positionViewAtIndex(row, ListView.Beginning)
    }
    DeferredRowScroll { id: markerScrollTimer }
    DeferredRowScroll { id: convScrollTimer }
    DeferredRowScroll { id: resetScrollTimer }

    function followEndIfSticky(): void {
        if (messageList.stickToBottom) messageList.scrollToEnd();
    }
    Timer { id: stickyFollowTimer; interval: 0; onTriggered: root.followEndIfSticky() }
    Timer { id: revealSettleTimer; property int row: -1; interval: 0; onTriggered: root.placeRevealedRow(row) }
    readonly property int infoPanelWidth: root.compactWindow ? width : Math.min(Theme.dp(310), width)
    readonly property bool infoOverlay: ZaloClient.ui.showConversationInfo && (root.compactWindow || width < Theme.dp(660))
    readonly property real chatColumnWidth: width - (ZaloClient.ui.showConversationInfo && !root.infoOverlay ? root.infoPanelWidth : 0)
    readonly property bool headerSearchOverflow: root.chatColumnWidth < Theme.dp(420)
    readonly property bool headerOverflow: root.compactWindow || root.headerSearchOverflow
    readonly property bool composerOverflow: root.chatColumnWidth < Theme.dp(ZaloClient.currentConversationIsGroup ? 470 : 400)
    property list<string> searchHits: []
    property int searchCursor: -1
    readonly property string searchFocusId: root.searchCursor >= 0 && root.searchCursor < root.searchHits.length ? root.searchHits[root.searchCursor] : ""
    readonly property ChatSearchBar chatSearchBar: searchBarLoader.item as ChatSearchBar

    function showSearchHit(): void {
        const id = root.searchFocusId;
        if (id !== "") reveal.start(ChatRevealFlow.Search, id);
    }
    property string savingUrl: ""

    property bool focusSearchPending: false
    function openSearch(): void {
        root.docsView = false;
        root.foundMsgId = "";
        root.showInChatSearch = true;
        if (root.chatSearchBar !== null) root.chatSearchBar.focusInput();
        else root.focusSearchPending = true;
    }

    function closeSearch(): void {
        root.focusSearchPending = false;
        if (root.chatSearchBar !== null) root.chatSearchBar.reset();
        root.searchHits = [];
        root.searchCursor = -1;
        root.showInChatSearch = false;
    }

    function handleEscape(): bool {
        if (selection.selectionMode) { selection.exit(); return true; }
        if (root.chatSearchBar !== null && root.chatSearchBar.resultsOpen) { root.chatSearchBar.closeResults(); return true; }
        if (root.showInChatSearch) { root.closeSearch(); return true; }
        if (ZaloClient.replyTarget.id !== undefined) { ZaloClient.clearReplyTarget(); return true; }
        if (root.infoOverlay && ZaloClient.ui.showConversationInfo) { ZaloClient.ui.showConversationInfo = false; return true; }
        return false;
    }

    function compactBack(): bool {
        if (!UiWindow.isChatFocused || UiWindow.anyModalOpen || ZaloClient.appLock.locked || ImageViewerState.open) return false;
        if (ZaloClient.ui.showConversationInfo) {
            ZaloClient.ui.showConversationInfo = false;
            return true;
        }
        ZaloClient.openWelcomeScreen();
        return true;
    }

    Keys.onEscapePressed: function(event: KeyEvent): void { event.accepted = !mainWindow.isMobile && root.compactBack(); }

    Connections {
        target: messageList
        enabled: popups.reactionDetailsOpened
        function onContentYChanged(): void { popups.closeReactionDetails(); }
    }

    function openHeaderTarget(): void {
        if (!ZaloClient.currentConversationIsGroup) ZaloClient.viewProfile(ZaloClient.currentConversationId);
        else ZaloClient.ui.toggleConversationInfo();
    }

    function itemTopInRoot(item: Item): real {
        let y = 0;
        for (let p = item; p && p !== root; p = p.parent) y += p.y;
        return y;
    }
    function openReactionDetails(msgId: string, anchor: Item): void {
        popups.openReactionDetails(msgId, anchor);
    }
    function openComposerMore(anchor: Item): void {
        popups.openComposerMore(anchor);
    }
    function openQuickMessage(): void {
        popups.openQuickMessage();
    }
    function openDrawing(): void {
        const blank = ZaloClient.mediaSaver.blankDrawing();
        if (blank === "") {
            ZaloClient.showNotice(I18n.t("Không tạo được khung vẽ.", "Couldn't create a drawing canvas."));
            return;
        }
        ImageViewerState.openDrawing(blank);
    }
    function openReminder(): void {
        popups.openReminder();
    }
    function openMessageMenu(item: Item, msg: var, mx: real, my: real): void {
        popups.openMessageMenu(item, msg, mx, my);
    }
    function openPinDetail(topicId: string): void {
        popups.openPinDetail(topicId);
    }

    property alias draftConvId: composerBox.draftConvId
    property string touchActionMsgId: ""
    MessageSelection {
        id: selection
    }
    Timer {
        id: scrollAnchorTimer
        interval: 400
        onTriggered: if (scrollPolicy.settled()) root.saveScrollAnchor(ZaloClient.currentConversationId)
    }
    function saveScrollAnchor(convId: string): void {
        if (convId === "") return;
        if (messageList.stickToBottom || messageList.distanceToEnd < 48) {
            ZaloClient.setScrollAnchor(convId, "");
            return;
        }
        const idx = messageList.indexAt(20, messageList.contentY + messageList.topMargin + 4);
        const item = idx >= 0 ? (messageList.itemAtIndex(idx) as ChatMessageRow) : null;
        if (item && item.msgId) ZaloClient.setScrollAnchor(convId, item.msgId);
    }
    Connections {
        target: messageList
        function onViewportYChanged(): void {
            if (!messageList.ZScroll.scrolling && scrollPolicy.scrollIdle()) {
                scrollAnchorTimer.restart();
            }
        }
    }
    property string flashMsgId: ""
    property var viewerMediaItems: null
    ChatRevealFlow {
        id: reveal
        model: ZaloClient.messageModel
        onRequested: function(msgId: string): void { ZaloClient.requestReveal(msgId); }
        onNextReactionNeeded: root.revealNextReaction()
        onEndRequested: messageList.scrollToEnd()
        onMissing: ZaloClient.showNotice(I18n.t("Tin nhắn này không có trong lịch sử đã lưu trên máy.",
                                                "This message is not in the history stored on this device."))
        onShown: function(row: int, msgId: string, kind: int, after: int): void {
            if (kind === ChatRevealFlow.Found) root.foundMsgId = msgId;
            root.revealAndFlash(row, msgId);
            if (after === ChatRevealFlow.ClosePin) popups.closePinDetail();
            if (after !== ChatRevealFlow.Stay) pinBar.expanded = false;
        }
    }
    function jumpToMessage(msgId: string, cliMsgId: string, after: int): void {
        reveal.start(ChatRevealFlow.Jump, msgId, cliMsgId, after);
    }
    function flashMessage(msgId: string): void {
        root.flashMsgId = "";
        root.flashMsgId = msgId;
        flashTimer.restart();
    }
    Timer { id: flashTimer; interval: 900; onTriggered: root.flashMsgId = "" }
    property string foundMsgId: ""
    Timer { id: revealSearchTimer; property string msgId: ""; interval: 0; onTriggered: reveal.start(ChatRevealFlow.Found, msgId) }

    function revealOverlayTop(): real {
        return (pinBar.visible ? pinBar.height : 0) + (root.showInChatSearch ? 42 + 12 : 0) + 12;
    }
    function revealMessageAtRow(row: int): void {
        const valid = row >= 0 && row < messageList.count;
        scrollPolicy.beginReveal(valid ? row : -1);
        if (!valid) return;
        if (!messageList.itemAtIndex(row)) messageList.positionViewAtIndex(row, ListView.Center);
        root.placeRevealedRow(row);
    }
    function placeRevealedRow(row: int): void {
        const item = messageList.itemAtIndex(row);
        if (!item) return;
        messageList.contentY = scrollPolicy.revealContentY(item.y, item.height, root.revealOverlayTop());
    }

    function goToNextUnreadReaction(): void {
        reveal.beginReactionWalk();
    }
    function revealNextReaction(): void {
        root.revealReaction(ZaloClient.reactionBoard.nextUnreadId());
    }
    function revealReaction(msgId: string): void {
        if (msgId === "") return;
        reveal.start(ChatRevealFlow.Reaction, msgId);
        ZaloClient.reactionBoard.markSeen(msgId);
    }
    Connections {
        target: ZaloClient.messageSearch
        function onCountChanged(): void {
            if (ZaloClient.messageSearch.count === 0) root.foundMsgId = "";
        }
    }
    Connections {
        target: ZaloClient
        function onReactionJumpRequested(msgId: string): void {
            reveal.start(ChatRevealFlow.ReactionJump, msgId);
            ZaloClient.reactionBoard.markSeen(msgId);
        }
    }

    function jumpToBottom(): void {
        messageList.scrollToEnd();
        scrollPolicy.clearNewBelow();
    }

    Component.onCompleted: {
        ZaloClient.screenshot.registerChatItem(root);
        if (ZaloClient.currentConversationId !== "") composerBox.loadDraft();
        draftAttachments.drainPending();
    }

    onVisibleChanged: {
        if (visible) draftAttachments.drainPending();
    }

    Component.onDestruction: {
        ZaloClient.screenshot.registerChatItem(null);
        composerBox.flushDraft();
        draftAttachments.park(root.draftConvId);
    }

    ChatDraftAttachments {
        id: draftAttachments
    }

    function fileUrlText(u: url): string {
        return "" + u;
    }

    function stepReplyId(direction: int): string {
        return ZaloClient.stepReplyTarget(direction);
    }

    function copiedText(): string {
        return ZaloClient.copyMessages(selection.selectedIds);
    }

    function sendPhoneCard(): void {
        if (ZaloClient.suggestions.sendPhoneCard()) composerBox.input.clear();
        composerBox.focusInput();
    }

    Connections {
        target: ImageViewerState
        function onDrawingReady(filePath: string): void {
            draftAttachments.putFile(filePath, ImageViewerState.draftUrl);
        }
    }

    function mediaItemsOf(): var {
        return ZaloClient.messageModel.mediaItems();
    }
    function openViewer(msgId: string): void {
        root.viewerMediaItems = root.mediaItemsOf();
        const idx = ZaloClient.messageModel.mediaIndexOf(msgId);
        const start = Math.max(0, idx);
        ImageViewerState.show(root.viewerMediaItems, start);
    }

    Shortcut {
        sequences: ZaloClient.shortcuts.keySequences("chat.find")
        enabled: root.visible
        onActivated: root.openSearch()
    }
    function revealAndFlash(row: int, msgId: string): void {
        root.revealMessageAtRow(row);
        root.flashMessage(msgId);
    }
    function stepReply(direction: int): void {
        const id = root.stepReplyId(direction);
        reveal.showReply(id, direction);
        composerBox.focusInput();
    }
    Shortcut {
        sequences: ZaloClient.shortcuts.keySequences("composer.replyPrevious")
        enabled: root.visible && composerBox.visible && !UiWindow.anyModalOpen
        onActivated: root.stepReply(-1)
    }
    Shortcut {
        sequences: ZaloClient.shortcuts.keySequences("composer.replyNext")
        enabled: root.visible && composerBox.visible && !UiWindow.anyModalOpen && ZaloClient.replyTarget.id !== undefined
        onActivated: root.stepReply(1)
    }
    readonly property bool callShortcutsLive: root.visible && ZaloClient.currentConversationCanCall && ZaloClient.calls.phase === ""
                                              && !UiWindow.anyModalOpen && !ImageViewerState.open && !ZaloClient.appLock.locked
    Shortcut {
        sequences: ZaloClient.shortcuts.keySequences("call.startVoice")
        enabled: root.callShortcutsLive && !ZaloClient.currentConversationIsGroup
        onActivated: ZaloClient.startVoiceCall()
    }
    Shortcut {
        sequences: ZaloClient.shortcuts.keySequences("call.startVideo")
        enabled: root.callShortcutsLive
        onActivated: {
            if (ZaloClient.currentConversationIsGroup) ZaloClient.ui.openGroupCallPicker(ZaloClient.currentConversationId);
            else ZaloClient.startVideoCall();
        }
    }
    Shortcut {
        sequence: "Esc"
        enabled: root.visible && !UiWindow.anyModalOpen && !ImageViewerState.open
                 && !(ZaloClient.calls.capture.screenPickerOpen)
                 && (selection.selectionMode || root.showInChatSearch || ZaloClient.replyTarget.id !== undefined)
        onActivated: root.handleEscape()
    }
    Connections {
        target: ZaloClient
        function onRevealRequested(msgId: string): void { revealSearchTimer.msgId = msgId; revealSearchTimer.restart(); }
        function onRevealFinished(msgId: string, outcome: int): void { reveal.finish(msgId); }
        function onSwipeBackRequested(): void { root.compactBack(); }
        function onCurrentConversationChanged(): void {
            root.foundMsgId = "";
            if (ZaloClient.currentConversationId !== "" && ZaloClient.currentConversationId === root.draftConvId) return;
            root.closeSearch();
            switchSource.source = ZaloClient.chatController.switchConversation(root.draftConvId, composerBox.input.text, selection,
                                                                               composerBox.suggestions, draftAttachments.rows);
            composerBox.loadDraft();
            pinBar.expanded = false;
            scrollPolicy.openConversation(switchSource.scrollRow);
        }
        function onClipboardAttachmentsReady(items: var): void {
            draftAttachments.addRows(items);
        }
    }

    RowLayout {
        anchors.fill: parent
        spacing: 0

        ColumnLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 0

            ChatHeaderBar {
                id: chatHeaderBar
                Layout.fillWidth: true
                Layout.preferredHeight: Theme.dp(56)
                docsOpen: root.docsMode
                onDocsToggleRequested: {
                    if (!root.docsView && root.showInChatSearch) root.closeSearch();
                    root.docsView = !root.docsView;
                }
                compactWindow: root.compactWindow
                headerOverflow: root.headerOverflow
                headerSearchOverflow: root.headerSearchOverflow
                searchOpen: root.showInChatSearch
                onHeaderTargetRequested: root.openHeaderTarget()
                onSearchToggled: root.showInChatSearch && !root.docsMode ? root.closeSearch() : root.openSearch()
                onMoreRequested: function(anchor: Item): void { popups.openHeaderMore(anchor); }
            }

            Loader {
                id: searchBarLoader
                Layout.fillWidth: true
                Layout.preferredHeight: searchBarLoader.active ? Theme.dp(42) : 0
                active: root.showInChatSearch
                visible: searchBarLoader.active
                onLoaded: {
                    const bar = searchBarLoader.item as ChatSearchBar;
                    if (bar === null) return;
                    bar.hits = root.searchHits;
                    bar.cursor = root.searchCursor;
                    if (root.focusSearchPending) {
                        root.focusSearchPending = false;
                        bar.focusInput();
                    }
                }
                sourceComponent: ChatSearchBar {
                    id: loadedSearchBar
                    availableHeight: root.height
                    onHitsChanged: root.searchHits = loadedSearchBar.hits
                    onCursorChanged: root.searchCursor = loadedSearchBar.cursor
                    onHitRequested: root.showSearchHit()
                    onCloseRequested: root.closeSearch()
                }
            }

        Loader {
            Layout.fillWidth: true
            active: ZaloClient.settings.antiPeeking
            visible: active
            sourceComponent: ChatNoticeBar {
                id: antiPeekingBar
                readonly property string shortcutKey: ZaloClient.primaryShortcutKey("privacy.antiPeeking") || "Ctrl+Shift+H"
                objectName: "antiPeekingBar"
                implicitHeight: Theme.dp(32)
                color: Theme.zaloBlueLight
                iconName: "eye_off"
                iconColor: Theme.zaloBlueTonalText
                text: I18n.t("Đang bật chống nhìn lén · rê chuột vào tin nhắn để xem (%1 để tắt)",
                             "Anti-peeking is on · hover a message to read it (%1 to turn off)").arg(antiPeekingBar.shortcutKey)
                textColor: Theme.zaloBlueTonalText
                actionText: I18n.t("Tắt", "Turn off")
                onTriggered: ZaloClient.settings.antiPeeking = false
            }
        }

        Loader {
            Layout.fillWidth: true
            active: ZaloClient.currentConversationIsGroup && ZaloClient.currentGroupPendingCount > 0
            visible: active
            sourceComponent: ChatNoticeBar {
                objectName: "pendingJoinBanner"
                implicitHeight: Theme.dp(36)
                bottomInset: 1
                iconName: "user_add"
                iconColor: Theme.zaloBlue
                text: I18n.t("%1 người đang chờ phê duyệt", "%1 people waiting for approval").arg(ZaloClient.currentGroupPendingCount)
                actionText: I18n.t("Xem", "View")
                actionName: "pendingJoinReviewLink"
                onTriggered: ZaloClient.groupAdmin.openManage(ZaloClient.currentConversationId, "pending")
            }
        }

        Item {
            id: chatBodyArea
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true

            ColumnLayout {
                id: chatLoadingCenter
                anchors.centerIn: parent
                visible: messageList.count === 0 && (ZaloClient.isLoadingHistory || ZaloClient.isSyncing)
                spacing: Theme.dp(10)
                ZBusyIndicator {
                    Layout.alignment: Qt.AlignHCenter
                    width: Theme.dp(26)
                    height: Theme.dp(26)
                    running: chatLoadingCenter.visible
                }
                ZText {
                    Layout.alignment: Qt.AlignHCenter
                    text: I18n.t("Đang tải tin nhắn…", "Loading messages…")
                    font.pixelSize: Theme.fontSmall
                    color: ThemeManager.secondaryTextColor
                }
            }

            Loader {
                id: emptyStateLoader
                readonly property bool wanted: messageList.count === 0 && !ZaloClient.isLoadingHistory && !ZaloClient.isSyncing
                active: false
                anchors.centerIn: chatBodyArea
                width: Math.min(chatBodyArea.width - 40, 360)
                onWantedChanged: if (!emptyStateLoader.wanted) emptyStateLoader.active = false
                sourceComponent: ChatEmptyState {
                    nameMaxWidth: root.width - Theme.dp(48)
                    onHelloRequested: ZaloClient.sendMessage("👋 Xin chào!")
                }
                Timer {
                    interval: 120
                    running: emptyStateLoader.wanted
                    onTriggered: emptyStateLoader.active = true
                }
            }

            ChatDropArea {
                onFilesDropped: function(urls: var): void {
                    draftAttachments.addFiles(urls);
                }
                onTextDropped: function(content: string): void {
                    composerBox.insertText(content);
                }
                onDropFinished: {
                    composerBox.focusInput();
                }
            }

            Loader {
                anchors.fill: parent
                active: ZaloClient.settings.chatBackgroundMode !== "none" && ZaloClient.currentConversationBackground !== ""
                visible: active
                sourceComponent: Component {
                    ChatBackgroundLayers {}
                }
            }

            ChatJumpButtons {
                messageCount: messageList.count
                listHeight: messageList.height
                distanceToEnd: messageList.distanceToEnd
                newBelow: scrollPolicy.newBelow
                onJumpToBottomRequested: root.jumpToBottom()
                onMentionJumpRequested: function(msgId: string): void {
                    root.jumpToMessage(msgId, "", ChatRevealFlow.Stay);
                }
                onReactionJumpRequested: root.goToNextUnreadReaction()
            }

            ChatPinBar {
                id: pinBar
                parent: messageList.parent
                z: 11
                anchors.top: messageList.top
                anchors.left: messageList.left
                anchors.right: messageList.right
                onDetailRequested: function(topicId: string): void { root.openPinDetail(topicId); }
                onMenuRequested: function(topic: var, anchor: Item): void { popups.openPinMenu(topic, 0, anchor); }
            }

            Loader {
                id: pinOverlayLoader
                parent: messageList.parent
                z: 12
                anchors.fill: messageList
                active: pinBar.visible && pinBar.expanded
                focus: pinOverlayLoader.active
                sourceComponent: ChatPinOverlay {
                    onCollapseRequested: pinBar.expanded = false
                    onPinActivated: function(pinId: string): void { root.openPinDetail(pinId); }
                    onPinMenuRequested: function(topic: var, index: int, anchor: Item): void { popups.openPinMenu(topic, index, anchor); }
                }
            }

            Rectangle {
                id: floatingDatePill
                objectName: "floatingDatePill"
                readonly property string label: scrollPolicy.dateLabel
                readonly property bool shown: scrollPolicy.dateShown
                z: 5
                anchors.top: messageList.top
                anchors.topMargin: pinBar.visible ? Theme.dp(56) + Theme.dp(8) : Theme.dp(8)
                anchors.horizontalCenter: messageList.horizontalCenter
                width: floatingDateText.implicitWidth + 20
                height: Theme.dp(22)
                radius: Theme.dp(10)
                color: Theme.timestampPill
                opacity: shown ? 1 : 0
                visible: opacity > 0 && label !== ""
                Behavior on opacity { NumberAnimation { duration: 180 } }

                ZText {
                    id: floatingDateText
                    anchors.centerIn: parent
                    text: floatingDatePill.label
                    color: "#FFFFFF"
                    font.pixelSize: Theme.fontSmall
                }

                Timer {
                    id: floatingDateTimer
                    interval: 1200
                    onTriggered: scrollPolicy.hideDate()
                }
            }

            ListView {
                id: messageList
                visible: !root.docsMode
                objectName: "messageList"
                activeFocusOnTab: true
                anchors.fill: parent
                clip: true
                TapHandler {
                    id: listTap
                    gesturePolicy: TapHandler.ReleaseWithinBounds
                    onTapped: {
                        if (listTap.tapCount === 1) messageList.dropTextSelection();
                        else messageList.forceActiveFocus();
                    }
                }
                function dropTextSelection(): void {
                    messageList.forceActiveFocus();
                    messageList.contentItem.forceActiveFocus();
                }
                model: ZaloClient.messageModel
                reuseItems: false
                highlightFollowsCurrentItem: false
                cacheBuffer: Math.round(Math.max(Theme.dp(600), height * 0.75))
                readonly property real viewportY: Math.floor(contentY / 120) * 120
                spacing: 0
                topMargin: pinBar.visible ? Theme.dp(16) + Theme.dp(56) : Theme.dp(16)
                bottomMargin: 5

                function scrollMessagesBy(deltaY: real): void {
                    if (messageList.count <= 0) return;
                    const nextY = scrollPolicy.scrolledY(deltaY);
                    messageList.contentY = nextY;
                    scrollPolicy.noteUserScroll(nextY);
                    if (deltaY < 0 && nextY <= messageList.originY + Theme.dp(80)) ZaloClient.loadOlderMessages();
                }
                Keys.onUpPressed: function(event: KeyEvent): void { messageList.scrollMessagesBy(-Theme.dp(64)); event.accepted = true; }
                Keys.onDownPressed: function(event: KeyEvent): void { messageList.scrollMessagesBy(Theme.dp(64)); event.accepted = true; }
                Keys.onPressed: function(event: KeyEvent): void {
                    const page = Math.max(Theme.dp(120), messageList.height * 0.85);
                    if (event.key === Qt.Key_PageUp) {
                        messageList.scrollMessagesBy(-page);
                        event.accepted = true;
                    } else if (event.key === Qt.Key_PageDown) {
                        messageList.scrollMessagesBy(page);
                        event.accepted = true;
                    } else if (event.key === Qt.Key_Home) {
                        messageList.scrollMessagesBy(-(messageList.contentHeight + messageList.height));
                        event.accepted = true;
                    } else if (event.key === Qt.Key_End) {
                        root.jumpToBottom();
                        event.accepted = true;
                    } else if ((event.key === Qt.Key_Return || event.key === Qt.Key_Enter) && composerBox.visible) {
                        composerBox.focusInput();
                        event.accepted = true;
                    } else if (event.key === Qt.Key_Left && event.modifiers === Qt.NoModifier && !UiWindow.isChatFocused) {
                        root.focusSidebarRequested();
                        event.accepted = true;
                    } else if (event.key === Qt.Key_Escape && !UiWindow.isChatFocused) {
                        if (!root.handleEscape()) root.focusSidebarRequested();
                        event.accepted = true;
                    } else if (composerBox.visible && event.text !== "" && event.text >= " "
                               && (event.modifiers & (Qt.ControlModifier | Qt.AltModifier | Qt.MetaModifier)) === 0) {
                        composerBox.focusInput();
                        composerBox.insertText(event.text);
                        event.accepted = true;
                    }
                }

                ZScroll.smooth: true
                ZScroll.vertical: ZScrollBar {
                    objectName: "messageScrollBar"
                    policy: ZScroll.AsNeeded
                }

                add: Transition {
                    NumberAnimation { property: "opacity"; from: 0.0; to: 1.0; duration: 150; easing.type: Easing.OutQuad }
                }

                function scrollToEnd(): void {
                    scrollPolicy.beginAutoScroll();
                    messageList.positionViewAtEnd();
                    messageList.contentY = scrollPolicy.endTargetY(messageList.contentY);
                    scrollPolicy.endAutoScroll();
                }

                readonly property bool stickToBottom: scrollPolicy.stickToBottom
                readonly property real distanceToEnd: Math.max(0, originY + contentHeight + bottomMargin - height - contentY)
                function refreshFloatingDate(): void {
                    if (!scrollPolicy.scrollIdle() || messageList.count === 0) return;
                    root.updateFloatingDate(messageList.distanceToEnd);
                }
                onViewportYChanged: messageList.refreshFloatingDate()
                ZScroll.onScrollEnded: {
                    messageList.refreshFloatingDate();
                    scrollAnchorTimer.restart();
                }
                Connections {
                    target: ZaloClient.messageModel
                    function onIncomingAppended(count: int): void {
                        scrollPolicy.noteIncoming(count);
                    }
                    function onOutgoingAppended(): void {
                        root.jumpToBottom();
                        stickyFollowTimer.restart();
                    }
                    function onUnreadMarkerChanged(row: int): void {
                        const scrollRow = scrollPolicy.markerScrollRow(row);
                        if (scrollRow < 0) return;
                        markerScrollTimer.row = scrollRow;
                        markerScrollTimer.restart();
                    }
                    function onModelAboutToBeReset(): void {
                        root.saveScrollAnchor(root.draftConvId);
                        scrollPolicy.beginReset();
                    }
                    function onModelReset(): void {
                        resettingClearTimer.restart();
                        const added = scrollPolicy.rowAfterReset();
                        if (added < 0) return;
                        resetScrollTimer.row = added;
                        resetScrollTimer.restart();
                    }
                }

                header: Item {
                    width: messageList.width
                    height: ZaloClient.isLoadingHistory ? Theme.dp(36) : 0
                    ZBusyIndicator {
                        anchors.centerIn: parent
                        width: Theme.dp(24)
                        height: Theme.dp(24)
                        visible: ZaloClient.isLoadingHistory
                        running: visible && root.visible && UiWindow.showing
                    }
                }

                delegate: ChatMessageRow {
                    listWidth: messageList.width
                    viewportY: messageList.viewportY
                    viewportHeight: messageList.height
                    scrolling: messageList.ZScroll.scrolling
                    selectionMode: selection.selectionMode
                    selected: selection.selectionMode && selection.contains(msgId)
                    onSelectionToggled: function(id: string): void { selection.toggle(id); }
                    searchFocusId: root.searchFocusId !== "" ? root.searchFocusId : root.foundMsgId
                    flashMsgId: root.flashMsgId
                    touchActionMsgId: root.touchActionMsgId
                    onTouchActionRequested: function(touchMsgId: string): void { root.touchActionMsgId = touchMsgId; }
                    onFocusComposerRequested: composerBox.focusInput()
                    onTextClicked: messageList.dropTextSelection()
                    onOpenMessageMenuRequested: function(item: Item, msg: var, mx: real, my: real): void { root.openMessageMenu(item, msg, mx, my); }
                    onOpenMapPickerRequested: function(anchor: Item, lat: real, lng: real, label: string, fallbackHref: string): void { popups.openMapPicker(anchor, lat, lng, label, fallbackHref); }
                    onOpenReactionDetailsRequested: function(msgId: string, anchor: Item): void { root.openReactionDetails(msgId, anchor); }
                    onOpenSeenDetailsRequested: function(uids: var): void { popups.openSeenDetails(uids); }
                    onOpenViewerRequested: function(msgId: string): void { root.openViewer(msgId); }
                    onJumpToMessageRequested: function(msgId: string, cliMsgId: string): void { root.jumpToMessage(msgId, cliMsgId, ChatRevealFlow.Stay); }
                }
            }

            MouseArea {
                id: messagePickArea
                objectName: "messagePickArea"
                property string pressedId: ""
                visible: messageList.visible
                anchors.fill: messageList
                anchors.rightMargin: Theme.dp(14)
                acceptedButtons: Qt.LeftButton
                onPressed: function(mouse: MouseEvent): void {
                    const ranged = (mouse.modifiers & Qt.ShiftModifier) !== 0;
                    const row = ranged || (mouse.modifiers & Qt.ControlModifier) !== 0
                                ? messageList.itemAt(mouse.x, mouse.y + messageList.contentY) as ChatMessageRow : null;
                    mouse.accepted = row !== null && !(ranged && row.selectingText) && selection.canPick(row.msgId);
                    messagePickArea.pressedId = mouse.accepted ? row.msgId : "";
                }
                onClicked: function(mouse: MouseEvent): void {
                    messageList.forceActiveFocus();
                    if ((mouse.modifiers & Qt.ShiftModifier) !== 0) selection.selectRangeTo(messagePickArea.pressedId);
                    else selection.toggle(messagePickArea.pressedId);
                }
            }

            ChatTypingPill {
                anchors.left: chatBodyArea.left
                anchors.bottom: chatBodyArea.bottom
                anchors.leftMargin: 16
                anchors.bottomMargin: 3
                z: 10
            }

        }

        Loader {
            Layout.fillWidth: true
            active: ZaloClient.scheduledMessages.length > 0
            visible: active
            sourceComponent: ChatScheduledStrip {}
        }

        Loader {
            Layout.fillWidth: true
            active: ZaloClient.replyTarget.id !== undefined
            visible: active
            sourceComponent: ChatReplyBar {
                onJumpRequested: {
                    if (ZaloClient.replyTarget.id)
                        root.jumpToMessage(ZaloClient.replyTarget.id, "", ChatRevealFlow.Stay);
                }
                onCancelRequested: ZaloClient.clearReplyTarget()
            }
        }

        Loader {
            Layout.fillWidth: true
            active: draftAttachments.count > 0 && ZaloClient.composerLockReason === ""
            visible: active
            sourceComponent: ChatDraftAttachmentsBar {
                rows: draftAttachments.rows
                count: draftAttachments.count
                onRemoveRequested: function(index: int): void { draftAttachments.removeAt(index); }
                onViewRequested: function(url: string): void { ImageViewerState.showDraft(url); }
                onClearRequested: draftAttachments.clear()
            }
        }

        Loader {
            Layout.fillWidth: true
            active: ZaloClient.currentConversationBlocked && ZaloClient.composerLockReason === ""
            visible: active
            sourceComponent: ChatNoticeBar {
                objectName: "blockedBanner"
                color: ThemeManager.hoverColor
                iconName: "block"
                text: I18n.t("Bạn đã chặn người này. Người này sẽ không thể trả lời tin nhắn của bạn",
                             "You blocked this person. They can't reply to your messages")
                actionText: I18n.t("Bỏ chặn", "Unblock")
                actionVariant: "secondary"
                onTriggered: ZaloClient.blockList.unblock(ZaloClient.currentConversationId)
            }
        }

        Loader {
            Layout.fillWidth: true
            active: ZaloClient.composerLockReason !== ""
            visible: active
            sourceComponent: ChatNoticeBar {
                objectName: "composerLockBar"
                implicitHeight: 64
                iconName: "lock"
                text: ZaloClient.composerLockReason
                textColor: ThemeManager.secondaryTextColor
                actionText: ZaloClient.composerLockDeletable ? I18n.t("Xóa trò chuyện", "Delete conversation") : ""
                actionVariant: "danger"
                onTriggered: ZaloClient.removal.deleteConversationWithUndo(ZaloClient.currentConversationId)
            }
        }

        Loader {
            active: selection.selectionMode
            visible: active
            Layout.fillWidth: true
            Layout.preferredHeight: Theme.dp(56)
            sourceComponent: ChatSelectionBar {
                selectedCount: selection.count
                onExitRequested: selection.exit()
                onCopyRequested: {
                    if (root.copiedText() !== "") ZaloClient.showNotice(I18n.t("Đã sao chép", "Copied"));
                    selection.exit();
                }
                onForwardRequested: {
                    ZaloClient.openForwardModalMulti(selection.selectedIds);
                    selection.exit();
                }
                onSaveRequested: { if (ZaloClient.mediaSaver.saveMessages(selection.selectedIds)) selection.exit(); }
                onDeleteRequested: popups.openDeleteSelected()
            }
        }

        Loader {
            Layout.fillWidth: true
            active: ZaloClient.suggestions.stickers.length > 0 && ZaloClient.composerLockReason === "" && !selection.selectionMode
            visible: active
            sourceComponent: ChatStickerSuggestStrip {
                suggestions: ZaloClient.suggestions.stickers
                active: true
                onStickerPicked: function(sticker: var): void {
                    ZaloClient.stickers.send(sticker);
                    composerBox.focusInput();
                }
            }
        }

        Loader {
            active: ZaloClient.suggestions.phoneCardUid !== "" && ZaloClient.composerLockReason === "" && !selection.selectionMode
            visible: active
            Layout.fillWidth: true
            Layout.preferredHeight: Theme.dp(48)
            sourceComponent: ChatPhoneCardSuggest {
                onSendRequested: root.sendPhoneCard()
            }
        }

        ChatComposerBox {
            id: composerBox
            visible: ZaloClient.composerLockReason === "" && !selection.selectionMode
            Layout.fillWidth: true
            drafts: draftAttachments
            areaHeight: root.height
            moreMenuOpen: popups.composerMoreOpened
            toolsRow: Component {
                ChatComposerToolbar {
                    overflow: root.composerOverflow
                    formattingActive: composerBox.formattingActive
                    moreMenuOpen: composerBox.moreMenuOpen
                    onImageRequested: imageFileDialog.open()
                    onFileRequested: documentFileDialog.open()
                    onReminderRequested: root.openReminder()
                    onNoteRequested: popups.openCreateNote()
                    onQuickMessageRequested: root.openQuickMessage()
                    onDoodleRequested: root.openDrawing()
                    onFormattingToggled: composerBox.formattingActive = !composerBox.formattingActive
                    onMoreRequested: function(anchor: Item): void { root.openComposerMore(anchor); }
                }
            }
            onFormattingActiveChanged: {
                if (messageList.stickToBottom || messageList.distanceToEnd < 48) followEndTimer.restart();
            }
            onMoreRequested: function(anchor: Item): void { root.openComposerMore(anchor); }
            onCloseMoreRequested: popups.closeComposerMore()
            onAttachHoveredChanged: {
                // Touch: a press reports "hovered" and the release clears it, so
                // hover must never open or close the attach menu on mobile.
                if (mainWindow.isMobile) return;
                if (!composerBox.attachHovered) popups.closeComposerMoreSoon();
            }
            onEmojiRequested: {
                // Touch has no hover to close with, so the same button toggles.
                if (mainWindow.isMobile && root.emojiPickerOpen) {
                    root.closeEmojiPicker();
                    return;
                }
                root.openEmojiPicker(0);
            }
            onEmojiHoveredChanged: {
                if (mainWindow.isMobile) return;
                if (composerBox.emojiHovered && !root.emojiPickerOpen) root.openEmojiPicker(0);
                else if (!composerBox.emojiHovered && root.emojiPickerOpen) emojiLeaveTimer.restart();
            }
            onFormatMenuRequested: function(kind: string, anchor: Item): void {
                if (kind === "size") popups.openFormatPopup(popups.fontSizeMenu(), anchor);
                else popups.openFormatPopup(popups.textColorMenu(), anchor);
            }
            onListPageRequested: function(direction: int): void {
                messageList.scrollMessagesBy(direction * Math.max(Theme.dp(120), messageList.height * 0.85));
            }
            onListFocusRequested: function(event: KeyEvent): void {
                event.accepted = messageList.visible;
                if (!messageList.visible) return;
                messageList.forceActiveFocus();
                messageList.scrollMessagesBy(-Theme.dp(64));
            }
            onEscapePressed: function(event: KeyEvent): void {
                if (root.handleEscape()) {
                    event.accepted = true;
                    return;
                }
                if (!UiWindow.isChatFocused) {
                    root.focusSidebarRequested();
                    event.accepted = true;
                    return;
                }
                event.accepted = false;
            }
        }
    }

    Item {
        id: infoSlot
        objectName: "conversationInfoSlot"
        visible: ZaloClient.ui.showConversationInfo && !root.infoOverlay
        Layout.fillHeight: true
        Layout.preferredWidth: visible ? root.infoPanelWidth : 0
    }
    }

    Loader {
        id: docsLoader
        active: root.docsMode
        visible: active
        z: 4
        anchors.top: root.top
        anchors.topMargin: Theme.dp(56)
        anchors.bottom: root.bottom
        anchors.left: root.left
        anchors.right: root.right
        anchors.rightMargin: infoSlot.visible ? infoSlot.width : 0
        source: active ? Qt.resolvedUrl("../sidebar/CloudView.qml") : ""
    }

    Connections {
        target: docsLoader.item
        ignoreUnknownSignals: true
        function onMessageRequested(): void { root.docsView = false; }
    }

    Connections {
        target: ZaloClient
        function onCurrentConversationChanged(): void { root.docsView = false; }
    }

    Rectangle {
        anchors.fill: parent
        visible: root.infoOverlay
        color: "#40000000"
        z: 40
        MouseArea {
            anchors.fill: parent
            onClicked: ZaloClient.ui.showConversationInfo = false
        }
    }

    Loader {
        id: conversationInfoLoader
        objectName: "conversationInfoLoader"
        active: ZaloClient.ui.showConversationInfo
        visible: active
        anchors.top: root.top
        anchors.bottom: root.bottom
        anchors.right: root.right
        width: root.infoPanelWidth
        z: 41
        source: active ? Qt.resolvedUrl("ConversationInfoPanel.qml") : ""
        onLoaded: if (item) item.objectName = "conversationInfoPanel"
    }

    property bool emojiPickerOpen: false
    property int emojiPickerTab: 0
    property bool emojiPopupHovered: false
    property EmojiPickerPopup activeEmojiPicker: null
    function openEmojiPicker(tab: int): void {
        root.emojiPickerTab = tab;
        if (root.emojiPickerOpen && root.activeEmojiPicker !== null) {
            root.activeEmojiPicker.tab = tab;
            root.preparePickerTab(tab);
            return;
        }
        root.emojiPickerOpen = true;
    }
    function preparePickerTab(tab: int): void {
        if (tab === 1) ZaloClient.stickers.load();
        else if (tab === 2 && ZaloClient.gifs.results.length === 0) ZaloClient.gifs.search("");
    }
    function emojiSearchFocused(): bool {
        return root.activeEmojiPicker !== null ? root.activeEmojiPicker.searchFocused : false;
    }
    function closeEmojiPicker(): void {
        root.emojiPickerOpen = false;
    }
    Timer {
        id: emojiLeaveTimer
        interval: 220
        onTriggered: if (!mainWindow.isMobile && !composerBox.emojiHovered && !root.emojiPopupHovered && !root.emojiSearchFocused()) root.closeEmojiPicker()
    }
    Connections {
        target: ZaloClient
        function onUserInputReceived(): void {
            // Desktop: close the hover-opened picker once the user types in the
            // composer. On mobile the picker is explicitly opened and typing in
            // its own search bar must not dismiss it.
            if (mainWindow.isMobile) return;
            if (root.emojiPickerOpen && !root.emojiSearchFocused()
                    && !(root.activeEmojiPicker !== null && root.emojiPopupHovered)) root.closeEmojiPicker();
        }
    }
    Loader {
        id: emojiPopupLoader
        active: root.emojiPickerOpen
        sourceComponent: ZPopup {
            id: emojiPopup
            parent: root
            x: root.chatColumnWidth - width - Theme.menuGap
            y: Math.max(16, root.itemTopInRoot(composerBox) - height - Theme.menuGap)
            width: Math.min(Theme.dp(380), root.chatColumnWidth - 32)
            height: Math.min(root.height - 32, Theme.dp(420))
            padding: 0
            // Android synthesizes Escape when the IME opens (focusing the search
            // bar); CloseOnEscape would instantly close the picker, so drop it on
            // mobile — outside presses still dismiss it.
            closePolicy: mainWindow.isMobile ? ZPopupBase.CloseOnPressOutside
                                             : (ZPopupBase.CloseOnEscape | ZPopupBase.CloseOnPressOutside)
            Component.onCompleted: emojiPopup.open()
            onClosed: {
                root.emojiPopupHovered = false;
                root.activeEmojiPicker = null;
                root.emojiPickerOpen = false;
            }
            background: Item {}
            contentItem: EmojiPickerPopup {
                id: emojiPicker
                tab: root.emojiPickerTab
                HoverHandler {
                    id: emojiPickerHover
                    onHoveredChanged: {
                        root.emojiPopupHovered = emojiPickerHover.hovered;
                        if (!mainWindow.isMobile && !emojiPickerHover.hovered) emojiLeaveTimer.restart();
                    }
                }
                Component.onCompleted: {
                    root.activeEmojiPicker = emojiPicker;
                    root.preparePickerTab(root.emojiPickerTab);
                }
                Component.onDestruction: if (root.activeEmojiPicker === emojiPicker) root.activeEmojiPicker = null
                onEmojiSelected: function(emoji: string): void {
                    composerBox.insertEmoji(emoji);
                }
                onStickerSelected: function(sticker: var): void {
                    ZaloClient.stickers.send(sticker);
                    root.emojiPickerOpen = false;
                    composerBox.focusInput();
                }
                onGifSelected: function(url: string): void {
                    ZaloClient.sendGifFromUrl(url);
                    root.emojiPickerOpen = false;
                    composerBox.focusInput();
                }
            }
        }
    }

    ChatPopups {
        id: popups
        anchors.fill: root
        chatColumnWidth: root.chatColumnWidth
        headerSearchOverflow: root.headerSearchOverflow
        canAddMembers: chatHeaderBar.canAddMembers
        toolsOnTop: composerBox.toolsOnTop
        attachHovered: composerBox.attachHovered
        isFormattingActive: composerBox.formattingActive
        composerBox: composerBox
        input: composerBox.input
        selectedCount: selection.count
        onSearchRequested: root.openSearch()
        onAddToGroupsRequested: chatHeaderBar.openAddToGroups()
        onImageRequested: imageFileDialog.open()
        onFileRequested: documentFileDialog.open()
        onDrawingRequested: root.openDrawing()
        onFormattingToggleRequested: composerBox.formattingActive = !composerBox.formattingActive
        onStyleChosen: function(st: string): void { composerBox.runAction(st); }
        onJumpRequested: function(msgId: string, cliMsgId: string, after: int): void { root.jumpToMessage(msgId, cliMsgId, after); }
        onViewerRequested: function(msgId: string): void { root.openViewer(msgId); }
        onSelectionRequested: function(msgId: string): void { selection.enter(msgId); }
        onSaveImageRequested: function(url: string): void {
            root.savingUrl = url;
            saveImageDialog.currentFile = ZaloClient.mediaSaver.photoSaveUrl(url);
            saveImageDialog.open();
        }
        onSaveFileRequested: function(url: string, name: string): void {
            ZaloClient.mediaSaver.prepareSave(url, name);
        }
        onDeleteSelectedAccepted: {
            ZaloClient.removal.deleteMessagesForMe(selection.selectedIds);
            selection.exit();
        }
    }

    Connections {
        target: ZaloClient.mediaSaver
        function onSaveReady(url: string, name: string): void {
            root.savingUrl = url;
            saveFileDialog.currentFile = name !== "" ? ZaloClient.mediaSaver.fileSaveUrl(name)
                                                     : ZaloClient.mediaSaver.mediaSaveUrl(url);
            saveFileDialog.open();
        }
    }

    ZFilePicker {
        id: saveImageDialog
        title: I18n.t("Lưu ảnh", "Save picture")
        fileMode: ZFilePicker.SaveFile
        onAccepted: ZaloClient.mediaSaver.savePhoto(root.savingUrl, root.fileUrlText(selectedFile))
    }

    ZFilePicker {
        id: saveFileDialog
        title: I18n.t("Lưu tệp", "Save file")
        fileMode: ZFilePicker.SaveFile
        onAccepted: ZaloClient.mediaSaver.saveMedia(root.savingUrl, root.fileUrlText(selectedFile))
    }

    ZFilePicker {
        id: imageFileDialog
        title: I18n.t("Chọn hình ảnh để gửi", "Select photo to send")
        fileMode: ZFilePicker.OpenFiles
        nameFilters: [I18n.t("Hình ảnh (*.png *.jpg *.jpeg *.gif *.webp)", "Images (*.png *.jpg *.jpeg *.gif *.webp)"), I18n.t("Tất cả các tệp (*.*)", "All files (*.*)")]
        onAccepted: draftAttachments.addFiles(selectedFiles)
    }

    ZFilePicker {
        id: documentFileDialog
        title: I18n.t("Chọn tệp tin đính kèm", "Select document to attach")
        fileMode: ZFilePicker.OpenFiles
        nameFilters: [I18n.t("Tất cả các tệp (*.*)", "All files (*.*)")]
        onAccepted: draftAttachments.addFiles(selectedFiles)
    }

    Item {
        objectName: "compactBackArea"
        anchors.fill: parent
        z: 100
        // Desktop-only affordance (mouse back button). On Android this handler
        // fires for plain touch taps, instantly dismissing the conversation.
        enabled: !mainWindow.isMobile

        TapHandler {
            acceptedButtons: Qt.BackButton
            gesturePolicy: TapHandler.DragThreshold
            onTapped: root.compactBack()
        }
    }
}
