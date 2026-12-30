pragma ComponentBehavior: Bound
import QtQuick
import Zalos

ZHoverMenu {
    property Item anchorItem: null
    property real anchoredX: 0
    property real anchoredY: 0
    required property bool toolsOnTop
    required property real composerTop
    required property Item composerBox
    required property bool attachHovered
    required property bool isFormattingActive

    signal repositionRequested()
    signal imageRequested()
    signal fileRequested()
    signal drawingRequested()
    signal reminderRequested()
    signal noteRequested()
    signal quickMessageRequested()
    signal formattingToggleRequested()

    id: composerMoreMenu
    objectName: "composerMoreMenu"
    triggerHovered: composerMoreMenu.attachHovered
    // Touch: hover never sticks, so the menu must not close when the finger
    // lifts off the attach button.
    closeOnLeave: !mainWindow.isMobile
    x: composerMoreMenu.toolsOnTop ? anchoredX : Theme.dp(12)
    y: composerMoreMenu.toolsOnTop ? anchoredY : Math.max(8, composerMoreMenu.composerTop - height - Theme.dp(12))

    function repositionIfOpen(): void {
        if (composerMoreMenu.opened) composerMoreMenu.repositionRequested();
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
        target: composerMoreMenu.composerBox
        ignoreUnknownSignals: true
        function onYChanged(): void { composerMoreMenu.repositionIfOpen(); }
        function onHeightChanged(): void { composerMoreMenu.repositionIfOpen(); }
    }
    Connections {
        target: composerMoreMenu
        function onImplicitHeightChanged(): void { composerMoreMenu.repositionIfOpen(); }
    }

    Connections {
        target: ZaloClient
        function onUserInputReceived(): void {
            if (composerMoreMenu.opened) composerMoreMenu.close();
        }
    }
    ZMenuRow {
        icon: "image"
        label: I18n.t("Gửi ảnh", "Send image")
        onTriggered: {
            composerMoreMenu.close();
            composerMoreMenu.imageRequested();
        }
    }
    ZMenuRow {
        icon: "clip"
        label: I18n.t("Gửi tệp", "Send file")
        onTriggered: {
            composerMoreMenu.close();
            composerMoreMenu.fileRequested();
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
            composerMoreMenu.drawingRequested();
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
        objectName: "composerMoreCreateNote"
        visible: ZaloClient.currentConversationIsGroup
        icon: "file"
        label: I18n.t("Tạo ghi chú", "Create note")
        onTriggered: {
            composerMoreMenu.close();
            composerMoreMenu.noteRequested();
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
            composerMoreMenu.reminderRequested();
        }
    }
    ZMenuRow {
        icon: "quick_message"
        label: I18n.t("Tin nhắn nhanh", "Quick message")
        onTriggered: {
            composerMoreMenu.close();
            composerMoreMenu.quickMessageRequested();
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
        label: composerMoreMenu.isFormattingActive ? I18n.t("Tắt định dạng tin nhắn", "Hide message formatting")
                                       : I18n.t("Định dạng tin nhắn", "Format message")
        onTriggered: {
            composerMoreMenu.close();
            composerMoreMenu.formattingToggleRequested();
        }
    }
}
