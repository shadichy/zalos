pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import QtQuick.Templates as T
import Zalos

Rectangle {
    id: root
    readonly property bool compactWindow: (Window.window ? Window.window.width : 1000) < Theme.dp(720)
    readonly property bool shortWindow: (Window.window ? Window.window.height : 800) < Theme.dp(600)
    readonly property bool windowShowing: UiWindow.showing
    objectName: "chatArea"
    color: ThemeManager.chatBackgroundColor
    signal focusSidebarRequested()
    function focusComposer(): void {
        msgInput.forceActiveFocus();
    }

    property bool showInChatSearch: false
    property bool isFormattingActive: false
    property bool isEditorExpanded: false
    onIsFormattingActiveChanged: {
        if (messageList.stickToBottom || messageList.distanceToEnd < 48) followEndTimer.restart();
    }
    onIsEditorExpandedChanged: {
        if (messageList.stickToBottom || messageList.distanceToEnd < 48) followEndTimer.restart();
    }
    Timer { id: followEndTimer; interval: 0; onTriggered: messageList.scrollToEnd() }
    property real floatingDateTs: -1
    function updateFloatingDate(distance: real): void {
        if (distance <= 48 || messageList.count === 0) {
            floatingDatePill.shown = false;
            return;
        }
        const viewTop = messageList.contentY + floatingDatePill.anchors.topMargin;
        const row = messageList.itemAt(messageList.width / 2, viewTop + floatingDatePill.height + 4) as ChatMessageRow;
        if (!row) return;
        const ts = row.ts || 0;
        if (ts !== root.floatingDateTs) {
            const label = TextUtils.dayLabel(ts, I18n.currentLanguage === "en");
            if (label === "") return;
            root.floatingDateTs = ts;
            floatingDatePill.label = label;
        }
        const separatorAtTop = row.dateSeparator && row.y >= viewTop - 8;
        floatingDatePill.shown = !separatorAtTop;
        floatingDateTimer.restart();
    }

    Timer { id: resettingClearTimer; interval: 0; onTriggered: messageList.resetting = false }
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
    readonly property int infoPanelWidth: root.compactWindow ? width : Math.min(Theme.dp(280), width)
    readonly property bool infoOverlay: ZaloClient.ui.showConversationInfo && (root.compactWindow || width < Theme.dp(620))
    readonly property real chatColumnWidth: width - (ZaloClient.ui.showConversationInfo && !root.infoOverlay ? root.infoPanelWidth : 0)
    readonly property bool headerSearchOverflow: root.chatColumnWidth < Theme.dp(420)
    readonly property bool headerOverflow: root.compactWindow || root.headerSearchOverflow
    readonly property bool composerOverflow: root.chatColumnWidth < Theme.dp(ZaloClient.currentConversationIsGroup ? 600 : 520)
    readonly property int composerLineHeight: Math.ceil(composerMetrics.height)
    readonly property real composerMinTextHeight: composerLineHeight * 2 + Theme.dp(16)
    readonly property real composerOneLineHeight: Math.round((composerLineHeight + Theme.dp(16)) * 1.1)
    readonly property bool composerCompact: ZaloClient.composerCompact
    readonly property bool hasComposerDraft: !TextUtils.isBlank(msgInput.text) || !TextUtils.isBlank(msgInput.preeditText) || draftAttachmentsModel.count > 0
    readonly property real composerMaxTextHeight: composerLineHeight * (root.shortWindow ? 4 : 8) + Theme.dp(16)
    TextMetrics {
        id: composerHintMetrics
        font.family: Theme.fontFamily
        font.pixelSize: Theme.fontSubtitle
        text: I18n.t("Nhấn Enter để gửi, Shift + Enter để xuống dòng", "Press Enter to send, Shift + Enter for new line")
    }
    FontMetrics { id: composerMetrics; font.family: Theme.fontFamily; font.pixelSize: Theme.fontSubtitle }
    property alias searchHits: chatSearchBar.hits
    property alias searchHitDetails: chatSearchBar.hitDetails
    property alias searchCursor: chatSearchBar.cursor
    readonly property string searchFocusId: chatSearchBar.focusId

    function showSearchHit(): void {
        const id = root.searchFocusId;
        if (id.length === 0 || !ZaloClient.revealMessage(id)) return;
        messageList.stickToBottom = false;
        root.revealMessageAtRow(ZaloClient.messageModel.rowOfMessage(id));
        root.flashMessage(id);
    }
    property string menuMessageId: ""
    property string menuMessageText: ""
    property bool menuMessageIsMine: false
    property string menuMessageType: ""
    property string menuMessageUrl: ""

    function openSearch(): void {
        root.foundMsgId = "";
        root.showInChatSearch = true;
        chatSearchBar.focusInput();
    }

    function closeSearch(): void {
        chatSearchBar.reset();
        root.showInChatSearch = false;
    }

    property int bankHintBin: 0
    property string bankHintName: ""
    property string bankHintNumber: ""
    property string bankHintHolder: ""

    BankHintsView {
        id: bankHints
        directory: ZaloClient.bankDirectory
    }

    function refreshBankHint(): void {
        const text = msgInput.text;
        root.bankHintNumber = "";
        if (!root.suggestSource.hasDigitRun(text, 6)) return;
        bankHints.text = text;
        if (bankHints.count === 0) return;
        const hint = bankHints.first;
        root.bankHintBin = hint.bin;
        root.bankHintName = hint.bankName;
        root.bankHintNumber = hint.accountNumber;
        root.bankHintHolder = hint.holderName;
    }

    function handleEscape(): bool {
        if (root.selectionMode) { root.exitSelection(); return true; }
        if (chatSearchBar.resultsOpen) { chatSearchBar.closeResults(); return true; }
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

    // Android synthesizes Escape when a touch is cancelled (keyboard opening,
    // edge gestures); never treat that as "back" there.
    Keys.onEscapePressed: (event) => { event.accepted = !mainWindow.isMobile && root.compactBack(); }

    property string reactionMsgId: ""
    readonly property list<var> emptyItems: []
    readonly property ReactionDetailView reactionView: ZaloClient.reactionDetailView(root.reactionMsgId)
    Binding { target: root.reactionView; property: "tab"; value: root.reactionTab }
    property string reactionTab: ""
    property ZPopup reactionPopupItem: null
    property ZPopup seenPopupItem: null
    property ChatMessageMenu messageMenuItem: null
    property ZPopupMenu mapPickerMenuItem: null
    property real mapPickerLat: 0
    property real mapPickerLng: 0
    property string mapPickerLabel: ""
    property string mapPickerFallbackHref: ""
    function mapPickerMenuPopup(): ZPopupMenu {
        if (!root.mapPickerMenuItem) root.mapPickerMenuItem = mapPickerMenuComponent.createObject(root, { parent: root }) as ZPopupMenu;
        return root.mapPickerMenuItem;
    }
    function openMapPicker(anchor: Item, lat: real, lng: real, label: string, fallbackHref: string): void {
        root.mapPickerLat = lat;
        root.mapPickerLng = lng;
        root.mapPickerLabel = label;
        root.mapPickerFallbackHref = fallbackHref;
        const menu = root.mapPickerMenuPopup();
        const p = root.mappedPoint(anchor, 0, anchor.height + Theme.dp(4));
        root.placePopup(menu, p.x, p.y);
        menu.open();
    }
    function reactionPopupWindow(): ZPopup {
        if (!root.reactionPopupItem) root.reactionPopupItem = reactionPopupComponent.createObject(root, { parent: root }) as ZPopup;
        return root.reactionPopupItem;
    }
    function seenPopupWindow(): ZPopup {
        if (!root.seenPopupItem) root.seenPopupItem = seenPopupComponent.createObject(root, { parent: root }) as ZPopup;
        return root.seenPopupItem;
    }
    function messageMenuPopup(): ChatMessageMenu {
        if (!root.messageMenuItem) root.messageMenuItem = messageMenuComponent.createObject(root, { parent: root }) as ChatMessageMenu;
        return root.messageMenuItem;
    }
    function openReactionDetails(msgId: string, anchor: Item): void {
        root.reactionMsgId = msgId;
        root.reactionTab = "";
        root.reactionPopupWindow().open();
    }

    property list<string> seenDetailsUids: []
    function openSeenDetails(uids: list<string>): void {
        root.seenDetailsUids = uids || [];
        root.seenPopupWindow().open();
    }

    function openHeaderTarget(): void {
        if (!ZaloClient.currentConversationIsGroup) ZaloClient.viewProfile(ZaloClient.currentConversationId);
        else ZaloClient.ui.toggleConversationInfo();
    }

    property string deleteEveryoneMsgId: ""
    property ZPopupMenu headerMoreMenuItem: null
    property ComposerMoreMenu composerMoreMenuItem: null
    property ZPopupMenu fontSizePopupItem: null
    property ZPopupMenu textColorPopupItem: null
    property ZConfirmDialog deleteEveryoneDialogItem: null
    property ZPopup quickMsgPopupItem: null
    property ZPopup reminderPopupItem: null
    property ZConfirmDialog deleteSelectedDialogItem: null

    function headerMorePopup(): ZPopupMenu {
        if (!root.headerMoreMenuItem) root.headerMoreMenuItem = headerMoreMenuComponent.createObject(root, { parent: root }) as ZPopupMenu;
        return root.headerMoreMenuItem;
    }
    function itemTopInRoot(item: Item): real {
        let y = 0;
        for (let p = item; p && p !== root; p = p.parent) y += p.y;
        return y;
    }
    function mappedPoint(item: Item, x: real, y: real): point {
        return root.mapFromItem(item, x, y);
    }
    function placeComposerMore(menu: ComposerMoreMenu, anchor: Item): void {
        if (root.composerCompact || !anchor || !anchor.visible) return;
        const p = root.mappedPoint(anchor, 0, 0);
        const h = Math.max(menu.height, menu.implicitHeight);
        const w = menu.width;
        const x = p.x + w > root.chatColumnWidth - Theme.menuGap ? p.x - w : p.x;
        menu.anchoredX = Math.max(8, Math.min(x, root.chatColumnWidth - w - Theme.menuGap));
        menu.anchoredY = Math.max(8, Math.min(p.y - h - Theme.menuGap, root.height - h - 8));
    }
    function openComposerMore(anchor: Item): void {
        root.ensureComposerMore();
        const menu = root.composerMoreMenuItem;
        menu.anchorItem = anchor;
        root.placeComposerMore(menu, anchor);
        menu.open();
        composerRepositionTimer.restart();
    }

    function repositionComposerMore(): void {
        const menu = root.composerMoreMenuItem;
        if (menu.opened) root.placeComposerMore(menu, menu.anchorItem);
    }
    Timer { id: composerRepositionTimer; interval: 0; onTriggered: root.repositionComposerMore() }

    function ensureComposerMore(): void {
        if (!root.composerMoreMenuItem) root.composerMoreMenuItem = composerMoreMenuComponent.createObject(root, { parent: root }) as ComposerMoreMenu;
    }
    function fontSizeMenu(): ZPopupMenu {
        if (!root.fontSizePopupItem) root.fontSizePopupItem = fontSizePopupComponent.createObject(root, { parent: root }) as ZPopupMenu;
        return root.fontSizePopupItem;
    }
    function textColorMenu(): ZPopupMenu {
        if (!root.textColorPopupItem) root.textColorPopupItem = textColorPopupComponent.createObject(root, { parent: root }) as ZPopupMenu;
        return root.textColorPopupItem;
    }
    function openQuickMessage(): void {
        if (!root.quickMsgPopupItem) root.quickMsgPopupItem = quickMsgPopupComponent.createObject(root, { parent: root }) as ZPopup;
        root.quickMsgPopupItem.open();
    }
    function openQuickMessageWithText(text: string): void {
        root.openQuickMessage();
        (root.quickMsgPopupItem as ChatQuickMessagePopup).openQuickForm(0, "", text);
    }
    function openDrawing(): void {
        const blank = ZaloClient.blankDrawingUrl();
        if (blank === "") {
            ZaloClient.showNotice(I18n.t("Không tạo được khung vẽ.", "Couldn't create a drawing canvas."));
            return;
        }
        ImageViewerState.openDrawing(blank);
    }
    function openReminder(): void {
        if (!root.reminderPopupItem) root.reminderPopupItem = reminderPopupComponent.createObject(root, { parent: root }) as ZPopup;
        root.reminderPopupItem.open();
    }
    function deleteEveryonePopup(): ZConfirmDialog {
        if (!root.deleteEveryoneDialogItem) root.deleteEveryoneDialogItem = deleteEveryoneDialogComponent.createObject(root, { parent: root }) as ZConfirmDialog;
        return root.deleteEveryoneDialogItem;
    }
    function deleteSelectedPopup(): ZConfirmDialog {
        if (!root.deleteSelectedDialogItem) root.deleteSelectedDialogItem = deleteSelectedDialogComponent.createObject(root, { parent: root }) as ZConfirmDialog;
        return root.deleteSelectedDialogItem;
    }
    function openFormatPopup(popup: ZPopupMenu, anchor: Item): void {
        popup.parent = anchor;
        popup.x = 0;
        popup.y = -popup.implicitHeight - 6;
        popup.open();
    }

    function placePopup(menu: T.Popup, px: real, py: real): void {
        const w = menu.width;
        const h = Math.max(menu.height, menu.implicitHeight);
        const x = px + w > root.width - 8 ? px - w : px;
        const y = py + h > root.height - 8 ? py - h : py;
        menu.x = Math.max(8, Math.min(x, root.width - w - 8));
        menu.y = Math.max(8, Math.min(y, root.height - h - 8));
    }

    function openMessageMenu(item: Item, msg: var, mx: real, my: real): void {
        const info = ZaloClient.messageModel.getMessageById(JsonField.str(msg, "id"));
        if (!JsonField.flag(info, "hasMenu")) return;
        const menu = root.messageMenuPopup();
        menu.canReact = JsonField.flag(info, "canReact");
        menu.canReply = JsonField.flag(info, "canReply");
        menu.canForward = JsonField.flag(info, "canForward");
        menu.canCopy = JsonField.flag(info, "canCopy");
        menu.messageHasCoords = JsonField.flag(info, "hasCoords");
        menu.messageLat = JsonField.num(info, "lat");
        menu.messageLng = JsonField.num(info, "lng");
        menu.messageBankBin = Math.round(JsonField.num(info, "bankBin"));
        menu.messageBankName = JsonField.str(info, "bankName");
        menu.messageBankAccount = JsonField.str(info, "bankAccount");
        menu.messageBankHolder = JsonField.str(info, "bankHolder");
        root.menuMessageId = JsonField.str(msg, "id");
        root.menuMessageText = JsonField.str(msg, "text");
        root.menuMessageIsMine = JsonField.flag(msg, "isMine");
        root.menuMessageType = JsonField.str(msg, "messageType");
        root.menuMessageUrl = JsonField.str(msg, "url");
        menu.canModerate = ZaloClient.canModerateCurrent();
        const p = root.mappedPoint(item, mx, my);
        root.placePopup(menu, p.x, p.y);
        menu.open();
    }

    property string draftConvId: ""
    property double convSwitchAt: 0
    property bool selectionMode: false
    property list<string> selectedIds: []

    function enterSelection(msgId: string): void {
        root.selectedIds = msgId.length > 0 ? [msgId] : [];
        root.selectionMode = true;
    }
    function exitSelection(): void {
        root.selectionMode = false;
        root.selectedIds = [];
    }
    function toggleSelected(msgId: string): void {
        const next = [];
        let found = false;
        for (let i = 0; i < root.selectedIds.length; ++i) {
            if (!found && root.selectedIds[i] === msgId) found = true;
            else next.push(root.selectedIds[i]);
        }
        if (!found && next.length < 100) next.push(msgId);
        else if (!found) ZaloClient.showNotice(I18n.t("Chỉ chọn được tối đa 100 tin nhắn cùng lúc", "You can select up to 100 messages at a time"));
        root.selectedIds = next;
    }
    readonly property string undoShortcut: ZaloClient.shortcuts.primaryText("edit.undo")
    readonly property string redoShortcut: ZaloClient.shortcuts.primaryText("edit.redo")
    function isSelectedId(msgId: string): bool {
        for (let i = 0; i < root.selectedIds.length; ++i) {
            if (root.selectedIds[i] === msgId) return true;
        }
        return false;
    }

    Timer {
        id: scrollAnchorTimer
        interval: 400
        onTriggered: {
            const convId = ZaloClient.currentConversationId;
            if (convId === "" || TextUtils.nowMs() - root.convSwitchAt < 1000) return;
            if (messageList.stickToBottom || messageList.distanceToEnd < 48) {
                ZaloClient.setScrollAnchor(convId, "");
                return;
            }
            const idx = messageList.indexAt(20, messageList.contentY + messageList.topMargin + 4);
            const item = idx >= 0 ? (messageList.itemAtIndex(idx) as ChatMessageRow) : null;
            if (item && item.msgId) ZaloClient.setScrollAnchor(convId, item.msgId);
        }
    }
    Connections {
        target: messageList
        function onContentYChanged(): void { scrollAnchorTimer.restart(); }
    }
    property bool loadingDraft: false
    property int newBelow: 0

    Timer {
        id: draftSaveTimer
        interval: 400
        onTriggered: if (root.draftConvId.length > 0) ZaloClient.setDraft(root.draftConvId, msgInput.text)
    }

    function swapDraft(): void {
        draftSaveTimer.stop();
        if (root.draftConvId.length > 0) ZaloClient.setDraft(root.draftConvId, msgInput.text);
        root.draftConvId = ZaloClient.currentConversationId;
        root.loadingDraft = true;
        ZaloClient.composer.resetPreedit();
        msgInput.text = root.draftConvId.length > 0 ? ZaloClient.draftFor(root.draftConvId) : "";
        msgInput.cursorPosition = msgInput.text.length;
        ZaloClient.composer.clearFormatting(0, 0);
        root.loadingDraft = false;
    }

    property string flashMsgId: ""
    // Mobile: msgId whose touch action bar (reply/forward/more) is open.
    property string touchActionsMsgId: ""
    Connections {
        target: ZaloClient
        function onCurrentConversationIdChanged(): void { root.touchActionsMsgId = ""; }
    }
    function jumpToMessage(msgId: string, cliMsgId: string): bool {
        ZaloClient.revealMessage(msgId);
        let row = ZaloClient.messageModel.rowOfMessage(msgId);
        if (row < 0 && cliMsgId.length > 0) {
            ZaloClient.revealMessage(cliMsgId);
            row = ZaloClient.messageModel.rowOfMessage(cliMsgId);
        }
        if (row < 0) {
            const notice = I18n.t("Tin nhắn này không có trong lịch sử đã lưu trên máy.",
                                  "This message is not in the history stored on this device.");
            ZaloClient.showNotice(notice);
            return false;
        }
        messageList.stickToBottom = false;
        root.revealMessageAtRow(row);
        const rowMsgId = ZaloClient.messageModel.messageIdAt(row);
        const flashId = rowMsgId !== "" ? rowMsgId : msgId;
        root.flashMessage(flashId);
        return true;
    }
    function flashMessage(msgId: string): void {
        root.flashMsgId = "";
        root.flashMsgId = msgId;
        flashTimer.restart();
    }
    Timer { id: flashTimer; interval: 900; onTriggered: root.flashMsgId = "" }
    property string foundMsgId: ""
    function revealSearchResult(msgId: string): void {
        if (root.jumpToMessage(msgId, "")) root.foundMsgId = ZaloClient.messageModel.messageIdAt(ZaloClient.messageModel.rowOfMessage(msgId)) || msgId;
    }
    Timer { id: revealSearchTimer; property string msgId: ""; interval: 0; onTriggered: root.revealSearchResult(msgId) }

    function revealMessageAtRow(row: int): void {
        root.revealMessageAttempt(row, 0);
    }
    function revealMessageAttempt(row: int, attempt: int): void {
        if (row < 0 || row >= messageList.count) return;
        const item = messageList.itemAtIndex(row);
        if (!item) {
            if (attempt >= 5) return;
            messageList.positionViewAtIndex(row, ListView.Center);
            revealRetryTimer.row = row;
            revealRetryTimer.attempt = attempt + 1;
            revealRetryTimer.restart();
            return;
        }
        const overlayTop = (pinBar.visible ? pinBar.height : 0) + (root.showInChatSearch ? 42 + 12 : 0) + 12;
        const visibleHeight = Math.max(0, messageList.height - overlayTop - messageList.bottomMargin);
        const offset = Math.min(Math.max(0, (visibleHeight - item.height) / 2), visibleHeight / 3);
        const minY = messageList.originY - messageList.topMargin;
        const maxY = Math.max(minY, messageList.originY + messageList.contentHeight + messageList.bottomMargin
                                    - messageList.height);
        messageList.contentY = Math.max(minY, Math.min(item.y - overlayTop - offset, maxY));
        if (attempt < 2) {
            revealRetryTimer.row = row;
            revealRetryTimer.attempt = attempt + 1;
            revealRetryTimer.restart();
        }
    }
    Timer { id: revealRetryTimer; property int row: 0; property int attempt: 0; interval: 0; onTriggered: root.revealMessageAttempt(row, attempt) }

    function revealReactionTarget(msgId: string): bool {
        ZaloClient.revealMessage(msgId);
        const row = ZaloClient.messageModel.rowOfMessage(msgId);
        ZaloClient.markReactionsSeen(msgId);
        if (row < 0) return false;
        messageList.stickToBottom = false;
        root.revealMessageAtRow(row);
        root.flashMessage(msgId);
        return true;
    }
    function goToNextUnreadReaction(): void {
        for (let attempt = 0; attempt < 20; ++attempt) {
            const id = root.nextUnreadReactionId();
            if (id.length === 0 || root.revealReactionTarget(id)) return;
        }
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
            root.revealReactionTarget(msgId);
        }
    }

    function jumpToBottom(): void {
        messageList.stickToBottom = true;
        messageList.scrollToEnd();
        root.newBelow = 0;
    }

    function drainPendingDraftAttachments(): void {
        const pending = ZaloClient.takePendingDraftAttachments();
        if (!pending || pending.length === 0) return;
        root.suggestSource.setAttachments(pending);
        const list = root.suggestSource.attachments;
        for (let i = 0; i < list.length; ++i) root.addDraftAttachmentView(list[i]);
    }

    Component.onCompleted: {
        ZaloClient.screenshot.registerChatItem(root);
        if (ZaloClient.currentConversationId !== "") root.swapDraft();
        root.drainPendingDraftAttachments();
    }

    onVisibleChanged: {
        if (visible) root.drainPendingDraftAttachments();
    }

    Component.onDestruction: {
        ZaloClient.screenshot.registerChatItem(null);
        if (draftSaveTimer.running && root.draftConvId.length > 0) ZaloClient.setDraft(root.draftConvId, msgInput.text);
    }

    ListModel {
        id: draftAttachmentsModel
    }

    ListModel {
        id: fmtToolbarModel
        ListElement { st: "b"; icon: "format_bold"; vi: "In đậm (Ctrl+B)"; en: "Bold (Ctrl+B)" }
        ListElement { st: "i"; icon: "format_italic"; vi: "In nghiêng (Ctrl+I)"; en: "Italic (Ctrl+I)" }
        ListElement { st: "u"; icon: "format_underlined"; vi: "Gạch chân (Ctrl+U)"; en: "Underline (Ctrl+U)" }
        ListElement { st: "s"; icon: "format_strikethrough"; vi: "Gạch ngang (Ctrl+Shift+X)"; en: "Strikethrough (Ctrl+Shift+X)" }
        ListElement { st: "size"; icon: "format_size"; vi: "Cỡ chữ"; en: "Text size" }
        ListElement { st: "color"; icon: "palette"; vi: "Màu chữ"; en: "Text colour" }
        ListElement { st: "lst_1"; icon: "format_list_bulleted"; vi: "Danh sách gạch đầu dòng"; en: "Bulleted list" }
        ListElement { st: "lst_2"; icon: "format_list_numbered"; vi: "Danh sách đánh số"; en: "Numbered list" }
        ListElement { st: "ind_inc"; icon: "format_indent_increase"; vi: "Tăng thụt lề"; en: "Increase indent" }
        ListElement { st: "ind_dec"; icon: "format_indent_decrease"; vi: "Giảm thụt lề"; en: "Decrease indent" }
        ListElement { st: "undo"; icon: "undo"; vi: "Hoàn tác"; en: "Undo" }
        ListElement { st: "redo"; icon: "redo"; vi: "Làm lại"; en: "Redo" }
        ListElement { st: "clear"; icon: "format_clear"; vi: "Xóa định dạng"; en: "Clear formatting" }
    }

    ListModel {
        id: fontSizeModel
        ListElement { vi: "Chữ nhỏ"; en: "Small text"; st: "f_13" }
        ListElement { vi: "Chữ thường"; en: "Normal text"; st: "f_" }
        ListElement { vi: "Chữ lớn"; en: "Large text"; st: "f_18" }
    }

    ListModel {
        id: textColorModel
        ListElement { st: "c_"; hex: ""; vi: "Mặc định"; en: "Default" }
        ListElement { st: "c_db342e"; hex: "#db342e"; vi: "Đỏ"; en: "Red" }
        ListElement { st: "c_f27806"; hex: "#f27806"; vi: "Cam"; en: "Orange" }
        ListElement { st: "c_f7b503"; hex: "#f7b503"; vi: "Vàng"; en: "Yellow" }
        ListElement { st: "c_15a85f"; hex: "#15a85f"; vi: "Xanh lá"; en: "Green" }
    }

    function addDraftAttachment(item: var): void {
        const targetUrl = JsonField.str(item, "url");
        const fileName = JsonField.str(item, "name");
        const isImage = JsonField.flag(item, "isImage");
        const isVideo = JsonField.flag(item, "isVideo");
        const fileSize = JsonField.num(item, "size");
        root.addDraftFields(targetUrl, fileName, isImage, isVideo, fileSize);
    }
    function addDraftAttachmentView(item: DraftAttachmentView): void {
        root.addDraftFields(item.url, item.name, item.isImage, item.isVideo, item.size);
    }
    function addDraftFields(targetUrl: string, fileName: string, isImage: bool, isVideo: bool, fileSize: real): void {
        if (targetUrl === "") return;
        for (let i = 0; i < draftAttachmentsModel.count; ++i) {
            if (JsonField.str(draftAttachmentsModel.get(i), "url") === targetUrl) return;
        }
        draftAttachmentsModel.append({
            "url": targetUrl,
            "name": fileName,
            "isImage": isImage,
            "isVideo": isVideo,
            "fileSize": fileSize
        });
    }

    function addDraftFile(fileUrlOrPath: string): void {
        if (!fileUrlOrPath || fileUrlOrPath.length === 0) return;
        const info = ZaloClient.fileInfoForUrl(fileUrlOrPath);
        if (JsonField.str(info, "url") !== "") root.addDraftAttachment(info);
    }

    function removeDraftAttachment(idx: int): void {
        if (idx >= 0 && idx < draftAttachmentsModel.count) {
            draftAttachmentsModel.remove(idx, 1);
        }
    }

    function fileUrlText(u: url): string {
        return "" + u;
    }

    function nextUnreadReactionId(): string {
        return ZaloClient.nextUnreadReactionMsgId();
    }

    function stepReplyId(direction: int): string {
        return ZaloClient.stepReplyTarget(direction);
    }

    function copiedText(): string {
        return ZaloClient.copyMessages(root.selectedIds);
    }

    function composerComposedText(): string {
        const t = msgInput.text;
        const pre = msgInput.preeditText;
        if (!pre || pre.length === 0) return t;
        const pos = Math.max(0, Math.min(msgInput.cursorPosition, t.length));
        return TextUtils.substring(t, 0, pos) + pre + TextUtils.substring(t, pos, t.length);
    }

    function handleComposerSubmit(): void {
        if (root.suggestCount > 0) {
            root.acceptSuggestion(root.suggestIndex);
            return;
        }
        if (root.suggestMode === "gif") return;
        root.sendComposer();
    }

    function handleComposerReturn(event: KeyEvent): void {
        event.accepted = true;
        ZaloClient.composer.flushPreedit();
        if (event.modifiers & Qt.ShiftModifier) {
            msgInput.insert(msgInput.cursorPosition, "\n");
            return;
        }
        root.handleComposerSubmit();
    }

    function sendComposer(): void {
        ZaloClient.composer.flushPreedit();
        const text = msgInput.text;
        const trimmed = TextUtils.trimmed(text);
        const attCount = draftAttachmentsModel.count;
        if (trimmed === "" && attCount === 0) return;
        const styles = ZaloClient.composer.styles();

        if (attCount > 0) {
            const hasText = trimmed !== "";
            if (attCount === 1 && hasText && JsonField.flag(draftAttachmentsModel.get(0), "isImage")) {
                const firstUrl = JsonField.str(draftAttachmentsModel.get(0), "url");
                ZaloClient.sendFile(firstUrl, trimmed);
            } else {
                if (hasText) {
                    const mentions = ZaloClient.currentConversationIsGroup ? root.collectMentions(text) : [];
                    ZaloClient.sendComposedMessage(text, mentions, styles);
                }
                const urls = [];
                for (let i = 0; i < attCount; ++i) urls.push(JsonField.str(draftAttachmentsModel.get(i), "url"));
                ZaloClient.sendPhotoAlbum(urls);
            }
            draftAttachmentsModel.clear();
        } else {
            const mentions = ZaloClient.currentConversationIsGroup ? root.collectMentions(text) : [];
            ZaloClient.sendComposedMessage(text, mentions, styles);
        }
        ZaloClient.composer.resetPreedit();
        msgInput.text = "";
        ZaloClient.composer.clearFormatting(0, 0);
        root.mentionPicks = [];
        root.closeSuggestions();
    }

    property list<var> mentionPicks: []
    readonly property ChatComposerView suggestSource: ChatComposerView {}
    property string suggestMode: ""
    property int suggestStart: -1
    property list<var> suggestItems: []
    readonly property int suggestCount: root.suggestItems.length
    property int suggestIndex: 0
    property string lastSuggestText: ""
    property int lastSuggestCursor: -1
    property string gifPendingQuery: ""
    Timer {
        id: gifQueryTimer
        interval: 250
        onTriggered: ZaloClient.loadGifs(root.gifPendingQuery)
    }
    Connections {
        target: ImageViewerState
        function onDrawingReady(filePath: string): void {
            root.addDraftFile(filePath);
        }
    }
    Connections {
        target: ZaloClient
        function onGifResultsChanged(): void {
            if (root.suggestMode !== "gif") return;
            root.suggestItems = ZaloClient.gifResults;
            root.suggestIndex = 0;
        }
    }

    function closeSuggestions(): void {
        if (root.suggestMode === "" && root.suggestCount === 0 && root.suggestStart < 0) return;
        root.suggestMode = "";
        root.suggestItems = [];
        root.suggestStart = -1;
        root.suggestIndex = 0;
        root.lastSuggestText = "";
        root.lastSuggestCursor = -1;
    }

    function updateSuggestions(): void {
        const composed = root.composerComposedText();
        const curPos = msgInput.cursorPosition + (msgInput.preeditText ? msgInput.preeditText.length : 0);
        if (composed === root.lastSuggestText && curPos === root.lastSuggestCursor) return;
        root.lastSuggestText = composed;
        root.lastSuggestCursor = curPos;
        const before = TextUtils.substring(composed, 0, curPos);
        if (root.suggestSource.gifMatch(before)) {
            root.gifPendingQuery = root.suggestSource.gifQuery(before);
            root.suggestMode = "gif";
            root.suggestStart = 0;
            root.suggestIndex = 0;
            root.suggestItems = ZaloClient.gifResults;
            gifQueryTimer.restart();
            return;
        }
        const mentionAt = ZaloClient.currentConversationIsGroup ? root.suggestSource.mentionStart(before) : -1;
        if (mentionAt >= 0) {
            const q = TextUtils.fold(root.suggestSource.mentionQuery(before));
            const items = [];
            if (q === "" || TextUtils.startsWith(TextUtils.fold("all"), q) || TextUtils.startsWith(TextUtils.fold("tất cả"), q)) {
                items.push({ uid: "-1", name: "All", avatar: "", hint: I18n.t("Báo cho cả nhóm", "Notify everyone") });
            }
            root.suggestSource.setMembers(ZaloClient.groupMembers(ZaloClient.currentConversationId));
            const matches = root.suggestSource.mentionMatches(q, 50 - items.length);
            for (let i = 0; i < matches.length; ++i) items.push(matches[i]);
            root.suggestMode = "mention";
            root.suggestStart = mentionAt;
            root.suggestItems = items;
            root.suggestIndex = 0;
            return;
        }
        if (root.suggestSource.quickMatch(before)) {
            root.suggestSource.setQuickMessages(ZaloClient.quickMessages);
            const list = root.suggestSource.quickMessages;
            if (list.length > 0) {
                const q = TextUtils.fold(root.suggestSource.quickQuery(before));
                const items = [];
                for (let i = 0; i < list.length && items.length < 8; ++i) {
                    const entry = list[i];
                    if (q === "" || TextUtils.startsWith(TextUtils.fold(entry.keyword), q))
                        items.push({ keyword: entry.keyword, text: entry.text, preview: entry.preview });
                }
                root.suggestMode = "quick";
                root.suggestStart = 0;
                root.suggestItems = items;
                root.suggestIndex = 0;
                return;
            }
        }
        root.closeSuggestions();
    }

    function placeComposerCursor(pos: int): void {
        msgInput.cursorPosition = pos;
    }

    property int pendingCursor: 0
    Timer {
        id: pendingCursorTimer
        interval: 0
        onTriggered: root.placeComposerCursor(root.pendingCursor)
    }
    function acceptSuggestion(index: int): void {
        if (index < 0 || index >= root.suggestCount) return;
        const item = root.suggestItems[index];
        const t = root.composerComposedText();
        const cursor = msgInput.cursorPosition + (msgInput.preeditText ? msgInput.preeditText.length : 0);
        ZaloClient.composer.resetPreedit();
        if (root.suggestMode === "mention") {
            const label = "@" + JsonField.str(item, "name");
            const newPos = root.suggestStart + label.length + 1;
            const head = TextUtils.substring(t, 0, root.suggestStart);
            const tail = TextUtils.substring(t, cursor, t.length);
            msgInput.text = head + label + " " + tail;
            root.pendingCursor = newPos;
            pendingCursorTimer.restart();
            const picks = [];
            for (let i = 0; i < root.mentionPicks.length; ++i) picks.push(root.mentionPicks[i]);
            picks.push({ uid: JsonField.str(item, "uid"), label: label });
            root.mentionPicks = picks;
        } else if (root.suggestMode === "quick") {
            msgInput.text = JsonField.str(item, "text");
            msgInput.cursorPosition = msgInput.text.length;
        } else if (root.suggestMode === "gif") {
            msgInput.text = TextUtils.substring(t, cursor, t.length);
            ZaloClient.sendGifFromUrl(JsonField.str(item, "url"));
        }
        root.closeSuggestions();
    }

    function collectMentions(text: string): var {
        const out = [];
        const used = {};
        for (let i = 0; i < root.mentionPicks.length; ++i) {
            const pick = root.mentionPicks[i];
            const label = JsonField.str(pick, "label");
            let from = 0;
            while (true) {
                const pos = root.suggestSource.indexOfText(text, label, from);
                if (pos < 0) break;
                if (!used[pos]) {
                    used[pos] = true;
                    out.push({ uid: JsonField.str(pick, "uid"), pos: pos, len: label.length });
                    break;
                }
                from = pos + 1;
            }
        }
        return out;
    }

    function mediaItemsOf(): var {
        return ZaloClient.messageModel.mediaItems();
    }
    function openViewer(msgId: string): void {
        ImageViewerState.show(root.mediaItemsOf(), Math.max(0, ZaloClient.messageModel.mediaIndexOf(msgId)));
    }

    Shortcut {
        sequences: ZaloClient.shortcuts.keySequences("chat.find")
        enabled: root.visible
        onActivated: root.openSearch()
    }
    function stepReply(direction: int): void {
        const id = root.stepReplyId(direction);
        if (id.length > 0) {
            const row = ZaloClient.messageModel.rowOfMessage(id);
            if (row >= 0) {
                messageList.stickToBottom = false;
                root.revealMessageAtRow(row);
                root.flashMessage(id);
            }
        } else if (direction > 0) {
            messageList.scrollToEnd();
        }
        msgInput.forceActiveFocus();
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
    Shortcut {
        sequence: "Esc"
        enabled: root.visible && !UiWindow.anyModalOpen && !ImageViewerState.open
                 && !(ZaloClient.calls && ZaloClient.calls.screenPickerOpen)
                 && (root.selectionMode || root.showInChatSearch || ZaloClient.replyTarget.id !== undefined)
        onActivated: root.handleEscape()
    }
    Connections {
        target: ZaloClient
        function onRevealRequested(msgId: string): void { revealSearchTimer.msgId = msgId; revealSearchTimer.restart(); }
        function onSwipeBackRequested(): void { root.compactBack(); }
        function onCurrentConversationChanged(): void {
            root.foundMsgId = "";
            if (ZaloClient.currentConversationId !== "" && ZaloClient.currentConversationId === root.draftConvId) return;
            root.closeSearch();
            root.exitSelection();
            root.mentionPicks = [];
            root.closeSuggestions();
            draftAttachmentsModel.clear();
            root.swapDraft();
            root.newBelow = 0;
            pinBar.expanded = false;
            const markerRow = ZaloClient.messageModel.unreadMarkerRow();
            root.convSwitchAt = TextUtils.nowMs();
            const anchorId = markerRow < 0 ? ZaloClient.scrollAnchor(ZaloClient.currentConversationId) : "";
            const anchorRow = anchorId.length > 0 ? ZaloClient.messageModel.rowOfMessage(anchorId) : -1;
            messageList.stickToBottom = markerRow < 0 && anchorRow < 0;
            messageList.endReached = false;
            const scrollRow = markerRow >= 0 ? markerRow : anchorRow;
            if (scrollRow >= 0) {
                convScrollTimer.row = scrollRow;
                convScrollTimer.restart();
            }
        }
        function onNavigationTabChanged(): void {
            if (ZaloClient.currentNavigationTab !== "messages" || root.draftConvId.length === 0) return;
            const d = ZaloClient.draftFor(root.draftConvId);
            if (d !== msgInput.text) {
                root.loadingDraft = true;
                msgInput.text = d;
                msgInput.cursorPosition = msgInput.text.length;
                root.loadingDraft = false;
            }
        }
        function onGroupMembersChanged(groupId: string) {
            if (root.suggestMode === "mention" && groupId === ZaloClient.currentConversationId) {
                root.lastSuggestText = "";
                root.lastSuggestCursor = -1;
                root.updateSuggestions();
            }
        }
        function onClipboardAttachmentsReady(items: var): void {
            if (!items) return;
            root.suggestSource.setAttachments(items);
            const list = root.suggestSource.attachments;
            for (let i = 0; i < list.length; ++i) root.addDraftAttachmentView(list[i]);
        }
    }

    Connections {
        target: ZaloClient.composer
        function onSubmitRequested() { root.handleComposerSubmit(); }
    }

    function applyStyle(st: string): void {
        if (!ZaloClient.composer.apply(st, msgInput.selectionStart, msgInput.selectionEnd))
            ZaloClient.showNotice(I18n.t("Chọn đoạn chữ cần định dạng", "Select the text to format"));
        msgInput.forceActiveFocus();
    }

    function toggleList(st: string): void {
        ZaloClient.composer.toggleList(st, msgInput.selectionStart, msgInput.selectionEnd);
        msgInput.forceActiveFocus();
    }

    function changeIndent(delta: int): void {
        ZaloClient.composer.changeIndent(delta, msgInput.selectionStart, msgInput.selectionEnd);
        msgInput.forceActiveFocus();
    }

    function clearFormatting(): void {
        ZaloClient.composer.clearFormatting(msgInput.selectionStart, msgInput.selectionEnd);
        msgInput.forceActiveFocus();
    }

    RowLayout {
        anchors.fill: parent
        spacing: 0

        ColumnLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 0

            ChatHeaderBar {
                Layout.fillWidth: true
                Layout.preferredHeight: Theme.dp(56)
                compactWindow: root.compactWindow
                headerOverflow: root.headerOverflow
                headerSearchOverflow: root.headerSearchOverflow
                searchOpen: root.showInChatSearch
                onHeaderTargetRequested: root.openHeaderTarget()
                onSearchToggled: root.showInChatSearch ? root.closeSearch() : root.openSearch()
                onMoreRequested: function(anchor: Item) {
                    const menu = root.headerMorePopup();
                    const p = root.mapFromItem(anchor, anchor.width, anchor.height);
                    const menuWidth = menu.width;
                    root.placePopup(menu, p.x - menuWidth, p.y + 4);
                    menu.open();
                }
            }

            ChatSearchBar {
                id: chatSearchBar
                visible: root.showInChatSearch
                Layout.fillWidth: true
                Layout.preferredHeight: Theme.dp(42)
                availableHeight: root.height
                onHitRequested: root.showSearchHit()
                onCloseRequested: root.closeSearch()
            }

        Rectangle {
            visible: ZaloClient.antiPeeking
            Layout.fillWidth: true
            implicitHeight: Theme.dp(32)
            color: Theme.zaloBlueLight
            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: Theme.dp(16)
                anchors.rightMargin: Theme.dp(12)
                spacing: Theme.dp(8)
                ZIcon { name: "eye_off"; size: 16; color: Theme.zaloBlueTonalText }
                Text {
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    readonly property string shortcutKey: ZaloClient.primaryShortcutKey("privacy.antiPeeking") || "Ctrl+Shift+H"
                    text: I18n.t("Đang bật chống nhìn lén · rê chuột vào tin nhắn để xem (%1 để tắt)",
                                 "Anti-peeking is on · hover a message to read it (%1 to turn off)").arg(shortcutKey)
                    elide: Text.ElideRight
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.fontSmall
                    color: Theme.zaloBlueTonalText
                }
                Text {
                    text: I18n.t("Tắt", "Turn off")
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.fontSmall
                    font.weight: Font.DemiBold
                    font.underline: offMouse.containsMouse
                    color: Theme.zaloBlueTonalText
                    MouseArea {
                        id: offMouse
                        anchors.fill: parent
                        anchors.margins: -6
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: ZaloClient.setAntiPeeking(false)
                    }
                }
            }
        }

        Item {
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
                Text {
                    Layout.alignment: Qt.AlignHCenter
                    textFormat: Text.PlainText
                    text: I18n.t("Đang tải tin nhắn…", "Loading messages…")
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.fontSmall
                    color: ThemeManager.secondaryTextColor
                }
            }

            Item {
                anchors.centerIn: parent
                visible: messageList.count === 0 && !ZaloClient.isLoadingHistory && !ZaloClient.isSyncing
                width: Math.min(parent.width - 40, 360)
                height: emptyCol.implicitHeight

                ColumnLayout {
                    id: emptyCol
                    anchors.centerIn: parent
                    spacing: 12

                    ZAvatar {
                        Layout.alignment: Qt.AlignHCenter
                        size: 72
                        avatarUrl: ZaloClient.currentConversationAvatar
                        name: ZaloClient.currentConversationName
                        isOnline: ZaloClient.currentConversationIsOnline
                        isGroup: ZaloClient.currentConversationIsGroup
                        memberCount: ZaloClient.currentConversationMemberCount
                        memberAvatars: ZaloClient.currentConversationIsGroup ? ZaloClient.groupComposite(ZaloClient.currentConversationId, ZaloClient.currentConversationMemberCount) : root.emptyItems
                        showStatusDot: false
                    }

                    Text {
                        textFormat: Text.PlainText
                        Layout.alignment: Qt.AlignHCenter
                        Layout.maximumWidth: root.width - Theme.dp(48)
                        elide: Text.ElideRight
                        text: ZaloClient.currentConversationName
                        font.family: Theme.fontFamily
                        font.weight: Font.DemiBold
                        font.pixelSize: Theme.fontTitle
                        color: ThemeManager.textColor
                    }

                    Text {
                        Layout.alignment: Qt.AlignHCenter
                        text: I18n.t("Chưa có tin nhắn nào trong cuộc trò chuyện này.", "No messages in this conversation yet.")
                        font.family: Theme.fontFamily
                        font.pixelSize: Theme.fontSmall
                        color: ThemeManager.secondaryTextColor
                    }

                    Rectangle {
                        Layout.alignment: Qt.AlignHCenter
                        width: Math.max(Theme.dp(140), helloBtnRow.implicitWidth + Theme.dp(28))
                        height: Theme.dp(36)
                        radius: height / 2
                        color: helloBtnMouse.containsMouse ? Theme.zaloBlueHover : Theme.zaloBlue

                        RowLayout {
                            id: helloBtnRow
                            anchors.centerIn: parent
                            spacing: Theme.dp(6)
                            Text { font.family: Theme.fontFamily; text: "👋"; font.pixelSize: Theme.fontBodyLarge }
                            Text {
                                text: I18n.t("Gửi lời chào", "Say hello")
                                font.family: Theme.fontFamily
                                font.pixelSize: Theme.fontSmall
                                font.weight: Font.DemiBold
                                color: "#FFFFFF"
                            }
                        }

                        MouseArea {
                            id: helloBtnMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                ZaloClient.sendMessage("👋 Xin chào!");
                            }
                        }
                    }

                }
            }

            DropArea {
                id: dropArea
                anchors.fill: parent
                z: 50
                keys: ["text/uri-list", "text/plain"]
                onDropped: function(drop) {
                    if (drop.hasUrls && drop.urls.length > 0) {
                        for (let i = 0; i < drop.urls.length; ++i) root.addDraftFile(root.fileUrlText(drop.urls[i]));
                    } else if (drop.hasText && drop.text.length > 0) {
                        msgInput.insert(msgInput.cursorPosition, drop.text);
                    }
                    msgInput.forceActiveFocus();
                    drop.acceptProposedAction();
                }
                Rectangle {
                    visible: dropArea.containsDrag
                    anchors.fill: parent
                    anchors.margins: 8
                    radius: 8
                    color: Theme.dropOverlay
                    opacity: 0.95
                    border.width: 2
                    border.color: Theme.zaloBlue
                    Text {
                        anchors.centerIn: parent
                        text: I18n.t("Thả tệp, ảnh hoặc chữ vào đây để thêm vào tin nhắn", "Drop files, photos or text here to add them to your message")
                        font.family: Theme.fontFamily
                        font.pixelSize: Theme.fontTitleLarge
                        font.weight: Font.DemiBold
                        color: Theme.zaloBlue
                    }
                }
            }

            Image {
                id: bgImage
                parent: messageList.parent
                z: -1
                anchors.fill: messageList
                clip: true
                visible: status === Image.Ready && ZaloClient.currentConversationBackground !== ""
                opacity: ZaloClient.chatBackgroundOpacity
                source: ZaloClient.currentConversationBackground !== ""
                        ? "image://cover/" + TextUtils.urlEncode(ZaloClient.currentConversationBackground) : ""
                sourceSize.width: 96
                fillMode: Image.PreserveAspectCrop
                asynchronous: true
                smooth: true
            }

            ChatJumpDownButton {
                id: jumpDownButton
                parent: messageList.parent
                z: 10
                anchors.right: messageList.right
                anchors.bottom: messageList.bottom
                anchors.rightMargin: 16
                anchors.bottomMargin: 14
                newCount: root.newBelow
                shown: messageList.count > 0 && messageList.distanceToEnd > Math.max(160, messageList.height * 0.35)
                onClicked: root.jumpToBottom()
            }

            ChatReactionJumpButton {
                id: mentionJumpButton
                objectName: "mentionJumpButton"
                parent: messageList.parent
                z: 10
                anchors.right: messageList.right
                anchors.bottom: messageList.bottom
                anchors.rightMargin: 16
                anchors.bottomMargin: (jumpDownButton.shown ? 14 + jumpDownButton.height + 18 : 14)
                                      + (reactionJumpButton.shown ? reactionJumpButton.height + 12 : 0)
                count: ZaloClient.currentMentionIds.length
                emoji: "@"
                tipText: I18n.t("Tới tin nhắn nhắc đến bạn", "Go to messages that mention you")
                shown: messageList.count > 0 && ZaloClient.currentMentionIds.length > 0
                onClicked: {
                    const id = ZaloClient.currentMentionIds[0];
                    root.jumpToMessage(id, "");
                    ZaloClient.consumeMention(id);
                }
            }

            ChatReactionJumpButton {
                id: reactionJumpButton
                parent: messageList.parent
                z: 10
                anchors.right: messageList.right
                anchors.bottom: messageList.bottom
                anchors.rightMargin: 16
                anchors.bottomMargin: jumpDownButton.shown ? 14 + jumpDownButton.height + 18 : 14
                count: ZaloClient.currentUnreadReactionCount
                emoji: ZaloClient.currentUnreadReactionIcon
                shown: messageList.count > 0 && ZaloClient.currentUnreadReactionCount > 0
                onClicked: root.goToNextUnreadReaction()
            }

            Rectangle {
                id: pinBar
                objectName: "pinBar"
                parent: messageList.parent
                z: 11
                visible: ZaloClient.pins.pins.length > 0
                property bool expanded: false
                readonly property var topPin: ZaloClient.pins.pins.length > 0 ? ZaloClient.pins.pins[0] : ({})
                anchors.top: messageList.top
                anchors.left: messageList.left
                anchors.right: messageList.right
                height: Theme.dp(56)
                color: ThemeManager.surfaceColor
                onVisibleChanged: if (!visible) expanded = false
                Rectangle {
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    height: 1
                    color: ThemeManager.borderColor
                }
                PinTopicRow {
                    anchors.left: parent.left
                    anchors.right: pinBarActions.left
                    anchors.top: parent.top
                    anchors.bottom: parent.bottom
                    anchors.bottomMargin: 1
                    topic: pinBar.topPin
                    hoverable: false
                    showMore: false
                    onActivated: root.openPinDetail(JsonField.str(pinBar.topPin, "id"))
                }
                RowLayout {
                    id: pinBarActions
                    anchors.right: parent.right
                    anchors.rightMargin: 10
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 6
                    Rectangle {
                        visible: ZaloClient.pins.pins.length > 1
                        Layout.preferredHeight: 26
                        Layout.preferredWidth: pinMoreLabel.implicitWidth + 34
                        radius: 4
                        border.color: ThemeManager.borderColor
                        color: pinMoreMouse.containsMouse ? ThemeManager.hoverColor : ThemeManager.hoverClearColor
                        Text {
                            id: pinMoreLabel
                            anchors.left: parent.left
                            anchors.leftMargin: 10
                            anchors.verticalCenter: parent.verticalCenter
                            text: I18n.t("+%1 ghim", "+%1 pins").arg(ZaloClient.pins.pins.length - 1)
                            font.family: Theme.fontFamily
                            font.pixelSize: Theme.fontSmall
                            font.weight: Font.Normal
                            color: ThemeManager.textColor
                        }
                        ZIcon {
                            anchors.right: parent.right
                            anchors.rightMargin: 6
                            anchors.verticalCenter: parent.verticalCenter
                            name: "chevron_down"
                            size: 16
                            color: ThemeManager.iconColor
                        }
                        MouseArea {
                            id: pinMoreMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: pinBar.expanded = true
                        }
                    }
                    PinMoreButton {
                        id: pinBarMore
                        onClicked: root.openPinMenu(pinBar.topPin, 0, pinBarMore)
                    }
                }
            }

            ChatPinOverlay {
                id: pinOverlay
                parent: messageList.parent
                z: 12
                anchors.fill: messageList
                visible: pinBar.visible && pinBar.expanded
                onCollapseRequested: pinBar.expanded = false
                onPinActivated: (pinId) => root.openPinDetail(pinId)
                onPinMenuRequested: (topic, index, anchor) => root.openPinMenu(topic, index, anchor)
            }

            Rectangle {
                id: floatingDatePill
                objectName: "floatingDatePill"
                property string label: ""
                property bool shown: false
                z: 5
                anchors.top: messageList.top
                anchors.topMargin: pinBar.visible ? Theme.dp(56) + Theme.dp(8) : Theme.dp(8)
                anchors.horizontalCenter: messageList.horizontalCenter
                width: floatingDateText.implicitWidth + 20
                height: Theme.dp(22)
                radius: Theme.dp(10)
                color: Theme.timestampPill
                opacity: shown ? 1 : 0
                visible: opacity > 0 && label.length > 0
                Behavior on opacity { NumberAnimation { duration: 180 } }

                Text {
                    textFormat: Text.PlainText
                    id: floatingDateText
                    anchors.centerIn: parent
                    text: floatingDatePill.label
                    color: "#FFFFFF"
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.fontSmall
                }

                Timer {
                    id: floatingDateTimer
                    interval: 1200
                    onTriggered: floatingDatePill.shown = false
                }
            }

            ListView {
                id: messageList
                objectName: "messageList"
                activeFocusOnTab: true
                anchors.fill: parent
                clip: true
                TapHandler {
                    gesturePolicy: TapHandler.ReleaseWithinBounds
                    onTapped: messageList.forceActiveFocus()
                }
                model: ZaloClient.messageModel
                reuseItems: true
                cacheBuffer: Math.round(Math.max(Theme.dp(600), height))
                readonly property real viewportY: Math.floor(contentY / 120) * 120
                spacing: 0
                topMargin: pinBar.visible ? Theme.dp(16) + Theme.dp(56) : Theme.dp(16)
                bottomMargin: 5

                function scrollMessagesBy(deltaY: real): void {
                    if (messageList.count <= 0) return;
                    const minY = messageList.originY;
                    const maxY = messageList.originY + Math.max(0, messageList.contentHeight + messageList.bottomMargin - messageList.height);
                    const nextY = Math.max(minY, Math.min(maxY, messageList.contentY + deltaY));
                    messageList.contentY = nextY;
                    messageList.stickToBottom = (maxY - nextY) < 48;
                    if (deltaY < 0 && nextY <= minY + Theme.dp(80)) ZaloClient.loadOlderMessages();
                }
                Keys.onUpPressed: function(event) { messageList.scrollMessagesBy(-Theme.dp(64)); event.accepted = true; }
                Keys.onDownPressed: function(event) { messageList.scrollMessagesBy(Theme.dp(64)); event.accepted = true; }
                Keys.onPressed: function(event) {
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
                    } else if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
                        msgInput.forceActiveFocus();
                        event.accepted = true;
                    } else if (event.text !== "" && event.text >= " "
                               && (event.modifiers & (Qt.ControlModifier | Qt.AltModifier | Qt.MetaModifier)) === 0) {
                        msgInput.forceActiveFocus();
                        msgInput.insert(msgInput.cursorPosition, event.text);
                        event.accepted = true;
                    }
                }

                T.ScrollBar.vertical: ZScrollBar {
                    id: verticalScrollBar
                    objectName: "messageScrollBar"
                    policy: T.ScrollBar.AsNeeded
                }

                add: Transition {
                    NumberAnimation { property: "opacity"; from: 0.0; to: 1.0; duration: 150; easing.type: Easing.OutQuad }
                }

                property bool autoScrolling: false
                function scrollToEnd(): void {
                    messageList.autoScrolling = true;
                    messageList.positionViewAtEnd();
                    const end = messageList.originY + messageList.contentHeight + messageList.bottomMargin - messageList.height;
                    if (end > messageList.contentY) messageList.contentY = end;
                    messageList.autoScrolling = false;
                    messageList.stickToBottom = true;
                    messageList.endReached = true;
                }

                property bool stickToBottom: true
                property bool endReached: false
                property int countBeforeReset: 0
                readonly property real distanceToEnd: Math.max(0, originY + contentHeight + bottomMargin - height - contentY)
                property real lastContentY: 0
                property bool resetting: false
                onContentYChanged: {
                    const previous = lastContentY;
                    lastContentY = contentY;
                    if (autoScrolling || resetting || count === 0) return;
                    const distance = Math.max(0, originY + contentHeight + bottomMargin - height - contentY);
                    if (distance <= 2) endReached = true;
                    if (contentY < previous - 0.5 && distance > 2 && endReached) stickToBottom = false;
                    else if (distance <= 2 || (contentY > previous + 0.5 && distance < 48)) stickToBottom = true;
                    root.updateFloatingDate(distance);
                }
                onAtYEndChanged: if (atYEnd) root.newBelow = 0
                onCountChanged: {
                    if (stickToBottom) stickyFollowTimer.restart();
                }
                onContentHeightChanged: {
                    if (stickToBottom && !moving) stickyFollowTimer.restart();
                }
                onHeightChanged: {
                    if (stickToBottom || distanceToEnd < 48) {
                        messageList.scrollToEnd();
                    }
                }
                onAtYBeginningChanged: {
                    if (atYBeginning && count > 0 && !stickToBottom && !ZaloClient.isLoadingHistory
                            && !ZaloClient.historyExhausted) {
                        ZaloClient.loadOlderMessages();
                    }
                }
                Connections {
                    target: ZaloClient.messageModel
                    function onIncomingAppended(count: int) {
                        if (!messageList.stickToBottom) root.newBelow += count;
                    }
                    function onUnreadMarkerChanged(row: int) {
                        if (row < 0) return;
                        messageList.stickToBottom = false;
                        markerScrollTimer.row = row;
                        markerScrollTimer.restart();
                    }
                    function onModelAboutToBeReset() {
                        messageList.countBeforeReset = messageList.count;
                        messageList.resetting = true;
                    }
                    function onModelReset() {
                        resettingClearTimer.restart();
                        const added = messageList.count - messageList.countBeforeReset;
                        if (!messageList.stickToBottom && added > 0 && messageList.countBeforeReset > 0) {
                            resetScrollTimer.row = added;
                            resetScrollTimer.restart();
                        }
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
                        running: visible && root.visible && root.windowShowing
                    }
                }

                delegate: ChatMessageRow {
                    listWidth: messageList.width
                    viewportY: messageList.viewportY
                    viewportHeight: messageList.height
                    selectionMode: root.selectionMode
                    selected: root.selectionMode && root.isSelectedId(msgId)
                    touchMode: mainWindow.isMobile
                    touchActionsOpen: root.touchActionsMsgId === msgId
                    onSelectionToggled: (id) => root.toggleSelected(id)
                    onToggleTouchActions: (mid) => root.touchActionsMsgId = (root.touchActionsMsgId === mid ? "" : mid)
                    searchFocusId: root.searchFocusId.length > 0 ? root.searchFocusId : root.foundMsgId
                    flashMsgId: root.flashMsgId
                    onFocusComposerRequested: msgInput.forceActiveFocus()
                    onOpenMessageMenuRequested: (item, msg, mx, my) => root.openMessageMenu(item, msg, mx, my)
                    onOpenMapPickerRequested: (anchor, lat, lng, label, fallbackHref) => root.openMapPicker(anchor, lat, lng, label, fallbackHref)
                    onOpenReactionDetailsRequested: (msgId, anchor) => root.openReactionDetails(msgId, anchor)
                    onOpenSeenDetailsRequested: (uids) => root.openSeenDetails(uids)
                    onOpenViewerRequested: (msgId) => root.openViewer(msgId)
                    onJumpToMessageRequested: (msgId, cliMsgId) => root.jumpToMessage(msgId, cliMsgId)
                }
            }

            Rectangle {
                id: typingIndicatorPill
                objectName: "typingPill"
                anchors.left: parent.left
                anchors.bottom: parent.bottom
                anchors.leftMargin: 16
                anchors.bottomMargin: 3
                implicitWidth: typingRow.implicitWidth + 20
                width: implicitWidth
                height: Theme.dp(22)
                radius: Theme.dp(11)
                color: ThemeManager.surfaceColor
                border.color: ThemeManager.borderColor
                border.width: 1
                z: 10

                readonly property bool isPartnerTyping: ZaloClient.currentConversationIsTyping
                visible: opacity > 0
                opacity: isPartnerTyping ? 1.0 : 0.0
                Behavior on opacity { NumberAnimation { duration: 180 } }

                RowLayout {
                    id: typingRow
                    anchors.fill: parent
                    anchors.leftMargin: 9
                    anchors.rightMargin: 10
                    spacing: 5

                    Row {
                        spacing: 3
                        Layout.alignment: Qt.AlignVCenter

                        Repeater {
                            model: 3
                            Rectangle {
                                id: dot
                                required property int index
                                readonly property int dotIndex: index
                                width: 4
                                height: 4
                                radius: 2
                                color: Theme.zaloBlue

                                SequentialAnimation on y {
                                    running: typingIndicatorPill.isPartnerTyping && typingIndicatorPill.visible && root.windowShowing
                                    loops: Animation.Infinite
                                    PauseAnimation { duration: dot.dotIndex * 140 }
                                    NumberAnimation { from: 0; to: -3; duration: 240; easing.type: Easing.OutQuad }
                                    NumberAnimation { from: -3; to: 0; duration: 240; easing.type: Easing.InQuad }
                                    PauseAnimation { duration: (2 - dot.dotIndex) * 140 }
                                }
                            }
                        }
                    }

                    Text {
                        textFormat: Text.PlainText
                        text: ZaloClient.currentConversationStatus !== "" ? ZaloClient.currentConversationStatus : I18n.t("Đang soạn tin...", "Typing...")
                        font.family: Theme.fontFamily
                        font.pixelSize: Theme.fontCaption
                        font.italic: true
                        color: Theme.zaloBlue
                    }
                }
            }

        }

        Rectangle {
            Layout.fillWidth: true
            visible: ZaloClient.scheduledMessages.length > 0
            implicitHeight: schedCol.implicitHeight + 12
            color: ThemeManager.surfaceColor
            border.color: ThemeManager.borderColor
            border.width: 1
            ColumnLayout {
                id: schedCol
                anchors.fill: parent
                anchors.margins: 6
                anchors.leftMargin: 14
                spacing: 2
                Repeater {
                    model: ZaloClient.scheduledMessages
                    RowLayout {
                        id: scheduledRow
                        required property var modelData
                        Layout.fillWidth: true
                        spacing: 8
                        ZIcon { name: "reminder"; size: 14; color: JsonField.str(scheduledRow.modelData, "state") === "failed" ? Theme.badgeRed : Theme.zaloBlue }
                        Text {
                            textFormat: Text.PlainText
                            Layout.fillWidth: true
                            elide: Text.ElideRight
                            font.family: Theme.fontFamily
                            font.pixelSize: Theme.fontSmall
                            font.weight: Font.Normal
                            color: ThemeManager.textColor
                            text: (JsonField.str(scheduledRow.modelData, "state") === "failed" ? I18n.t("Gửi lỗi · ", "Failed · ")
                                   : JsonField.str(scheduledRow.modelData, "state") === "sending" ? I18n.t("Đang gửi · ", "Sending · ") : "")
                                  + Qt.formatDateTime(new Date(JsonField.num(scheduledRow.modelData, "sendAt")), "HH:mm dd/MM") + " — " + JsonField.str(scheduledRow.modelData, "text")
                        }
                        Text {
                            visible: JsonField.str(scheduledRow.modelData, "state") !== "sending"
                            text: I18n.t("Hủy", "Cancel")
                            font.family: Theme.fontFamily
                            font.pixelSize: Theme.fontSmall
                            color: Theme.zaloBlue
                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: ZaloClient.cancelScheduledMessage(JsonField.str(scheduledRow.modelData, "id"))
                            }
                        }
                    }
                }
            }
        }

        Rectangle {
            Layout.fillWidth: true
            visible: ZaloClient.replyTarget.id !== undefined
            implicitHeight: Theme.dp(48)
            color: ThemeManager.surfaceColor
            border.color: ThemeManager.borderColor
            border.width: 1
            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: Theme.dp(14)
                anchors.rightMargin: Theme.dp(10)
                spacing: Theme.dp(10)
                Rectangle { Layout.preferredWidth: Theme.dp(3); Layout.fillHeight: true; Layout.topMargin: Theme.dp(8); Layout.bottomMargin: Theme.dp(8); color: Theme.zaloBlue }
                ZIcon { name: "reply"; size: 16; color: Theme.zaloBlue }
                Item {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    ColumnLayout {
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 1
                        Text {
                            textFormat: Text.PlainText
                            Layout.fillWidth: true
                            elide: Text.ElideRight
                            font.family: Theme.fontFamily
                            font.pixelSize: Theme.fontSmall
                            font.weight: Font.DemiBold
                            color: ThemeManager.textColor
                            text: I18n.t("Trả lời ", "Replying to ") + (ZaloClient.replyTarget.senderName || "")
                        }
                        Text {
                            textFormat: Text.PlainText
                            Layout.fillWidth: true
                            elide: Text.ElideRight
                            font.family: Theme.fontFamily
                            font.pixelSize: Theme.fontSmall
                            color: ThemeManager.secondaryTextColor
                            text: ZaloClient.replyTarget.text || ""
                        }
                    }
                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            if (ZaloClient.replyTarget.id)
                                root.jumpToMessage(ZaloClient.replyTarget.id, "");
                        }
                    }
                }
                ZIconButton {
                    Layout.preferredWidth: Theme.dp(24)
                    Layout.preferredHeight: Theme.dp(24)
                    iconName: "close"
                    iconSize: 14
                    iconColor: ThemeManager.secondaryTextColor
                    tooltip: I18n.t("Hủy trả lời", "Cancel reply")
                    onClicked: ZaloClient.clearReplyTarget()
                }
            }
        }

        Rectangle {
            id: draftAttachmentsBar
            Layout.fillWidth: true
            visible: draftAttachmentsModel.count > 0 && ZaloClient.composerLockReason === ""
            implicitHeight: Theme.dp(76)
            color: ThemeManager.surfaceColor
            border.color: ThemeManager.borderColor
            border.width: 1

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 14
                anchors.rightMargin: 14
                spacing: 10

                Text {
                    textFormat: Text.PlainText
                    text: I18n.t("Đính kèm:", "Attachments:") + " (" + draftAttachmentsModel.count + ")"
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.fontSmall
                    font.weight: Font.DemiBold
                    color: ThemeManager.secondaryTextColor
                }

                ListView {
                    id: draftList
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    orientation: ListView.Horizontal
                    spacing: 8
                    clip: true
                    model: draftAttachmentsModel
                    delegate: Rectangle {
                        id: draftChip
                        required property string url
                        required property string name
                        required property bool isImage
                        required property bool isVideo
                        required property int index
                        width: draftChip.isImage ? Theme.dp(56) : Math.min(Theme.dp(180), draftNameText.implicitWidth + Theme.dp(48))
                        height: Theme.dp(56)
                        anchors.verticalCenter: parent.verticalCenter
                        radius: Theme.dp(6)
                        color: ThemeManager.hoverColor
                        border.color: ThemeManager.borderColor
                        border.width: 1
                        clip: true

                        Image {
                            visible: draftChip.isImage
                            anchors.fill: parent
                            source: draftChip.isImage ? draftChip.url : ""
                            fillMode: Image.PreserveAspectCrop
                            asynchronous: true
                            sourceSize.width: 112
                            sourceSize.height: 112
                        }

                        RowLayout {
                            visible: !draftChip.isImage
                            anchors.fill: parent
                            anchors.leftMargin: Theme.dp(8)
                            anchors.rightMargin: Theme.dp(24)
                            spacing: Theme.dp(6)
                            ZIcon {
                                name: draftChip.isVideo ? "video" : "file"
                                size: 18
                                color: Theme.zaloBlue
                            }
                            Text {
                                textFormat: Text.PlainText
                                id: draftNameText
                                Layout.fillWidth: true
                                text: draftChip.name
                                font.family: Theme.fontFamily
                                font.pixelSize: Theme.fontCaption
                                color: ThemeManager.textColor
                                elide: Text.ElideMiddle
                            }
                        }

                        Rectangle {
                            anchors.top: parent.top
                            anchors.right: parent.right
                            anchors.margins: Theme.dp(2)
                            width: Theme.dp(18)
                            height: Theme.dp(18)
                            radius: width / 2
                            color: removeDraftMouse.containsMouse ? Theme.badgeRed : "#99000000"
                            ZIcon { anchors.centerIn: parent; name: "close"; size: 10; color: "#FFFFFF" }
                            MouseArea {
                                id: removeDraftMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: root.removeDraftAttachment(draftChip.index)
                            }
                        }
                    }
                }

                ZButton {
                    variant: "danger"
                    text: I18n.t("Xóa hết", "Clear all")
                    onClicked: draftAttachmentsModel.clear()
                }
            }
        }

        Rectangle {
            id: blockedBanner
            objectName: "blockedBanner"
            visible: ZaloClient.currentConversationBlocked && ZaloClient.composerLockReason === ""
            Layout.fillWidth: true
            Layout.preferredHeight: blockedRow.implicitHeight + 16
            color: ThemeManager.hoverColor

            RowLayout {
                id: blockedRow
                anchors.fill: parent
                anchors.leftMargin: 16
                anchors.rightMargin: 16
                spacing: 12
                ZIcon { name: "block"; size: 16; color: ThemeManager.secondaryTextColor }
                Text {
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    text: I18n.t("Bạn đã chặn người này. Người này sẽ không thể trả lời tin nhắn của bạn",
                                 "You blocked this person. They can't reply to your messages")
                    wrapMode: Text.Wrap
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.fontBody
                    color: ThemeManager.textColor
                }
                ZButton {
                    variant: "secondary"
                    text: I18n.t("Bỏ chặn", "Unblock")
                    onClicked: ZaloClient.unblockUser(ZaloClient.currentConversationId)
                }
            }
        }

        Rectangle {
            id: composerLockBar
            objectName: "composerLockBar"
            visible: ZaloClient.composerLockReason !== ""
            Layout.fillWidth: true
            Layout.preferredHeight: 64
            color: ThemeManager.surfaceColor

            Rectangle {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                height: 1
                color: ThemeManager.dividerColor
            }

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 16
                anchors.rightMargin: 16
                spacing: 12
                ZIcon { name: "lock"; size: 16; color: ThemeManager.secondaryTextColor }
                Text {
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    text: ZaloClient.composerLockReason
                    wrapMode: Text.Wrap
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.fontBody
                    color: ThemeManager.secondaryTextColor
                }
                ZButton {
                    visible: ZaloClient.composerLockDeletable
                    variant: "danger"
                    text: I18n.t("Xóa trò chuyện", "Delete conversation")
                    onClicked: ZaloClient.deleteConversationWithUndo(ZaloClient.currentConversationId)
                }
            }
        }

        Rectangle {
            id: selectionBar
            objectName: "selectionBar"
            visible: root.selectionMode
            Layout.fillWidth: true
            Layout.preferredHeight: Theme.dp(56)
            color: ThemeManager.surfaceColor
            Rectangle { anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top; height: 1; color: ThemeManager.dividerColor }
            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: Theme.dp(12)
                anchors.rightMargin: Theme.dp(12)
                spacing: Theme.dp(8)
                ZIconButton {
                    iconName: "close"
                    iconSize: 16
                    tooltip: I18n.t("Thoát chế độ chọn", "Exit selection")
                    onClicked: root.exitSelection()
                }
                Text {
                    Layout.fillWidth: true
                    text: I18n.t("Đã chọn %1", "%1 selected").arg(root.selectedIds.length)
                    elide: Text.ElideRight
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.fontBodyLarge
                    font.weight: Font.DemiBold
                    color: ThemeManager.textColor
                }
                ZIconButton {
                    objectName: "selectionCopyButton"
                    enabled: root.selectedIds.length > 0
                    iconName: "copy"
                    tooltip: I18n.t("Sao chép", "Copy")
                    onClicked: {
                        if (root.copiedText().length > 0) ZaloClient.showNotice(I18n.t("Đã sao chép", "Copied"));
                        root.exitSelection();
                    }
                }
                ZIconButton {
                    objectName: "selectionForwardButton"
                    enabled: root.selectedIds.length > 0
                    iconName: "forward"
                    tooltip: I18n.t("Chuyển tiếp", "Forward")
                    onClicked: {
                        ZaloClient.openForwardModalMulti(root.selectedIds);
                        root.exitSelection();
                    }
                }
                ZIconButton {
                    objectName: "selectionDeleteButton"
                    enabled: root.selectedIds.length > 0
                    iconName: "trash"
                    tooltip: I18n.t("Xóa ở phía tôi", "Delete for me")
                    onClicked: root.deleteSelectedPopup().open()
                }
            }
        }

        Rectangle {
            id: composerBox
            objectName: "composerBox"
            visible: ZaloClient.composerLockReason === "" && !root.selectionMode
            Layout.fillWidth: true
            readonly property real textAreaHeight: root.isEditorExpanded
                ? Math.min(Theme.dp(230), Math.max(Theme.dp(110), Math.floor(root.height * 0.38)))
                : Math.max(root.composerCompact ? root.composerOneLineHeight : root.composerMinTextHeight,
                           Math.min(root.composerMaxTextHeight, msgInput.contentHeight + Theme.dp(16)))
            readonly property real barsHeight: (root.isFormattingActive ? Theme.dp(34) : 0) + (ZaloClient.composerUrgency > 0 ? Theme.dp(26) : 0) + (bankChipBar.visible ? bankChipBar.implicitHeight + Theme.dp(4) : 0)
            readonly property real calculatedHeight: root.composerCompact ? barsHeight + textAreaHeight + Theme.dp(4) : Theme.dp(32) + 1 + barsHeight + textAreaHeight + Theme.dp(32)
            height: calculatedHeight
            implicitHeight: calculatedHeight
            Layout.preferredHeight: calculatedHeight

            Behavior on Layout.preferredHeight {
                NumberAnimation { duration: 180; easing.type: Easing.OutCubic }
            }
            color: ThemeManager.surfaceColor

            Rectangle {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                height: 1
                z: 60
                color: ThemeManager.dividerColor
            }

            Rectangle {
                anchors.fill: parent
                z: 50
                visible: ZaloClient.voiceRecorder.recording
                color: ThemeManager.surfaceColor
                MouseArea { anchors.fill: parent }
                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 16
                    anchors.rightMargin: 16
                    spacing: 12
                    Rectangle {
                        width: 12
                        height: 12
                        radius: 6
                        color: Theme.badgeRed
                        SequentialAnimation on opacity {
                            running: ZaloClient.voiceRecorder.recording && root.visible && root.windowShowing
                            loops: Animation.Infinite
                            NumberAnimation { to: 0.25; duration: 600 }
                            NumberAnimation { to: 1.0; duration: 600 }
                        }
                    }
                    Text {
                        Layout.fillWidth: true
                        readonly property int secs: Math.floor(ZaloClient.voiceRecorder.durationMs / 1000)
                        text: I18n.t("Đang ghi âm ", "Recording ") + Math.floor(secs / 60) + ":" + (secs % 60 < 10 ? "0" : "") + (secs % 60)
                              + I18n.t(" · tối đa 5 phút", " · up to 5 minutes")
                        color: ThemeManager.textColor
                        font.family: Theme.fontFamily
                        font.pixelSize: Theme.fontBodyLarge
                    }
                    ZButton {
                        variant: "secondary"
                        text: I18n.t("Hủy", "Cancel")
                        onClicked: ZaloClient.voiceRecorder.cancel()
                    }
                    ZButton {
                        text: I18n.t("Gửi", "Send")
                        onClicked: ZaloClient.voiceRecorder.stop()
                    }
                }
            }

            ColumnLayout {
                anchors.fill: parent
                spacing: 0

                ChatComposerToolbar {
                    visible: !root.composerCompact
                    Layout.fillWidth: true
                    Layout.preferredHeight: Theme.dp(32)
                    overflow: root.composerOverflow
                    emojiPickerOpen: root.emojiPickerOpen
                    emojiPickerTab: root.emojiPickerTab
                    formattingActive: root.isFormattingActive
                    editorExpanded: root.isEditorExpanded
                    moreMenuOpen: root.composerMoreMenuItem !== null && root.composerMoreMenuItem.opened
                    onEmojiPickerRequested: (tab) => root.openEmojiPicker(tab)
                    onImageRequested: imageFileDialog.open()
                    onFileRequested: documentFileDialog.open()
                    onMentionRequested: {
                        msgInput.forceActiveFocus();
                        msgInput.insert(msgInput.cursorPosition, "@");
                    }
                    onReminderRequested: root.openReminder()
                    onQuickMessageRequested: root.openQuickMessage()
                    onDoodleRequested: root.openDrawing()
                    onFormattingToggled: root.isFormattingActive = !root.isFormattingActive
                    onExpandToggled: root.isEditorExpanded = !root.isEditorExpanded
                    onMoreRequested: function(anchor: Item) { root.openComposerMore(anchor); }
                }

                    Item {
                        id: bankChipBar
                        objectName: "bankChip"
                        visible: root.bankHintNumber.length > 0
                        Layout.fillWidth: true
                        Layout.leftMargin: Theme.dp(12)
                        Layout.rightMargin: Theme.dp(12)
                        Layout.topMargin: Theme.dp(4)
                        implicitHeight: bankRow.implicitHeight + Theme.dp(14)
                        Layout.preferredHeight: visible ? implicitHeight : 0

                        Rectangle {
                            anchors.fill: parent
                            radius: Theme.dp(10)
                            color: Theme.zaloBlueLight
                            visible: !ThemeManager.isDarkMode
                        }

                        Rectangle {
                            anchors.fill: parent
                            radius: Theme.dp(10)
                            color: Theme.zaloBlue
                            opacity: 0.16
                            visible: ThemeManager.isDarkMode
                        }

                        Rectangle {
                            anchors.fill: parent
                            radius: Theme.dp(10)
                            color: "transparent"
                            border.color: ThemeManager.controlBorderColor
                            border.width: 1
                        }

                        RowLayout {
                            id: bankRow
                            anchors.fill: parent
                            anchors.leftMargin: Theme.dp(12)
                            anchors.rightMargin: Theme.dp(8)
                            spacing: Theme.dp(10)

                            BankLogoImage {
                                bin: root.bankHintBin
                                logoHeight: Theme.dp(22)
                                Layout.alignment: Qt.AlignVCenter
                            }
                            ColumnLayout {
                                Layout.fillWidth: true
                                Layout.minimumWidth: 0
                                spacing: 0
                                Text {
                                    Layout.fillWidth: true
                                    textFormat: Text.PlainText
                                    elide: Text.ElideRight
                                    text: root.bankHintName.length > 0 ? root.bankHintName
                                                                       : I18n.t("Chưa rõ ngân hàng", "Bank not recognised")
                                    font.family: Theme.fontFamily
                                    font.pixelSize: Theme.fontCaption
                                    font.weight: Font.DemiBold
                                    color: Theme.zaloBlueTonalText
                                }
                                Text {
                                    Layout.fillWidth: true
                                    textFormat: Text.PlainText
                                    elide: Text.ElideRight
                                    text: root.bankHintNumber
                                    font.family: Theme.fontFamily
                                    font.pixelSize: Theme.fontBody
                                    font.weight: Font.Bold
                                    color: ThemeManager.textColor
                                }
                            }

                            ZButton {
                                objectName: "bankChipSend"
                                variant: "primary"
                                iconName: "send"
                                enabled: root.bankHintBin > 0 && ZaloClient.currentConversationId !== ""
                                text: I18n.t("Gửi thẻ", "Send card")
                                onClicked: {
                                    ZaloClient.sendBankCard(root.bankHintBin, root.bankHintNumber, root.bankHintHolder);
                                    msgInput.clear();
                                }
                            }
                            ZButton {
                                objectName: "bankChipSave"
                                variant: "secondary"
                                text: I18n.t("Lưu tài khoản", "Save account")
                                onClicked: ZaloClient.ui.openBankAccounts(msgInput.text)
                            }
                        }
                    }

                    Rectangle {
                        objectName: "urgencyChip"
                        visible: ZaloClient.composerUrgency > 0
                        Layout.fillWidth: true
                        Layout.preferredHeight: visible ? 26 : 0
                        color: "transparent"
                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 14
                            anchors.rightMargin: 12
                            spacing: 6
                            Rectangle {
                                implicitWidth: urgencyChipText.implicitWidth + 12
                                implicitHeight: 20
                                radius: 10
                                color: ZaloClient.composerUrgency === 2 ? Theme.badgeRed : "#F59E0B"
                                Text {
                                    textFormat: Text.PlainText
                                    id: urgencyChipText
                                    anchors.centerIn: parent
                                    text: ZaloClient.composerUrgency === 2 ? I18n.t("Tin nhắn Khẩn cấp", "Urgent message")
                                                                           : I18n.t("Tin nhắn Quan trọng", "Important message")
                                    font.family: Theme.fontFamily
                                    font.pixelSize: Theme.fontCaption
                                    font.weight: Font.DemiBold
                                    color: ZaloClient.composerUrgency === 2 ? Theme.textOnColor : Theme.textOnWarning
                                }
                            }
                            ZIconButton {
                                iconName: "close"
                                iconSize: 12
                                tooltip: I18n.t("Bỏ đánh dấu", "Remove mark")
                                onClicked: ZaloClient.setComposerUrgency(0)
                            }
                            Item { Layout.fillWidth: true }
                        }
                    }

                    Rectangle {
                        id: rtfToolbar
                        objectName: "formatToolbar"
                        Layout.fillWidth: true
                        Layout.preferredHeight: root.isFormattingActive ? Theme.dp(34) : 0
                        visible: root.isFormattingActive || Layout.preferredHeight > 0
                        clip: true
                        color: ThemeManager.cardBackgroundColor
                        border.color: ThemeManager.borderColor
                        border.width: 1

                        Behavior on Layout.preferredHeight {
                            NumberAnimation { duration: 160; easing.type: Easing.OutCubic }
                        }

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: Theme.dp(10)
                            anchors.rightMargin: Theme.dp(10)
                            spacing: Theme.dp(4)

                            Repeater {
                                model: fmtToolbarModel
                                delegate: Rectangle {
                                    id: fmtButton
                                    required property string st
                                    required property string icon
                                    required property string vi
                                    required property string en
                                    readonly property var fmtState: ZaloClient.composer.active
                                    readonly property string fmtColor: JsonField.str(fmtButton.fmtState, "color")
                                    readonly property bool on: fmtButton.st === "lst_1" || fmtButton.st === "lst_2"
                                                               ? JsonField.str(fmtButton.fmtState, "list") === fmtButton.st
                                                               : fmtButton.st === "ind_inc" ? JsonField.num(fmtButton.fmtState, "indent") > 0
                                                               : fmtButton.st === "size" ? JsonField.str(fmtButton.fmtState, "size").length > 0
                                                               : fmtButton.st === "color" ? fmtButton.fmtColor.length > 0
                                                               : JsonField.flag(fmtButton.fmtState, fmtButton.st)
                                    Layout.preferredWidth: Theme.dp(26)
                                    Layout.preferredHeight: Theme.dp(26)
                                    radius: Theme.dp(4)
                                    color: fmtButton.on ? ThemeManager.selectedColor
                                           : fmtMouse.pressed ? ThemeManager.selectedColor
                                           : fmtMouse.containsMouse ? ThemeManager.hoverColor : ThemeManager.hoverClearColor
                                    ZIcon {
                                        anchors.centerIn: parent
                                        name: fmtButton.icon
                                        size: 16
                                        color: fmtButton.st === "color" && fmtButton.fmtColor.length > 2
                                               ? "#" + TextUtils.substring(fmtButton.fmtColor, 2, fmtButton.fmtColor.length)
                                               : (fmtButton.on ? ThemeManager.textColor : ThemeManager.secondaryTextColor)
                                    }
                                    MouseArea {
                                        id: fmtMouse
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: {
                                            const st = fmtButton.st;
                                            if (st === "size") root.openFormatPopup(root.fontSizeMenu(), fmtButton);
                                            else if (st === "color") root.openFormatPopup(root.textColorMenu(), fmtButton);
                                            else if (st === "lst_1" || st === "lst_2") root.toggleList(st);
                                            else if (st === "ind_inc") root.changeIndent(1);
                                            else if (st === "ind_dec") root.changeIndent(-1);
                                            else if (st === "undo") { msgInput.undo(); msgInput.forceActiveFocus(); }
                                            else if (st === "redo") { msgInput.redo(); msgInput.forceActiveFocus(); }
                                            else if (st === "clear") root.clearFormatting();
                                            else root.applyStyle(st);
                                        }
                                        ZTip {
                                            shown: fmtMouse.containsMouse
                                            openDelay: 300
                                            text: I18n.t(fmtButton.vi, fmtButton.en)
                                                  + (fmtButton.st === "undo" ? " (" + root.undoShortcut + ")"
                                                     : fmtButton.st === "redo" ? " (" + root.redoShortcut + ")" : "")
                                        }
                                    }
                                }
                            }

                            Item { Layout.fillWidth: true }

                            ZIconButton {
                                objectName: "formatToolbarClose"
                                iconName: "close"
                                iconSize: 14
                                width: Theme.dp(24)
                                height: Theme.dp(24)
                                tooltip: I18n.t("Tắt định dạng tin nhắn", "Hide message formatting")
                                onClicked: root.isFormattingActive = false
                            }
                        }
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        spacing: 0

                        ZIconButton {
                            id: attachButton
                            objectName: "composerAttachButton"
                            visible: root.composerCompact
                            Layout.alignment: Qt.AlignVCenter
                            Layout.leftMargin: Theme.dp(6)
                            iconName: "more_horiz"
                            iconFilled: false
                            onHoveredChanged: {
                                // Touch: a press briefly reports "hovered" and the release
                                // clears it, so hover must never open or close this menu on
                                // mobile — the tap handler below toggles it instead.
                                if (mainWindow.isMobile) return;
                                if (hovered && root.composerCompact && !(root.composerMoreMenuItem && root.composerMoreMenuItem.opened)) root.openComposerMore(attachButton);
                                else if (!hovered && root.composerMoreMenuItem) root.composerMoreMenuItem.scheduleClose();
                            }
                            onClicked: {
                                // Touch has no hover to close with, so the same button toggles.
                                if (mainWindow.isMobile && root.composerMoreMenuItem && root.composerMoreMenuItem.opened) {
                                    root.composerMoreMenuItem.close();
                                    return;
                                }
                                root.openComposerMore(attachButton);
                            }
                        }

                    Item {
                        Layout.fillWidth: true
                        Layout.fillHeight: true

                        MouseArea {
                            objectName: "msgInputPadding"
                            anchors.fill: parent
                            cursorShape: Qt.IBeamCursor
                            acceptedButtons: Qt.LeftButton
                            onPressed: {
                                if (!msgInput.activeFocus) msgInput.cursorPosition = msgInput.length;
                                msgInput.forceActiveFocus();
                            }

                        Text {
                            id: composerHintLabel
                            visible: root.composerCompact && msgInput.length === 0 && msgInput.preeditText.length === 0
                                && parent.width > composerHintMetrics.advanceWidth + Theme.dp(24)
                            anchors.verticalCenter: parent.verticalCenter
                            anchors.left: parent.left
                            anchors.leftMargin: Theme.dp(12)
                            text: composerHintMetrics.text
                            color: ThemeManager.placeholderColor
                            font: composerHintMetrics.font
                            textFormat: Text.PlainText
                        }
                        }

                        Flickable {
                            id: flickArea
                            anchors.fill: parent
                            anchors.leftMargin: Theme.dp(12)
                            anchors.rightMargin: Theme.dp(12)
                            anchors.topMargin: root.composerCompact ? Math.max(0, (parent.height - msgInput.contentHeight) / 2) : Theme.dp(6)
                            anchors.bottomMargin: root.composerCompact ? Math.max(0, (parent.height - msgInput.contentHeight) / 2) : Theme.dp(4)
                            contentWidth: width
                            contentHeight: msgInput.contentHeight
                            clip: true

                            T.TextArea.flickable: ZTextArea {
                                id: msgInput
                                ZEditMenu {
                                    id: msgInputEditMenu
                                    target: msgInput
                                    formattingEnabled: true
                                    onFormatStyleRequested: (st) => root.applyStyle(st)
                                    onFormatListRequested: (st) => root.toggleList(st)
                                    onClearFormattingRequested: root.clearFormatting()
                                }
                                TapHandler {
                                    // Desktop right-click edit menu; Android shows
                                    // the native text-selection toolbar instead.
                                    enabled: !mainWindow.isMobile
                                    acceptedButtons: Qt.RightButton
                                    onTapped: (point) => msgInputEditMenu.openAt(point.position)
                                }
                                objectName: "msgInput"
                                wrapMode: TextEdit.Wrap
                                color: ThemeManager.textColor
                                font.family: Theme.fontFamily
                                font.pixelSize: Theme.fontSubtitle
                                persistentSelection: true
                                Component.onCompleted: ZaloClient.composer.attach(msgInput.textDocument, msgInput)
                                onCursorRectangleChanged: {
                                    const r = msgInput.cursorRectangle;
                                    if (r.y < flickArea.contentY) flickArea.contentY = r.y;
                                    else if (r.y + r.height > flickArea.contentY + flickArea.height)
                                        flickArea.contentY = r.y + r.height - flickArea.height;
                                }
                                onSelectionStartChanged: ZaloClient.composer.refresh(msgInput.selectionStart, msgInput.selectionEnd)
                                onSelectionEndChanged: ZaloClient.composer.refresh(msgInput.selectionStart, msgInput.selectionEnd)
                                padding: 0
                                background: null
                                placeholderText: root.composerCompact
                                    ? ""
                                    : I18n.t("Nhập @, tin nhắn tới ", "Type @, message to ") + ZaloClient.currentConversationName
                                placeholderTextColor: ThemeManager.placeholderColor

                                Keys.onPressed: function(event) {
                                    if ((event.modifiers & Qt.ControlModifier) && event.key === Qt.Key_V) {
                                        if (ZaloClient.pasteClipboardToDraft()) {
                                            event.accepted = true;
                                            return;
                                        }
                                    } else if (event.key === Qt.Key_Escape && draftAttachmentsModel.count > 0) {
                                        root.removeDraftAttachment(draftAttachmentsModel.count - 1);
                                        event.accepted = true;
                                        return;
                                    } else if ((event.modifiers & Qt.ControlModifier) && event.key === Qt.Key_B) {
                                        event.accepted = true;
                                        root.applyStyle("b");
                                    } else if ((event.modifiers & Qt.ControlModifier) && event.key === Qt.Key_I) {
                                        event.accepted = true;
                                        root.applyStyle("i");
                                    } else if ((event.modifiers & Qt.ControlModifier) && event.key === Qt.Key_U) {
                                        event.accepted = true;
                                        root.applyStyle("u");
                                    } else if ((event.modifiers & Qt.ControlModifier) && (event.modifiers & Qt.ShiftModifier) && event.key === Qt.Key_X) {
                                        event.accepted = true;
                                        root.applyStyle("s");
                                    } else if ((event.modifiers & Qt.ControlModifier) && (event.modifiers & Qt.ShiftModifier) && event.key === Qt.Key_N) {
                                        event.accepted = true;
                                        root.clearFormatting();
                                    } else if ((event.modifiers & Qt.ControlModifier) && (event.modifiers & Qt.ShiftModifier) && event.key === Qt.Key_Z) {
                                        event.accepted = true;
                                        msgInput.redo();
                                    } else if ((event.modifiers & Qt.ControlModifier) && event.key === Qt.Key_Z) {
                                        event.accepted = true;
                                        msgInput.undo();
                                    } else if ((event.modifiers & Qt.ControlModifier) && event.key === Qt.Key_Y) {
                                        event.accepted = true;
                                        msgInput.redo();
                                    } else if (event.modifiers === Qt.NoModifier && event.key === Qt.Key_PageUp) {
                                        messageList.scrollMessagesBy(-Math.max(Theme.dp(120), messageList.height * 0.85));
                                        event.accepted = true;
                                    } else if (event.modifiers === Qt.NoModifier && event.key === Qt.Key_PageDown) {
                                        messageList.scrollMessagesBy(Math.max(Theme.dp(120), messageList.height * 0.85));
                                        event.accepted = true;
                                    }
                                }

                                onTextChanged: {
                                    root.updateSuggestions();
                                    root.refreshBankHint();
                                    if (!root.loadingDraft) {
                                        draftSaveTimer.restart();
                                        if (msgInput.activeFocus && (msgInput.text.length > 0 || msgInput.preeditText.length > 0)) {
                                            ZaloClient.notifyTyping();
                                        }
                                    }
                                }
                                onPreeditTextChanged: {
                                    root.updateSuggestions();
                                    if (!root.loadingDraft && msgInput.activeFocus && msgInput.preeditText.length > 0) {
                                        ZaloClient.notifyTyping();
                                    }
                                }
                                onCursorPositionChanged: {
                                    ZaloClient.composer.refresh(msgInput.selectionStart, msgInput.selectionEnd);
                                    if (root.suggestMode !== "") root.updateSuggestions();
                                }
                                Keys.onUpPressed: function(event) {
                                    if (root.suggestCount === 0) { event.accepted = false; return; }
                                    root.suggestIndex = (root.suggestIndex + root.suggestCount - 1) % root.suggestCount;
                                }
                                Keys.onDownPressed: function(event) {
                                    if (root.suggestCount === 0) { event.accepted = false; return; }
                                    root.suggestIndex = (root.suggestIndex + 1) % root.suggestCount;
                                }
                                Keys.onTabPressed: function(event) {
                                    if (root.suggestCount === 0) { event.accepted = false; return; }
                                    root.acceptSuggestion(root.suggestIndex);
                                }

                                Keys.onReturnPressed: function(event) {
                                    root.handleComposerReturn(event);
                                }
                                Keys.onEnterPressed: function(event) {
                                    root.handleComposerReturn(event);
                                }
                                Keys.onEscapePressed: function(event) {
                                    if (root.suggestCount > 0) {
                                        event.accepted = true;
                                        root.closeSuggestions();
                                        return;
                                    }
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

                        ZPopup {
                            id: gifSuggestPopup
                            margins: Theme.dp(8)
                            visible: root.suggestMode === "gif" && msgInput.activeFocus
                            x: Theme.dp(12)
                            y: Math.max(-composerBox.y + Theme.dp(8), -height - Theme.dp(8))
                            width: Math.min(Theme.dp(360), parent.width - Theme.dp(24))
                            height: Math.max(Theme.dp(160), Math.min(Theme.dp(300), root.height - Theme.dp(96)))
                            padding: Theme.dp(4)
                            focus: false
                            closePolicy: T.Popup.NoAutoClose
                            background: Rectangle {
                                color: ThemeManager.surfaceColor
                                border.color: ThemeManager.borderColor
                                border.width: 1
                                radius: Theme.dp(8)
                            }
                            GridView {
                                id: gifSuggestGrid
                                objectName: "gifSuggestGrid"
                                anchors.fill: parent
                                clip: true
                                boundsBehavior: Flickable.StopAtBounds
                                cellWidth: Math.floor(width / 2)
                                cellHeight: Math.floor(cellWidth * 0.75)
                                model: root.suggestItems
                                currentIndex: root.suggestIndex
                                onCurrentIndexChanged: positionViewAtIndex(currentIndex, GridView.Contain)
                                delegate: Rectangle {
                                    id: gifSugCell
                                    required property var modelData
                                    required property int index
                                    width: GridView.view.cellWidth
                                    height: GridView.view.cellHeight
                                    radius: Theme.dp(6)
                                    clip: true
                                    color: gifSugCell.index === root.suggestIndex || gifSugMouse.containsMouse ? ThemeManager.hoverColor : ThemeManager.hoverClearColor
                                    AnimatedImage {
                                        anchors.fill: parent
                                        anchors.margins: Theme.dp(4)
                                        source: JsonField.str(gifSugCell.modelData, "preview")
                                        fillMode: Image.PreserveAspectCrop
                                        asynchronous: true
                                        cache: false
                                        playing: gifSuggestPopup.visible
                                    }
                                    MouseArea {
                                        id: gifSugMouse
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: root.acceptSuggestion(gifSugCell.index)
                                    }
                                }
                            }
                            ZEmptyState {
                                anchors.centerIn: parent
                                width: parent.width - Theme.dp(24)
                                visible: root.suggestCount === 0
                                busy: ZaloClient.gifLoading
                                iconName: "gif"
                                title: ZaloClient.gifLoading ? ""
                                       : !ZaloClient.isLoggedIn ? I18n.t("Cần kết nối tới Zalo để dùng ảnh GIF.", "Connect to Zalo to use GIFs.")
                                       : I18n.t("Không tìm thấy ảnh GIF phù hợp.", "No matching GIFs.")
                            }
                        }

                        ChatSuggestPopup {
                            count: root.suggestCount
                            mode: root.suggestMode
                            items: root.suggestItems
                            index: root.suggestIndex
                            composerFocused: msgInput.activeFocus
                            composerY: composerBox.y
                            areaHeight: root.height
                            onChosen: function(index) { root.acceptSuggestion(index); }
                        }
                    }

                        ZIconButton {
                            id: emojiButton
                            objectName: "composerEmojiButton"
                            visible: root.composerCompact
                            Layout.alignment: Qt.AlignVCenter
                            iconName: "sticker"
                            onHoveredChanged: {
                                // Touch: hover flips on press and back off on release, which
                                // would open and immediately dismiss the picker.
                                if (mainWindow.isMobile) return;
                                if (hovered && root.composerCompact && !root.emojiPickerOpen) root.openEmojiPicker(0);
                                else if (!hovered && root.emojiPickerOpen) emojiLeaveTimer.restart();
                            }
                            onClicked: {
                                if (mainWindow.isMobile && root.emojiPickerOpen) {
                                    root.closeEmojiPicker();
                                    return;
                                }
                                root.openEmojiPicker(0);
                            }
                        }

                        ComposerSendButtons {
                            visible: root.composerCompact
                            Layout.alignment: Qt.AlignVCenter
                            Layout.rightMargin: Theme.dp(6)
                            hasDraft: root.hasComposerDraft
                            onSendRequested: root.sendComposer()
                        }
                    }

                    Rectangle {
                        Layout.fillWidth: true
                        visible: !root.composerCompact
                        Layout.preferredHeight: 1
                        color: ThemeManager.dividerColor
                    }

                    Rectangle {
                        Layout.fillWidth: true
                        visible: !root.composerCompact
                        Layout.preferredHeight: Theme.dp(32)
                        color: "transparent"

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: Theme.dp(12)
                            anchors.rightMargin: Theme.dp(12)
                            spacing: Theme.dp(8)

                            Text {
                                Layout.fillWidth: true
                                text: I18n.t("Nhấn Enter để gửi, Shift + Enter để xuống dòng", "Press Enter to send, Shift + Enter for new line")
                                elide: Text.ElideRight
                                font.family: Theme.fontFamily
                                font.pixelSize: Theme.fontCaption
                                color: ThemeManager.secondaryTextColor
                                visible: root.width >= Theme.dp(420) && (msgInput.activeFocus || msgInput.text.length > 0 || msgInput.preeditText.length > 0)
                            }

                            Item { Layout.fillWidth: true }

                            ComposerSendButtons {
                                hasDraft: root.hasComposerDraft
                                onSendRequested: root.sendComposer()
                            }
                        }
                    }
            }
        }
    }

    Item {
        objectName: "conversationInfoSlot"
        visible: ZaloClient.ui.showConversationInfo && !root.infoOverlay
        Layout.fillHeight: true
        Layout.preferredWidth: visible ? root.infoPanelWidth : 0
    }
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
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        anchors.right: parent.right
        width: root.infoPanelWidth
        z: 41
        source: active ? Qt.resolvedUrl("ConversationInfoPanel.qml") : ""
        onLoaded: if (item) item.objectName = "conversationInfoPanel"
    }

    property bool emojiPickerOpen: false
    property int emojiPickerTab: 0
    function openEmojiPicker(tab: int): void {
        root.emojiPickerTab = tab;
        if (root.emojiPickerOpen && emojiPickerLoader.item) {
            (emojiPickerLoader.item as EmojiPickerPopup).tab = tab;
            root.preparePickerTab(tab);
            return;
        }
        root.emojiPickerOpen = true;
    }
    function preparePickerTab(tab: int): void {
        if (tab === 1) ZaloClient.stickers.load();
        else if (tab === 2 && ZaloClient.gifResults.length === 0) ZaloClient.loadGifs("");
    }
    onEmojiPickerOpenChanged: {
        if (emojiPickerOpen) emojiPopup.open();
        else emojiPopup.close();
    }
    function emojiSearchFocused(): bool {
        return emojiPickerLoader.item ? (emojiPickerLoader.item as EmojiPickerPopup).searchFocused : false;
    }
    function closeEmojiPicker(): void {
        root.emojiPickerOpen = false;
    }
    Timer {
        id: emojiLeaveTimer
        interval: 220
        onTriggered: if (!mainWindow.isMobile && !emojiButton.hovered && !emojiPickerHover.hovered && !root.emojiSearchFocused()) root.closeEmojiPicker()
    }
    Connections {
        target: ZaloClient
        function onUserInputReceived(): void {
            // Desktop: close the hover-opened picker once the user types in the
            // composer. On mobile the picker is explicitly opened and typing in
            // its own search bar must not dismiss it.
            if (mainWindow.isMobile) return;
            if (root.emojiPickerOpen && root.composerCompact && !root.emojiSearchFocused()
                    && !(emojiPickerLoader.item && emojiPickerHover.hovered)) root.closeEmojiPicker();
        }
    }
    ZPopup {
        id: emojiPopup
        parent: root
        x: root.composerCompact ? root.chatColumnWidth - width - Theme.menuGap : Theme.menuGap
        y: root.composerCompact ? Math.max(16, root.itemTopInRoot(composerBox) - height - Theme.menuGap) : Math.max(16, root.height - composerBox.height - Theme.menuGap - height)
        width: Math.min(Theme.dp(380), root.chatColumnWidth - 32)
        height: Math.min(root.height - 32, Theme.dp(420))
        padding: 0
        // Android synthesizes Escape when the IME opens (focusing the search
        // bar); CloseOnEscape would instantly close the picker, so drop it on
        // mobile — outside presses still dismiss it.
        closePolicy: mainWindow.isMobile ? T.Popup.CloseOnPressOutside
                                         : (T.Popup.CloseOnEscape | T.Popup.CloseOnPressOutside)
        onClosed: root.emojiPickerOpen = false
        background: Item {}
        contentItem: Loader {
            id: emojiPickerLoader
            active: root.emojiPickerOpen
            anchors.fill: parent
            source: active ? Qt.resolvedUrl("EmojiPickerPopup.qml") : ""
            HoverHandler {
                id: emojiPickerHover
                // Touch taps flip hover on/off in one gesture; the hover-driven
                // auto-close must not run on mobile.
                onHoveredChanged: if (!mainWindow.isMobile && !hovered) emojiLeaveTimer.restart()
            }
            onLoaded: {
                (item as EmojiPickerPopup).tab = root.emojiPickerTab;
                root.preparePickerTab(root.emojiPickerTab);
            }
        }
    }
    Connections {
        target: emojiPickerLoader.item
        ignoreUnknownSignals: true
        function onEmojiSelected(emoji: string): void {
            const pos = msgInput.cursorPosition;
            let text = emoji;
            if (root.suggestSource.isPrintableToken(emoji)) {
                const before = pos > 0 ? msgInput.getText(pos - 1, pos) : "";
                const after = msgInput.getText(pos, pos + 1);
                if (before.length > 0 && !root.suggestSource.hasWhitespace(before)) text = " " + text;
                if (after.length === 0 || !root.suggestSource.hasWhitespace(after)) text = text + " ";
            }
            msgInput.insert(pos, text);
            msgInput.forceActiveFocus();
        }
        function onStickerSelected(sticker: var): void {
            ZaloClient.stickers.send(sticker);
            root.emojiPickerOpen = false;
            msgInput.forceActiveFocus();
        }
        function onGifSelected(url: string): void {
            ZaloClient.sendGifFromUrl(url);
            root.emojiPickerOpen = false;
            msgInput.forceActiveFocus();
        }
    }

    PinDetailHost {
            id: pinDetailHost
            popup: pinDetailPopup
            ZPopup {
                id: pinDetailPopup
                objectName: "pinDetailPopup"
                parent: T.Overlay.overlay
                onAboutToShow: {
                    pinDetailText.deselect();
                    pinDetailFlick.contentY = 0;
                }
                readonly property PinDetailView pinView: ZaloClient.pinDetailView(pinDetailHost.topicId)
                readonly property string fullText: pinView.text
                readonly property string senderName: pinView.senderName
                readonly property int detailType: pinView.detailType
                readonly property int imageCount: pinView.images.length
                readonly property string image: ZaloClient.brokenMediaRevision >= 0 ? pinDetailPopup.firstUsable() : ""
                readonly property bool imageShown: pinDetailImage.status === Image.Ready && root.fileUrlText(pinDetailImage.source).length > 0
                function firstUsable(): string {
                    const list = pinView.images;
                    for (let i = 0; i < list.length; ++i) {
                        const url = list[i].url;
                        if (!ZaloClient.isMediaBroken(url)) return url;
                    }
                    return "";
                }
                function retryImages(): void {
                    const list = pinView.images;
                    for (let i = 0; i < list.length; ++i) ZaloClient.retryMedia(list[i].url);
                }
                readonly property string href: pinView.href
                focus: true
                anchors.centerIn: parent
                width: Math.min(root.width - 32, 520)
                height: Math.min(root.height - 60, pinDetailColumn.implicitHeight + 2 * padding)
                modal: true
                padding: 16
                closePolicy: T.Popup.CloseOnEscape | T.Popup.CloseOnPressOutside
                background: Rectangle { color: ThemeManager.surfaceColor; radius: 12; border.color: ThemeManager.borderColor }
                contentItem: ColumnLayout {
                    id: pinDetailColumn
                    spacing: 12
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 10
                        ZIcon {
                            name: pinDetailPopup.detailType === 3 ? "poll" : (pinDetailPopup.detailType === 1 ? "file" : "chat")
                            size: 20
                            color: pinDetailPopup.detailType === 3 ? Theme.onlineGreen
                                   : (pinDetailPopup.detailType === 1 ? Theme.goldStar : Theme.zaloBlue)
                        }
                        Text {
                            textFormat: Text.PlainText
                            Layout.fillWidth: true
                            text: pinDetailPopup.detailType === 3 ? I18n.t("Bình chọn đã ghim", "Pinned poll")
                                  : (pinDetailPopup.detailType === 1 ? I18n.t("Ghi chú đã ghim", "Pinned note")
                                                                      : I18n.t("Tin nhắn đã ghim", "Pinned message"))
                            font.family: Theme.fontFamily
                            font.pixelSize: Theme.fontSubtitle
                            font.weight: Font.DemiBold
                            color: ThemeManager.textColor
                        }
                        ZIconButton {
                            Layout.preferredWidth: Theme.dp(28)
                            Layout.preferredHeight: Theme.dp(28)
                            iconName: "close"
                            iconSize: 16
                            iconColor: ThemeManager.iconColor
                            tooltip: I18n.t("Đóng", "Close")
                            onClicked: pinDetailPopup.close()
                        }
                    }
                    ZButton {
                        visible: pinDetailPopup.detailType === 3 && pinDetailPopup.pinView.pollId > 0
                        Layout.fillWidth: true
                        variant: "tonal"
                        text: I18n.t("Xem bình chọn", "View poll")
                        onClicked: {
                            ZaloClient.openPollDialog(pinDetailPopup.pinView.pollId, ZaloClient.currentConversationId, false);
                            pinDetailPopup.close();
                        }
                    }
                    Text {
                        textFormat: Text.PlainText
                        Layout.fillWidth: true
                        visible: pinDetailPopup.senderName.length > 0
                        text: I18n.t("Người gửi: ", "From: ") + pinDetailPopup.senderName
                        elide: Text.ElideRight
                        font.family: Theme.fontFamily
                        font.pixelSize: Theme.fontSmall
                        color: ThemeManager.secondaryTextColor
                    }
                    Item {
                        visible: pinDetailPopup.imageCount > 0
                        Layout.preferredWidth: Math.min(pinDetailColumn.width, 360)
                        Layout.preferredHeight: pinDetailPopup.imageShown
                                                ? Math.min(240, pinDetailImage.implicitHeight * width / Math.max(1, pinDetailImage.implicitWidth))
                                                : 96
                        Rectangle {
                            anchors.fill: parent
                            visible: !pinDetailPopup.imageShown
                            radius: 8
                            color: Theme.mediaPlaceholder
                            Column {
                                id: pinImagePlaceholderCol
                                anchors.centerIn: parent
                                spacing: 6
                                ZBusyIndicator {
                                    anchors.horizontalCenter: parent.horizontalCenter
                                    visible: pinDetailImage.status !== Image.Error && pinDetailPopup.image !== ""
                                    running: visible && pinDetailPopup.opened
                                }
                                ZIcon {
                                    anchors.horizontalCenter: parent.horizontalCenter
                                    visible: pinDetailImage.status === Image.Error
                                    name: "image"
                                    size: 28
                                    color: ThemeManager.secondaryTextColor
                                }
                                Text {
                                    textFormat: Text.PlainText
                                    anchors.horizontalCenter: parent.horizontalCenter
                                    text: pinDetailImage.status === Image.Error
                                          ? I18n.t("Ảnh không còn khả dụng · Bấm để thử lại", "Picture no longer available · Click to retry")
                                          : I18n.t("Đang tải ảnh…", "Loading picture…")
                                    font.family: Theme.fontFamily
                                    font.pixelSize: Theme.fontSmall
                                    color: ThemeManager.secondaryTextColor
                                }
                            }
                        }
                        Image {
                            id: pinDetailImage
                            anchors.fill: parent
                            visible: pinDetailPopup.imageShown
                            source: pinDetailPopup.image.length > 0 ? MediaSource.toSource(pinDetailPopup.image) : ""
                            sourceSize.width: 720
                            fillMode: Image.PreserveAspectFit
                            horizontalAlignment: Image.AlignLeft
                            asynchronous: true
                            onStatusChanged: if (status === Image.Error) ZaloClient.markMediaBrokenLater(pinDetailPopup.image)
                        }
                        MouseArea {
                            anchors.fill: parent
                            cursorShape: pinDetailImage.status === Image.Loading ? Qt.BusyCursor : Qt.PointingHandCursor
                            onClicked: {
                                if (pinDetailPopup.imageShown)
                                    ZaloClient.openLink(pinDetailPopup.href.length > 0 ? pinDetailPopup.href : pinDetailPopup.image);
                                else if (pinDetailImage.status !== Image.Loading)
                                    pinDetailPopup.retryImages();
                            }
                        }
                    }
                    Flickable {
                        id: pinDetailFlick
                        visible: pinDetailPopup.fullText.length > 0
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        Layout.preferredHeight: Math.min(pinDetailText.implicitHeight, 360)
                        contentWidth: width
                        contentHeight: pinDetailText.implicitHeight
                        clip: true
                        boundsBehavior: Flickable.StopAtBounds
                        T.ScrollBar.vertical: ZScrollBar { policy: pinDetailFlick.contentHeight > pinDetailFlick.height ? T.ScrollBar.AsNeeded : T.ScrollBar.AlwaysOff }
                        TextEdit {
                            id: pinDetailText
                            width: pinDetailFlick.width - 8
                            text: Theme.linkStyle + ZaloClient.linkifyText(pinDetailPopup.fullText)
                            textFormat: TextEdit.RichText
                            onLinkActivated: function(link) { ZaloClient.openLink(link); }
                            HoverHandler { cursorShape: pinDetailText.hoveredLink.length > 0 ? Qt.PointingHandCursor : Qt.IBeamCursor }
                            readOnly: true
                            selectByMouse: true
                            persistentSelection: true
                            wrapMode: TextEdit.Wrap
                            font.family: Theme.fontFamily
                            font.pixelSize: Theme.fontBodyLarge
                            color: ThemeManager.textColor
                            selectionColor: Theme.zaloBlue
                            selectedTextColor: Theme.textOnColor
                        }
                    }
                    Text {
                        textFormat: Text.PlainText
                        Layout.fillWidth: true
                        visible: pinDetailPopup.href.length > 0 && pinDetailPopup.href !== pinDetailPopup.fullText
                        text: pinDetailPopup.href
                        elide: Text.ElideMiddle
                        font.family: Theme.fontFamily
                        font.pixelSize: Theme.fontSmall
                        font.underline: pinDetailLinkMouse.containsMouse
                        color: Theme.linkColor
                        MouseArea {
                            id: pinDetailLinkMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: ZaloClient.openLink(pinDetailPopup.href)
                        }
                    }
                    Text {
                        textFormat: Text.PlainText
                        Layout.fillWidth: true
                        visible: !pinDetailPopup.pinView.isLocal && pinDetailPopup.pinView.msgId.length > 0
                        text: I18n.t("Tin nhắn gốc không có trong lịch sử đã tải; nội dung lấy từ danh sách ghim.",
                                     "The original message is not in the loaded history; the content comes from the pinboard.")
                        wrapMode: Text.Wrap
                        font.family: Theme.fontFamily
                        font.pixelSize: Theme.fontCaption
                        font.italic: true
                        color: ThemeManager.secondaryTextColor
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8
                        ZButton {
                            variant: "secondary"
                            text: I18n.t("Bỏ ghim", "Unpin")
                            onClicked: { ZaloClient.pins.unpin(pinDetailPopup.pinView.topicId); pinDetailPopup.close(); }
                        }
                        Item { Layout.fillWidth: true }
                        ZButton {
                            visible: pinDetailPopup.pinView.isLocal
                            variant: "secondary"
                            text: I18n.t("Xem trong chat", "Show in chat")
                            onClicked: {
                                if (root.jumpToMessage(pinDetailPopup.pinView.msgId, pinDetailPopup.pinView.cliMsgId)) {
                                    pinDetailPopup.close();
                                    pinBar.expanded = false;
                                }
                            }
                        }
                        ZButton {
                            visible: pinDetailPopup.fullText.length > 0
                            variant: "primary"
                            text: pinDetailText.selectedText.length > 0 ? I18n.t("Sao chép đoạn chọn", "Copy selection")
                                                                         : I18n.t("Sao chép", "Copy")
                            onClicked: root.copyPinText(pinDetailText.selectedText.length > 0 ? pinDetailText.selectedText
                                                                                              : pinDetailPopup.fullText)
                        }
                    }
                }
            }
        }

    function openPinDetail(topicId: string): void {
        if (topicId.length === 0) return;
        pinDetailHost.topicId = "";
        pinDetailHost.topicId = topicId;
        pinDetailPopup.open();
    }

    function copyPinText(text: string): void {
        ZaloClient.copyText(text);
        ZaloClient.showNotice(I18n.t("Đã sao chép", "Copied"));
    }

    Component {
        id: headerMoreMenuComponent
        ZPopupMenu {
            id: headerMoreMenu
            objectName: "headerMoreMenu"
            contentItem: ColumnLayout {
                spacing: Theme.dp(2)
                ZMenuRow {
                    visible: root.headerSearchOverflow
                    icon: "search"
                    label: I18n.t("Tìm kiếm trong tin nhắn", "Search messages")
                    onTriggered: {
                        headerMoreMenu.close();
                        root.openSearch();
                    }
                }
                ZMenuRow {
                    visible: ZaloClient.currentConversationCanCreateGroup
                    icon: "user_add"
                    label: ZaloClient.currentConversationIsGroup
                        ? I18n.t("Thêm thành viên vào nhóm", "Add member to group")
                        : I18n.t("Tạo nhóm với người này", "Create group with this person")
                    onTriggered: {
                        headerMoreMenu.close();
                        if (ZaloClient.currentConversationIsGroup) ZaloClient.ui.openAddMembers(ZaloClient.currentConversationId);
                        else ZaloClient.ui.openCreateGroup();
                    }
                }
                ZMenuRow {
                    icon: "sidebar_panel"
                    label: I18n.t("Thông tin hội thoại", "Conversation info")
                    onTriggered: {
                        headerMoreMenu.close();
                        ZaloClient.ui.toggleConversationInfo();
                    }
                }
            }
        }
    }

    component ComposerMoreMenu: ZPopupMenu {
        id: composerMoreMenu
        objectName: "composerMoreMenu"
        property Item anchorItem: null
        property real anchoredX: 0
        property real anchoredY: 0
        x: root.composerCompact ? Theme.dp(12) : anchoredX
        y: root.composerCompact ? Math.max(8, root.itemTopInRoot(composerBox) - height - Theme.dp(12)) : anchoredY

        function repositionIfOpen(): void {
            if (composerMoreMenu.opened) root.placeComposerMore(composerMoreMenu, composerMoreMenu.anchorItem);
        }
        Connections {
            target: composerMoreMenu.anchorItem
            ignoreUnknownSignals: true
            function onXChanged(): void { composerMoreMenu.repositionIfOpen(); }
            function onYChanged(): void { composerMoreMenu.repositionIfOpen(); }
            function onWidthChanged(): void { composerMoreMenu.repositionIfOpen(); }
            function onHeightChanged(): void { composerMoreMenu.repositionIfOpen(); }
        }
        Connections {
            target: composerBox
            ignoreUnknownSignals: true
            function onYChanged(): void { composerMoreMenu.repositionIfOpen(); }
            function onHeightChanged(): void { composerMoreMenu.repositionIfOpen(); }
        }
        Connections {
            target: root
            function onChatColumnWidthChanged(): void { composerMoreMenu.repositionIfOpen(); }
            function onWidthChanged(): void { composerMoreMenu.repositionIfOpen(); }
            function onHeightChanged(): void { composerMoreMenu.repositionIfOpen(); }
        }
        Connections {
            target: composerMoreMenu
            function onImplicitHeightChanged(): void { composerMoreMenu.repositionIfOpen(); }
        }

        Timer {
            id: leaveTimer
            interval: 220
            onTriggered: if (!mainWindow.isMobile && !attachButton.hovered && !menuHover.hovered) composerMoreMenu.close()
        }
        Connections {
            target: ZaloClient
            function onUserInputReceived(): void {
                if (composerMoreMenu.opened) composerMoreMenu.close();
            }
        }
        function scheduleClose(): void {
            leaveTimer.restart();
        }

        contentItem: ColumnLayout {
            spacing: Theme.dp(2)
            HoverHandler {
                id: menuHover
                onHoveredChanged: if (!mainWindow.isMobile && !hovered) leaveTimer.restart()
            }
            ZMenuRow {
                icon: "image"
                label: I18n.t("Gửi ảnh", "Send image")
                onTriggered: {
                    composerMoreMenu.close();
                    imageFileDialog.open();
                }
            }
            ZMenuRow {
                icon: "clip"
                label: I18n.t("Gửi tệp", "Send file")
                onTriggered: {
                    composerMoreMenu.close();
                    documentFileDialog.open();
                }
            }
            ZMenuRow {
                visible: ZaloClient.currentConversationId !== ""
                icon: "contact_card"
                label: I18n.t("Gửi danh thiếp", "Send a contact card")
                onTriggered: {
                    composerMoreMenu.close();
                    ZaloClient.openSendCardPicker();
                }
            }
            ZMenuRow {
                visible: ZaloClient.currentConversationId !== ""
                icon: "bank"
                label: I18n.t("Gửi thông tin chuyển khoản", "Send bank transfer details")
                onTriggered: {
                    composerMoreMenu.close();
                    ZaloClient.ui.openBankAccounts("");
                }
            }
            ZMenuRow {
                objectName: "composerMoreDoodleRow"
                icon: "edit"
                label: I18n.t("Vẽ hình", "Draw")
                onTriggered: {
                    composerMoreMenu.close();
                    root.openDrawing();
                }
            }
            ZMenuRow {
                visible: ZaloClient.currentConversationIsGroup
                icon: "mention"
                label: I18n.t("Nhắc tên thành viên (@)", "Mention a member (@)")
                onTriggered: {
                    composerMoreMenu.close();
                    msgInput.forceActiveFocus();
                    msgInput.insert(msgInput.cursorPosition, "@");
                }
            }
            ZMenuRow {
                visible: ZaloClient.currentConversationIsGroup
                icon: "poll"
                label: I18n.t("Tạo cuộc bình chọn", "Create poll")
                onTriggered: {
                    composerMoreMenu.close();
                    ZaloClient.ui.openCreatePollModal();
                }
            }
            ZMenuRow {
                icon: "priority_high"
                label: ZaloClient.composerUrgency === 0 ? I18n.t("Đánh dấu tin Quan trọng", "Mark as Important")
                     : ZaloClient.composerUrgency === 1 ? I18n.t("Đánh dấu tin Khẩn cấp", "Mark as Urgent")
                     : I18n.t("Bỏ đánh dấu Khẩn cấp", "Remove Urgent mark")
                onTriggered: {
                    composerMoreMenu.close();
                    ZaloClient.setComposerUrgency((ZaloClient.composerUrgency + 1) % 3);
                }
            }
            ZMenuRow {
                icon: "reminder"
                label: I18n.t("Hẹn giờ gửi tin nhắn", "Schedule message")
                onTriggered: {
                    composerMoreMenu.close();
                    root.openReminder();
                }
            }
            ZMenuRow {
                icon: "quick_message"
                label: I18n.t("Tin nhắn nhanh", "Quick message")
                onTriggered: {
                    composerMoreMenu.close();
                    root.openQuickMessage();
                }
            }
            ZMenuRow {
                objectName: "composerMoreVoiceRow"
                icon: "mic"
                label: I18n.t("Ghi âm tin nhắn thoại", "Record a voice message")
                enabled: ZaloClient.voiceRecorder.available
                onTriggered: {
                    composerMoreMenu.close();
                    ZaloClient.voiceRecorder.start();
                }
            }
            ZMenuRow {
                icon: "format_text"
                label: root.isFormattingActive ? I18n.t("Tắt định dạng tin nhắn", "Hide message formatting")
                                               : I18n.t("Định dạng tin nhắn", "Format message")
                onTriggered: {
                    composerMoreMenu.close();
                    root.isFormattingActive = !root.isFormattingActive;
                }
            }
            ZMenuRow {
                icon: root.isEditorExpanded ? "collapse" : "expand"
                label: root.isEditorExpanded ? I18n.t("Thu gọn ô soạn thảo", "Collapse editor")
                                             : I18n.t("Mở rộng ô soạn thảo", "Expand editor")
                onTriggered: {
                    composerMoreMenu.close();
                    root.isEditorExpanded = !root.isEditorExpanded;
                }
            }
        }
    }

    Component {
        id: composerMoreMenuComponent
        ComposerMoreMenu {}
    }

    PinMenuHost {
            id: pinMenuHost
            popup: pinItemMenu
            ZPopupMenu {
                id: pinItemMenu
                readonly property var topic: pinMenuHost.topic
                readonly property int topicIndex: pinMenuHost.topicIndex
                readonly property string topicId: JsonField.str(pinItemMenu.topic, "id")
                readonly property string topicMsgId: JsonField.str(pinItemMenu.topic, "msgId")
                readonly property string topicCliMsgId: JsonField.str(pinItemMenu.topic, "cliMsgId")
                readonly property string topicTitle: JsonField.str(pinItemMenu.topic, "title")
                contentItem: ColumnLayout {
                    spacing: Theme.dp(2)
                    ZMenuRow {
                        visible: pinItemMenu.topicMsgId.length > 0
                        icon: "open_external"
                        label: I18n.t("Xem trong chat", "Show in chat")
                        onTriggered: {
                            pinItemMenu.close();
                            if (root.jumpToMessage(pinItemMenu.topicMsgId, pinItemMenu.topicCliMsgId))
                                pinBar.expanded = false;
                        }
                    }
                    ZMenuRow {
                        visible: pinItemMenu.topicTitle.length > 0
                        icon: "copy"
                        label: I18n.t("Sao chép", "Copy")
                        onTriggered: {
                            pinItemMenu.close();
                            root.copyPinText(JsonField.str(ZaloClient.pins.detail(pinItemMenu.topicId), "text") || pinItemMenu.topicTitle);
                        }
                    }
                    ZMenuRow {
                        visible: pinItemMenu.topicIndex > 0
                        icon: "vertical_align_top"
                        label: I18n.t("Đưa lên đầu", "Pin to top")
                        onTriggered: { ZaloClient.pins.moveToTop(pinItemMenu.topicId); pinItemMenu.close(); }
                    }
                    ZMenuRow {
                        icon: "pin"
                        danger: true
                        label: I18n.t("Bỏ ghim", "Unpin")
                        onTriggered: { ZaloClient.pins.unpin(pinItemMenu.topicId); pinItemMenu.close(); }
                    }
                }
            }
        }

    function openPinMenu(topic: var, index: int, anchorItem: Item): void {
        pinMenuHost.topic = topic;
        pinMenuHost.topicIndex = index;
        const p = root.mapFromItem(anchorItem, anchorItem.width, anchorItem.height);
        root.placePopup(pinItemMenu, p.x - pinItemMenu.width, p.y + 4);
        pinItemMenu.open();
    }

    Component {
        id: reactionPopupComponent
            ZPopup {
                id: reactionPopup
                focus: true
                anchors.centerIn: parent
                width: Math.min(root.width - 32, 360)
                height: Math.min(root.height - 60, 420)
                modal: true
                padding: 14
                closePolicy: T.Popup.CloseOnEscape | T.Popup.CloseOnPressOutside
                background: Rectangle { color: ThemeManager.surfaceColor; radius: 12; border.color: ThemeManager.borderColor }
                Connections {
                    target: ZaloClient.messageModel
                    enabled: reactionPopup.opened
                    function onDataChanged() { ZaloClient.reactionDetailView(root.reactionMsgId); }
                }
                contentItem: ColumnLayout {
                    spacing: 10
                    RowLayout {
                        Layout.fillWidth: true
                        Text {
                            Layout.fillWidth: true
                            text: I18n.t("Cảm xúc", "Reactions")
                            font.family: Theme.fontFamily
                            font.pixelSize: Theme.fontSubtitle
                            font.weight: Font.DemiBold
                            color: ThemeManager.textColor
                        }
                        ZIconButton {
                            width: Theme.dp(26)
                            height: Theme.dp(26)
                            iconName: "close"
                            iconSize: 14
                            iconColor: ThemeManager.iconColor
                            tooltip: I18n.t("Đóng", "Close")
                            onClicked: reactionPopup.close()
                        }
                    }
                    Flow {
                        Layout.fillWidth: true
                        spacing: Theme.dp(6)
                        visible: root.reactionView.known
                        Repeater {
                            model: root.reactionView.tabs
                            Rectangle {
                                id: tabRect
                                required property ReactionGroupView modelData
                                readonly property bool active: root.reactionTab === modelData.emoji
                                height: Theme.dp(28)
                                width: tabText.implicitWidth + Theme.dp(20)
                                radius: height / 2
                                color: active ? ThemeManager.selectedColor : (tabMouse.containsMouse ? ThemeManager.inputFillHoverColor : ThemeManager.inputFillColor)
                                Text {
                                    textFormat: Text.PlainText
                                    id: tabText
                                    anchors.centerIn: parent
                                    text: (tabRect.modelData.emoji.length > 0 ? tabRect.modelData.emoji : I18n.t("Tất cả", "All")) + " " + tabRect.modelData.count
                                    font.family: Theme.fontFamily
                                    font.pixelSize: Theme.fontSmall
                                    font.weight: tabRect.active ? Font.DemiBold : Font.Normal
                                    color: ThemeManager.textColor
                                }
                                MouseArea { id: tabMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: root.reactionTab = tabRect.modelData.emoji }
                            }
                        }
                    }
                    Text {
                        textFormat: Text.PlainText
                        visible: !root.reactionView.known
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        text: I18n.t("Chưa có danh sách người thả cảm xúc cho tin nhắn này (chỉ có với cảm xúc nhận được khi Zalos đang chạy).",
                                     "Who reacted is not known for this message (only reactions received while Zalos is running).")
                        font.family: Theme.fontFamily
                        font.pixelSize: Theme.fontSmall
                        color: ThemeManager.secondaryTextColor
                    }
                    ListView {
                        id: reactionList
                        T.ScrollBar.vertical: ZScrollBar { policy: T.ScrollBar.AsNeeded }
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        clip: true
                        spacing: 2
                        model: root.reactionView.shownPeople
                        delegate: Rectangle {
                            id: personRow
                            required property ReactionPersonView modelData
                            width: reactionList.width
                            height: Math.max(Theme.dp(46), personRowLayout.implicitHeight + Theme.dp(8))
                            radius: Theme.dp(8)
                            color: personHover.hovered ? ThemeManager.hoverColor : ThemeManager.hoverClearColor
                            HoverHandler { id: personHover }
                            RowLayout {
                                id: personRowLayout
                                anchors.fill: parent
                                anchors.leftMargin: Theme.dp(6)
                                anchors.rightMargin: Theme.dp(6)
                                spacing: Theme.dp(10)
                                ZAvatar { size: 34; avatarUrl: personRow.modelData.avatar; name: personRow.modelData.name }
                                Text {
                                    textFormat: Text.PlainText
                                    Layout.fillWidth: true
                                    text: personRow.modelData.name + (personRow.modelData.isMe ? I18n.t(" (Bạn)", " (You)") : "")
                                    elide: Text.ElideRight
                                    font.family: Theme.fontFamily
                                    font.pixelSize: Theme.fontBody
                                    font.weight: Font.Normal
                                    color: ThemeManager.textColor
                                    MouseArea {
                                        anchors.fill: parent
                                        enabled: !personRow.modelData.isMe
                                        cursorShape: personRow.modelData.isMe ? Qt.ArrowCursor : Qt.PointingHandCursor
                                        onClicked: { reactionPopup.close(); ZaloClient.viewProfile(personRow.modelData.uid); }
                                    }
                                }
                                ZButton {
                                    visible: personRow.modelData.isMe
                                    variant: "secondary"
                                    text: I18n.t("Gỡ", "Remove")
                                    onClicked: ZaloClient.removeMyReaction(root.reactionMsgId)
                                }
                                Text {
                                    textFormat: Text.PlainText
                                    font.family: Theme.fontFamily
                                    text: root.reactionTab.length > 0
                                          ? root.reactionTab + " " + personRow.modelData.countOf(root.reactionTab)
                                          : personRow.modelData.emojis + (personRow.modelData.count > 1 ? " " + personRow.modelData.count : "")
                                    font.pixelSize: Theme.fontSubtitle
                                    color: ThemeManager.secondaryTextColor
                                }
                            }
                        }
                    }
                }
            }
    }

    Component {
        id: seenPopupComponent
            ZPopup {
                id: seenPopup
                focus: true
                anchors.centerIn: parent
                width: Math.min(root.width - 32, 340)
                height: Math.min(root.height - 60, 400)
                modal: true
                padding: 14
                closePolicy: T.Popup.CloseOnEscape | T.Popup.CloseOnPressOutside
                background: Rectangle { color: ThemeManager.surfaceColor; radius: 12; border.color: ThemeManager.borderColor }
                contentItem: ColumnLayout {
                    spacing: 10
                    RowLayout {
                        Layout.fillWidth: true
                        Text {
                            Layout.fillWidth: true
                            text: I18n.t("Người đã xem (%1)", "Seen by (%1)").arg(root.seenDetailsUids.length)
                            font.family: Theme.fontFamily
                            font.pixelSize: Theme.fontSubtitle
                            font.weight: Font.DemiBold
                            color: ThemeManager.textColor
                        }
                        ZIconButton {
                            width: Theme.dp(26)
                            height: Theme.dp(26)
                            iconName: "close"
                            iconSize: 14
                            iconColor: ThemeManager.iconColor
                            tooltip: I18n.t("Đóng", "Close")
                            onClicked: seenPopup.close()
                        }
                    }
                    ListView {
                        id: seenList
                        T.ScrollBar.vertical: ZScrollBar { policy: T.ScrollBar.AsNeeded }
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        clip: true
                        spacing: Theme.dp(2)
                        model: root.seenDetailsUids
                        delegate: Rectangle {
                            id: seenPersonRow
                            required property string modelData
                            readonly property string uid: seenPersonRow.modelData
                            readonly property string name: ZaloClient.displayNameOf(uid) || uid
                            readonly property string avatar: ZaloClient.avatarOf(uid)
                            width: seenList.width
                            height: Math.max(Theme.dp(46), seenRowLayout.implicitHeight + Theme.dp(8))
                            radius: Theme.dp(8)
                            color: seenPersonHover.hovered ? ThemeManager.hoverColor : ThemeManager.hoverClearColor
                            HoverHandler { id: seenPersonHover }
                            RowLayout {
                                id: seenRowLayout
                                anchors.fill: parent
                                anchors.leftMargin: Theme.dp(6)
                                anchors.rightMargin: Theme.dp(6)
                                spacing: Theme.dp(10)
                                ZAvatar {
                                    size: 34
                                    avatarUrl: seenPersonRow.avatar
                                    name: seenPersonRow.name
                                }
                                Text {
                                    textFormat: Text.PlainText
                                    Layout.fillWidth: true
                                    text: seenPersonRow.name
                                    elide: Text.ElideRight
                                    font.family: Theme.fontFamily
                                    font.pixelSize: Theme.fontBody
                                    font.weight: Font.Normal
                                    color: ThemeManager.textColor
                                }
                            }
                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: {
                                    seenPopup.close();
                                    ZaloClient.viewProfile(seenPersonRow.uid);
                                }
                            }
                        }
                    }
                }
            }
    }

    ListModel {
        id: chatMapProvidersModel
        ListElement { provider: "google"; title: "Google Maps"; iconName: "map_google" }
        ListElement { provider: "apple"; title: "Apple Maps"; iconName: "map_apple" }
        ListElement { provider: "osm"; title: "OpenStreetMap"; iconName: "map_osm" }
        ListElement { provider: "here"; title: "HERE WeGo"; iconName: "map_here" }
        ListElement { provider: "waze"; title: "Waze"; iconName: "map_waze" }
        ListElement { provider: "vietmap"; title: "Vietmap"; iconName: "map_vietmap" }
    }

    Component {
        id: mapPickerMenuComponent
        ZPopupMenu {
            id: mapPickerMenu
            objectName: "locationMapPickerMenu"
            minMenuWidth: Theme.dp(180)
            contentItem: ColumnLayout {
                spacing: Theme.dp(2)
                Repeater {
                    model: chatMapProvidersModel
                    delegate: ZMenuRow {
                        id: mapPickRow
                        required property string provider
                        required property string title
                        required property string iconName
                        objectName: "mapPickItem_" + mapPickRow.provider
                        icon: mapPickRow.iconName
                        label: mapPickRow.title
                        onTriggered: {
                            ZaloClient.openLocationInMap(mapPickRow.provider, root.mapPickerLat,
                                                         root.mapPickerLng, root.mapPickerLabel,
                                                         root.mapPickerFallbackHref);
                            mapPickerMenu.close();
                        }
                    }
                }
            }
        }
    }

    Component {
        id: messageMenuComponent
        ChatMessageMenu {
            id: messageMenu
            input: msgInput
            messageId: root.menuMessageId
            messageText: root.menuMessageText
            messageIsMine: root.menuMessageIsMine
            messageType: root.menuMessageType
            messageUrl: root.menuMessageUrl
            onViewerRequested: msgId => root.openViewer(msgId)
            onSelectionRequested: msgId => root.enterSelection(msgId)
            onQuickMessageRequested: text => root.openQuickMessageWithText(text)
            onSaveImageRequested: saveImageDialog.open()
            onSaveFileRequested: saveFileDialog.open()
            onDeleteForEveryoneRequested: msgId => {
                root.deleteEveryoneMsgId = msgId;
                root.deleteEveryonePopup().open();
            }
        }
    }



    component FormatPopup: ZPopupMenu {
        modal: false
        focus: false
    }

    Component {
        id: fontSizePopupComponent
        FormatPopup {
            id: fontSizePopup
            minMenuWidth: Theme.dp(160)
            contentItem: ColumnLayout {
                spacing: Theme.dp(2)
                Repeater {
                    model: fontSizeModel
                    ZMenuRow {
                        required property string vi
                        required property string en
                        required property string st
                        readonly property bool current: (ZaloClient.composer.active.size || "f_") === st
                        checkable: true
                        checked: current
                        label: I18n.t(vi, en)
                        onTriggered: { root.applyStyle(st); fontSizePopup.close(); }
                    }
                }
            }
        }
    }

    Component {
        id: textColorPopupComponent
        FormatPopup {
            id: textColorPopup
            minMenuWidth: 0
            contentItem: RowLayout {
                spacing: Theme.dp(8)
                Repeater {
                    model: textColorModel
                    Rectangle {
                        id: swatch
                        required property string st
                        required property string hex
                        required property string vi
                        required property string en
                        readonly property bool current: (ZaloClient.composer.active.color || "c_") === swatch.st
                        width: Theme.dp(28)
                        height: Theme.dp(28)
                        radius: width / 2
                        color: swatch.hex.length > 0 ? swatch.hex : ThemeManager.textColor
                        border.color: swatch.current ? Theme.zaloBlue : ThemeManager.borderColor
                        border.width: swatch.current ? 2 : 1
                        MouseArea {
                            id: swatchMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: { root.applyStyle(swatch.st); textColorPopup.close(); }
                        }
                        ZTip {
                            shown: swatchMouse.containsMouse
                            text: I18n.t(swatch.vi, swatch.en)
                        }
                    }
                }
            }
        }
    }

    Component {
        id: quickMsgPopupComponent
        ChatQuickMessagePopup {
            host: root
            input: msgInput
        }
    }

    Component {
        id: reminderPopupComponent
        ChatReminderPopup {
            host: root
            input: msgInput
        }
    }


    ZFilePicker {
        id: saveImageDialog
        title: I18n.t("Lưu ảnh", "Save picture")
        fileMode: ZFilePicker.SaveFile
        currentFile: ZaloClient.suggestedMediaSaveUrl(root.menuMessageUrl || "")
        onAccepted: ZaloClient.saveMediaTo(root.menuMessageUrl, root.fileUrlText(selectedFile))
    }

    Component {
        id: deleteEveryoneDialogComponent
        ZConfirmDialog {
            objectName: "deleteEveryoneDialog"
            danger: true
            title: I18n.t("Xóa tin nhắn với mọi người?", "Delete for everyone?")
            okText: I18n.t("Xóa", "Delete")
            Text {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: I18n.t("Tin nhắn sẽ bị xóa khỏi nhóm với tất cả thành viên.", "The message is removed from the group for every member.")
                font.family: Theme.fontFamily
                font.pixelSize: Theme.fontBody
                color: ThemeManager.textColor
            }
            onAccepted: ZaloClient.deleteMessageForEveryone(root.deleteEveryoneMsgId)
        }
    }

    Component {
        id: deleteSelectedDialogComponent
        ZConfirmDialog {
            objectName: "deleteSelectedDialog"
            danger: true
            title: I18n.t("Xóa %1 tin nhắn ở phía bạn?", "Delete %1 messages for you?").arg(root.selectedIds.length)
            okText: I18n.t("Xóa", "Delete")
            Text {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: I18n.t("Người khác vẫn thấy các tin nhắn này.", "Other people still see these messages.")
                font.family: Theme.fontFamily
                font.pixelSize: Theme.fontBody
                color: ThemeManager.textColor
            }
            onAccepted: {
                ZaloClient.deleteMessagesForMe(root.selectedIds);
                root.exitSelection();
            }
        }
    }

    ZFilePicker {
        id: saveFileDialog
        title: I18n.t("Lưu tệp", "Save file")
        fileMode: ZFilePicker.SaveFile
        currentFile: root.menuMessageType === "file" && root.menuMessageText.length > 0
                     ? ZaloClient.downloadFileUrl(root.menuMessageText)
                     : ZaloClient.suggestedMediaSaveUrl(root.menuMessageUrl || "")
        onAccepted: ZaloClient.saveMediaTo(root.menuMessageUrl, root.fileUrlText(selectedFile))
    }

    ZFilePicker {
        id: imageFileDialog
        title: I18n.t("Chọn hình ảnh để gửi", "Select photo to send")
        fileMode: ZFilePicker.OpenFiles
        nameFilters: [I18n.t("Hình ảnh (*.png *.jpg *.jpeg *.gif *.webp *.bmp)", "Images (*.png *.jpg *.jpeg *.gif *.webp *.bmp)"), I18n.t("Tất cả các tệp (*.*)", "All files (*.*)")]
        onAccepted: {
            for (var i = 0; i < selectedFiles.length; i++) {
                root.addDraftFile(root.fileUrlText(selectedFiles[i]));
            }
        }
    }

    ZFilePicker {
        id: documentFileDialog
        title: I18n.t("Chọn tệp tin đính kèm", "Select document to attach")
        fileMode: ZFilePicker.OpenFiles
        nameFilters: [I18n.t("Tất cả các tệp (*.*)", "All files (*.*)")]
        onAccepted: {
            for (var j = 0; j < selectedFiles.length; j++) {
                root.addDraftFile(root.fileUrlText(selectedFiles[j]));
            }
        }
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
