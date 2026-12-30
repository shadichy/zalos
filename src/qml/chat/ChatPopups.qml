pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import Zalos

Item {
    id: popups

    required property real chatColumnWidth
    required property bool headerSearchOverflow
    required property bool canAddMembers
    required property bool toolsOnTop
    required property bool attachHovered
    required property bool isFormattingActive
    required property Item composerBox
    required property ZTextArea input
    required property int selectedCount

    signal searchRequested()
    signal addToGroupsRequested()
    signal imageRequested()
    signal fileRequested()
    signal drawingRequested()
    signal formattingToggleRequested()
    signal styleChosen(string st)
    signal jumpRequested(string msgId, string cliMsgId, int after)
    signal viewerRequested(string msgId)
    signal selectionRequested(string msgId)
    signal saveImageRequested(string url)
    signal saveFileRequested(string url, string name)
    signal deleteSelectedAccepted()

    property string reactionMsgId: ""
    readonly property ReactionDetailView reactionView: popups.reactionMsgId !== "" ? ZaloClient.reactionBoard.detailView(popups.reactionMsgId) : null
    Binding { target: popups.reactionView; when: popups.reactionView !== null; property: "tab"; value: popups.reactionTab }
    property string reactionTab: ""
    property list<string> seenDetailsUids: []

    property real mapPickerLat: 0
    property real mapPickerLng: 0
    property string mapPickerLabel: ""
    property string mapPickerFallbackHref: ""

    property string deleteEveryoneMsgId: ""
    property string translateMsgId: ""
    property string translateText: ""

    property string pinDetailTopicId: ""
    property var pinMenuTopicValue: ({})
    property int pinMenuTopicIndex: 0


    Timer { id: composerRepositionTimer; interval: 0; onTriggered: popups.repositionComposerMore() }

    onChatColumnWidthChanged: popups.repositionComposerMore()
    onWidthChanged: popups.repositionComposerMore()
    onHeightChanged: popups.repositionComposerMore()

    function mappedPoint(item: Item, x: real, y: real): point {
        return popups.mapFromItem(item, x, y);
    }

    function placePopup(menu: ZPopupBase, px: real, py: real): void {
        const w = menu.width;
        const h = Math.max(menu.height, menu.implicitHeight);
        const x = px + w > popups.width - 8 ? px - w : px;
        const y = py + h > popups.height - 8 ? py - h : py;
        menu.x = Math.max(8, Math.min(x, popups.width - w - 8));
        menu.y = Math.max(8, Math.min(y, popups.height - h - 8));
    }

    function placeComposerMore(menu: ComposerMoreMenu, anchor: Item): void {
        if (!popups.toolsOnTop || !anchor || !anchor.visible) return;
        const h = Math.max(menu.height, menu.implicitHeight);
        const ax = PopupPlacement.aboveLeft(anchor, popups, menu.width, popups.chatColumnWidth, Theme.menuGap);
        const ay = PopupPlacement.aboveTop(anchor, popups, h, Theme.menuGap);
        menu.anchoredX = ax;
        menu.anchoredY = ay;
    }

    function repositionComposerMore(): void {
        const menu = composerMoreMenuLazy.item as ComposerMoreMenu;
        if (menu && menu.opened) popups.placeComposerMore(menu, menu.anchorItem);
    }

    readonly property alias composerMoreOpened: composerMoreMenuLazy.opened
    readonly property alias reactionDetailsOpened: reactionPopupLazy.opened
    function closeComposerMoreSoon(): void {
        if (composerMoreMenuLazy.item) (composerMoreMenuLazy.item as ComposerMoreMenu).scheduleClose();
    }
    function closeComposerMore(): void {
        if (composerMoreMenuLazy.item) (composerMoreMenuLazy.item as ComposerMoreMenu).close();
    }
    function closeReactionDetails(): void { reactionPopupLazy.close(); }
    function closePinDetail(): void { pinDetailLazy.close(); }

    function headerMorePopup(): ZPopupMenu { return headerMoreMenuLazy.ensure() as ZPopupMenu; }

    function pinMenuPopup(): ZPopupMenu { return pinItemMenuLazy.ensure() as ZPopupMenu; }

    function reactionPopupWindow(): ReactionDetailsPopup { return reactionPopupLazy.ensure() as ReactionDetailsPopup; }

    function mapPickerMenuPopup(): ZPopupMenu { return mapPickerMenuLazy.ensure() as ZPopupMenu; }

    function messageMenuPopup(): ChatMessageMenu { return messageMenuLazy.ensure() as ChatMessageMenu; }

    function fontSizeMenu(): ZPopupMenu { return fontSizePopupLazy.ensure() as ZPopupMenu; }

    function textColorMenu(): ZPopupMenu { return textColorPopupLazy.ensure() as ZPopupMenu; }

    function openDeleteSelected(): void { deleteSelectedDialogLazy.open(); }

    function openHeaderMore(anchor: Item): void {
        const menu = popups.headerMorePopup();
        const p = popups.mappedPoint(anchor, anchor.width, anchor.height);
        const menuWidth = menu.width;
        popups.placePopup(menu, p.x - menuWidth, p.y + 4);
        menu.open();
    }

    function openComposerMore(anchor: Item): void {
        const menu = composerMoreMenuLazy.ensure() as ComposerMoreMenu;
        menu.anchorItem = anchor;
        popups.placeComposerMore(menu, anchor);
        menu.open();
        composerRepositionTimer.restart();
    }

    function openMapPicker(anchor: Item, lat: real, lng: real, label: string, fallbackHref: string): void {
        popups.mapPickerLat = lat;
        popups.mapPickerLng = lng;
        popups.mapPickerLabel = label;
        popups.mapPickerFallbackHref = fallbackHref;
        const menu = popups.mapPickerMenuPopup();
        const p = popups.mappedPoint(anchor, 0, anchor.height + Theme.dp(4));
        popups.placePopup(menu, p.x, p.y);
        menu.open();
    }

    function openReactionDetails(msgId: string, anchor: Item): void {
        popups.reactionMsgId = msgId;
        popups.reactionTab = "";
        ZaloClient.reactionBoard.detailView(msgId);
        const popup = popups.reactionPopupWindow();
        const pill = anchor as ChatReactionPill;
        const h = anchor.height;
        const p = popups.mappedPoint(anchor, anchor.width / 2, 0);
        popup.openAt(pill, p.x, p.y, p.y + h);
    }

    function openSeenDetails(uids: list<string>): void {
        popups.seenDetailsUids = uids || [];
        seenPopupLazy.open();
    }

    function openQuickMessage(): void {
        quickMsgPopupLazy.open();
    }

    function openQuickMessageWithText(text: string): void {
        popups.openQuickMessage();
        (quickMsgPopupLazy.item as ChatQuickMessagePopup).openQuickForm(0, "", text);
    }

    function openReminder(): void {
        reminderPopupLazy.open();
    }

    function openCreateNote(): void {
        createNoteDialogLazy.open();
    }

    function requestTranslation(msgId: string, text: string): void {
        if (ZaloClient.translator.mode !== "ask") {
            ZaloClient.translator.translate(msgId, text);
            return;
        }
        popups.translateMsgId = msgId;
        popups.translateText = text;
        translateConsentDialogLazy.open();
    }

    function openFormatPopup(popup: ZPopupMenu, anchor: Item): void {
        popup.parent = anchor;
        popup.x = 0;
        popup.y = -popup.implicitHeight - 6;
        popup.open();
    }

    property var menuMessage: null
    function openMessageMenu(item: Item, msg: var, mx: real, my: real): void {
        popups.menuMessage = msg;
        const menu = popups.messageMenuPopup();
        const shown = menu.load(popups.menuMessage);
        popups.menuMessage = null;
        if (!shown) return;
        const p = popups.mappedPoint(item, mx, my);
        popups.placePopup(menu, p.x, p.y);
        menu.open();
    }

    function openPinDetail(topicId: string): void {
        if (topicId === "") return;
        popups.pinDetailTopicId = "";
        popups.pinDetailTopicId = topicId;
        pinDetailLazy.open();
    }

    function copyPinText(text: string): void {
        ZaloClient.copyText(text);
        ZaloClient.showNotice(I18n.t("Đã sao chép", "Copied"));
    }

    function openPinMenu(topic: var, index: int, anchorItem: Item): void {
        popups.pinMenuTopicValue = topic;
        popups.pinMenuTopicIndex = index;
        const menu = popups.pinMenuPopup();
        const p = popups.mappedPoint(anchorItem, anchorItem.width, anchorItem.height);
        popups.placePopup(menu, p.x - menu.width, p.y + 4);
        menu.open();
    }

    LazyPopup {
        id: headerMoreMenuLazy
        ChatHeaderMoreMenu {
            searchOverflow: popups.headerSearchOverflow
            canAddMembers: popups.canAddMembers
            onSearchRequested: popups.searchRequested()
            onAddToGroupsRequested: popups.addToGroupsRequested()
        }
    }

    LazyPopup {
        id: composerMoreMenuLazy
        ComposerMoreMenu {
            toolsOnTop: popups.toolsOnTop
            composerTop: PopupPlacement.mapY(popups.composerBox, popups, 0, 0)
            composerBox: popups.composerBox
            attachHovered: popups.attachHovered
            isFormattingActive: popups.isFormattingActive
            onRepositionRequested: popups.repositionComposerMore()
            onImageRequested: popups.imageRequested()
            onFileRequested: popups.fileRequested()
            onDrawingRequested: popups.drawingRequested()
            onReminderRequested: popups.openReminder()
            onNoteRequested: popups.openCreateNote()
            onQuickMessageRequested: popups.openQuickMessage()
            onFormattingToggleRequested: popups.formattingToggleRequested()
        }
    }

    LazyPopup {
        id: pinDetailLazy
        PinDetailPopup {
            topicId: popups.pinDetailTopicId
            hostWidth: popups.width
            hostHeight: popups.height
            onJumpRequested: function(msgId: string, cliMsgId: string): void {
                popups.jumpRequested(msgId, cliMsgId, ChatRevealFlow.ClosePin);
            }
            onCopyRequested: function(text: string): void {
                popups.copyPinText(text);
            }
        }
    }

    LazyPopup {
        id: pinItemMenuLazy
        ZPopupMenu {
            id: pinItemMenu
            objectName: "pinItemMenu"
            PinTopicView {
                id: pinMenuTopic
                source: pinItemMenu.topic
            }
            readonly property var topic: popups.pinMenuTopicValue
            readonly property int topicIndex: popups.pinMenuTopicIndex
            readonly property string topicId: pinMenuTopic.topicId
            readonly property string topicMsgId: pinMenuTopic.msgId
            readonly property string topicCliMsgId: pinMenuTopic.cliMsgId
            readonly property string topicTitle: pinMenuTopic.title
            contentItem: ColumnLayout {
                spacing: Theme.dp(2)
                ZMenuRow {
                    visible: pinItemMenu.topicMsgId !== ""
                    icon: "open_external"
                    label: I18n.t("Xem trong chat", "Show in chat")
                    onTriggered: {
                        pinItemMenu.close();
                        popups.jumpRequested(pinItemMenu.topicMsgId, pinItemMenu.topicCliMsgId, ChatRevealFlow.CollapsePin);
                    }
                }
                ZMenuRow {
                    visible: pinItemMenu.topicTitle !== ""
                    icon: "copy"
                    label: I18n.t("Sao chép", "Copy")
                    onTriggered: {
                        pinItemMenu.close();
                        popups.copyPinText(ZaloClient.pins.detailText(pinItemMenu.topicId) || pinItemMenu.topicTitle);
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

    LazyPopup {
        id: reactionPopupLazy
        ReactionDetailsPopup {
            messageId: popups.reactionMsgId
            view: popups.reactionView
            tab: popups.reactionTab
            areaWidth: popups.width
            areaHeight: popups.height
            onTabSelected: function(emoji: string): void { popups.reactionTab = emoji; }
        }
    }

    LazyPopup {
        id: seenPopupLazy
        SeenByPopup {
            uids: popups.seenDetailsUids
            areaWidth: popups.width
            areaHeight: popups.height
        }
    }

    LazyPopup {
        id: mapPickerMenuLazy
        ChatMapPickerMenu {
            onProviderChosen: function(provider: string): void {
                ZaloClient.links.openLocationInMap(provider, popups.mapPickerLat, popups.mapPickerLng,
                                             popups.mapPickerLabel, popups.mapPickerFallbackHref);
            }
        }
    }

    LazyPopup {
        id: messageMenuLazy
        ChatMessageMenu {
            input: popups.input
            onViewerRequested: function(msgId: string): void { popups.viewerRequested(msgId); }
            onSelectionRequested: function(msgId: string): void { popups.selectionRequested(msgId); }
            onQuickMessageRequested: function(text: string): void { popups.openQuickMessageWithText(text); }
            onTranslateRequested: function(msgId: string, text: string): void { popups.requestTranslation(msgId, text); }
            onSaveImageRequested: function(url: string): void { popups.saveImageRequested(url); }
            onSaveFileRequested: function(url: string, name: string): void { popups.saveFileRequested(url, name); }
            onDeleteForEveryoneRequested: function(msgId: string): void {
                popups.deleteEveryoneMsgId = msgId;
                deleteEveryoneDialogLazy.open();
            }
        }
    }

    LazyPopup {
        id: fontSizePopupLazy
        ComposerFontSizePopup {
            onStyleChosen: function(st: string): void { popups.styleChosen(st); }
        }
    }

    LazyPopup {
        id: textColorPopupLazy
        ComposerTextColorPopup {
            onStyleChosen: function(st: string): void { popups.styleChosen(st); }
        }
    }

    LazyPopup {
        id: quickMsgPopupLazy
        ChatQuickMessagePopup {
            host: popups
            input: popups.input
        }
    }

    LazyPopup {
        id: reminderPopupLazy
        ChatReminderPopup {
            objectName: "reminderPopup"
            host: popups
            input: popups.input
        }
    }

    LazyPopup {
        id: deleteEveryoneDialogLazy
        ZConfirmDialog {
            id: deleteEveryoneDialog
            objectName: "deleteEveryoneDialog"
            parent: popups
            danger: true
            title: I18n.t("Xóa tin nhắn với mọi người?", "Delete for everyone?")
            message: I18n.t("Tin nhắn sẽ bị xóa khỏi nhóm với tất cả thành viên.", "The message is removed from the group for every member.")
            okText: I18n.t("Xóa", "Delete")
            onAccepted: ZaloClient.removal.deleteMessageForEveryone(popups.deleteEveryoneMsgId)
        }
    }

    LazyPopup {
        id: translateConsentDialogLazy
        ZConfirmDialog {
            id: translateConsentDialog
            objectName: "translateConsentDialog"
            parent: popups
            title: I18n.t("Dịch tin nhắn bằng Google?", "Translate messages with Google?")
            message: I18n.t("Nội dung tin bạn chọn dịch sẽ được gửi tới Google. Zalos không gửi tin nào khác. Bạn có thể tắt trong Cài đặt → Trò chuyện.",
                            "The text of messages you choose to translate is sent to Google. Zalos sends no other messages. You can turn this off in Settings → Chat.")
            okText: I18n.t("Đồng ý và dịch", "Agree and translate")
            onAccepted: {
                ZaloClient.translator.acceptConsent();
                ZaloClient.translator.translate(popups.translateMsgId, popups.translateText);
            }
        }
    }

    LazyPopup {
        id: createNoteDialogLazy
        ZConfirmDialog {
            id: createNoteDialog
            objectName: "createNoteDialog"
            parent: popups
            maxWidth: 360
            title: I18n.t("Tạo ghi chú", "Create note")
            okText: I18n.t("Tạo", "Create")
            okEnabled: TextUtils.trimmed(createNoteInput.text) !== ""
            onAboutToShow: createNoteInput.text = ""
            onOpened: createNoteInput.forceActiveFocus()
            onAccepted: ZaloClient.pins.createNote(TextUtils.trimmed(createNoteInput.text))
            ZTextField {
                id: createNoteInput
                objectName: "createNoteInput"
                Layout.fillWidth: true
                placeholderText: I18n.t("Nội dung ghi chú", "Note text")
            }
        }
    }

    LazyPopup {
        id: deleteSelectedDialogLazy
        ZConfirmDialog {
            id: deleteSelectedDialog
            objectName: "deleteSelectedDialog"
            parent: popups
            danger: true
            title: I18n.t("Xóa %1 tin nhắn ở phía bạn?", "Delete %1 messages for you?").arg(popups.selectedCount)
            message: I18n.t("Người khác vẫn thấy các tin nhắn này.", "Other people still see these messages.")
            okText: I18n.t("Xóa", "Delete")
            onAccepted: popups.deleteSelectedAccepted()
        }
    }
}
