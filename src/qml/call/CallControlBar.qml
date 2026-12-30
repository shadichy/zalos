pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import Zalos

Item {
    id: bar
    required property string phase
    required property bool deviceMenuOpen
    required property bool screenShareOn
    required property bool screenSharePending
    property list<var> quickReplies: []
    property Item quickReplyAnchor: null
    readonly property Item settingsButton: callSettingsBtn
    readonly property color dangerFill: ThemeManager.badgeColor
    readonly property color dangerHover: "#FF5648"
    signal deviceMenuToggleRequested()

    readonly property bool active: bar.phase === "connected" || bar.phase === "connecting" || bar.phase === "outgoing"
    readonly property int buttonBottomMargin: Theme.dp(24)
    readonly property int circleSize: Theme.dp(56)
    readonly property int controlsTop: bar.height - bar.buttonBottomMargin - bar.circleSize
    height: bar.buttonBottomMargin + bar.circleSize + Theme.dp(12)

    onPhaseChanged: quickReplyMenu.close()

    function openQuickReplyMenu(anchor: Item): void {
        bar.quickReplyAnchor = anchor;
        bar.quickReplies = ZaloClient.calls.quickReplyChoices();
        bar.placeQuickReplyMenu();
        quickReplyMenu.open();
    }

    function placeQuickReplyMenu(): void {
        if (bar.quickReplyAnchor === null) return;
        PopupPlacement.placeMenuAtItem(quickReplyMenu, bar.quickReplyAnchor, ZOverlay.overlay, 0, -Theme.dp(14));
    }

    component PillButton: ZIconButton {
        id: pb
        property bool activeDanger: false
        property bool activeAccent: false
        anchors.verticalCenter: controlRow.verticalCenter
        width: Math.min(Theme.dp(48), Math.max(Theme.dp(38), Math.floor((bar.width - Theme.dp(116)) / 8)))
        height: pb.width
        radius: pb.width / 2
        opacity: pb.enabled ? 1.0 : 0.4
        overlayStyle: false
        color: pb.activeDanger
            ? bar.dangerFill
            : (pb.activeAccent ? Theme.zaloBlueLight : ThemeManager.surfaceColor)
        hoverColor: pb.activeDanger
            ? bar.dangerHover
            : (pb.activeAccent ? Theme.zaloBlueLight : ThemeManager.controlFillHoverColor)
        borderColor: pb.activeDanger
            ? Theme.clearColor
            : (pb.activeAccent ? Theme.zaloBlue : ThemeManager.controlBorderColor)
        borderWidth: 1
        iconSize: 22
        iconColor: pb.activeDanger
            ? Theme.textOnColor
            : (pb.activeAccent ? Theme.zaloBlueTonalText : ThemeManager.textColor)
        tooltipDelay: 400
    }

    component CircleButton: ZIconButton {
        width: bar.circleSize
        height: bar.circleSize
        color: bar.dangerFill
        hoverColor: bar.dangerHover
        iconSize: 28
        iconColor: Theme.textOnColor
        overlayStyle: false
        tooltipDelay: 400
    }

    Row {
        id: controlRow
        anchors.horizontalCenter: bar.horizontalCenter
        anchors.bottom: bar.bottom
        anchors.bottomMargin: bar.buttonBottomMargin
        spacing: bar.width < 560 ? Theme.dp(8) : Theme.dp(12)
        baselineOffset: 0

        CircleButton {
            visible: bar.phase === "incoming"
            iconName: "call_end"
            tooltip: I18n.t("Từ chối", "Decline")
            onClicked: ZaloClient.calls.reject()
        }
        PillButton {
            id: quickReplyBtn
            objectName: "callQuickReplyBtn"
            visible: bar.phase === "incoming" && !ZaloClient.calls.isGroup
            iconName: "arrow_up"
            tooltip: I18n.t("Từ chối và gửi tin nhắn nhanh", "Decline and send a quick message")
            onClicked: bar.openQuickReplyMenu(quickReplyBtn)
        }
        CircleButton {
            visible: bar.phase === "incoming" && ZaloClient.calls.canAnswer && ZaloClient.calls.isVideo
            iconName: "phone"
            color: Theme.zaloBlue
            hoverColor: ThemeManager.accentLighterColor
            tooltip: I18n.t("Trả lời không camera", "Answer without camera")
            onClicked: ZaloClient.calls.accept(true)
        }
        CircleButton {
            visible: bar.phase === "incoming" && ZaloClient.calls.canAnswer
            iconName: ZaloClient.calls.isVideo ? "camera" : "phone"
            color: Theme.onlineGreen
            hoverColor: ThemeManager.successLighterColor
            tooltip: ZaloClient.calls.isVideo ? I18n.t("Trả lời bằng video", "Answer with video") : I18n.t("Trả lời", "Answer")
            onClicked: ZaloClient.calls.accept(false)
        }
        PillButton {
            visible: bar.active && !mainWindow.isMobile
            iconName: ZaloClient.calls.speakerOff ? "volume_off" : "volume"
            activeDanger: !!(ZaloClient.calls.speakerOff)
            tooltip: ZaloClient.calls.speakerOff ? I18n.t("Bật loa", "Speaker on") : I18n.t("Tắt loa", "Speaker off")
            onClicked: ZaloClient.calls.setSpeakerOff(!ZaloClient.calls.speakerOff)
        }
        PillButton {
            objectName: "callSpeakerBtn"
            // Mobile: earpiece/speaker routing replaces the desktop device
            // pickers (Android audio routing is app-wide via AudioManager).
            visible: mainWindow.isMobile
                     && (bar.phase === "connected" || bar.phase === "connecting"
                         || bar.phase === "outgoing" || bar.phase === "ringing")
            iconName: ZaloClient.calls.speakerphoneOn ? "volume_up" : "volume_off"
            activeAccent: ZaloClient.calls.speakerphoneOn
            tooltip: ZaloClient.calls.speakerphoneOn ? I18n.t("Tắt loa ngoài", "Speakerphone off")
                                                    : I18n.t("Loa ngoài", "Speakerphone")
            onClicked: ZaloClient.calls.setSpeakerphoneOn(!ZaloClient.calls.speakerphoneOn)
        }
        PillButton {
            visible: bar.phase === "connected" && !ZaloClient.calls.isVideo && !ZaloClient.calls.isGroup
            iconName: "camera"
            tooltip: I18n.t("Chuyển sang video", "Switch to video")
            onClicked: ZaloClient.calls.requestVideoUpgrade()
        }
        PillButton {
            visible: !!(ZaloClient.calls.isVideo) && bar.active
            enabled: !!(ZaloClient.calls.capture.cameraAvailable || ZaloClient.calls.capture.cameraOn)
            iconName: ZaloClient.calls.capture.cameraOn ? "camera" : "camera_off"
            activeDanger: !(ZaloClient.calls.capture.cameraOn)
            tooltip: ZaloClient.calls.capture.cameraOn ? I18n.t("Tắt camera", "Turn off camera") : I18n.t("Bật camera", "Turn on camera")
            onClicked: ZaloClient.calls.capture.setCamera(!ZaloClient.calls.capture.cameraOn)
        }
        PillButton {
            objectName: "callFlipCameraBtn"
            // Mobile: flip between the front and back camera.
            visible: mainWindow.isMobile && !!(ZaloClient.calls.isVideo) && ZaloClient.calls.capture.cameraOn
            iconName: "flip_camera"
            tooltip: I18n.t("Đổi camera", "Switch camera")
            onClicked: {
                const dev = ZaloClient.calls.devices;
                const count = dev.labels("camera", QString()).length;
                if (count < 2) return;
                const next = (dev.indexOf("camera", dev.selectedCameraId) + 1) % count;
                dev.selectCameraDevice(dev.idAt("camera", next));
            }
        }
        PillButton {
            visible: !!(ZaloClient.calls.isVideo && ZaloClient.calls.videoSupported) && bar.phase === "connected"
            enabled: !!(ZaloClient.calls.capture.screenShareAvailable || ZaloClient.calls.capture.screenShareOn || ZaloClient.calls.capture.screenSharePending)
            iconName: (bar.screenShareOn || bar.screenSharePending) ? "stop_screen_share" : "screen_share"
            activeAccent: bar.screenShareOn || bar.screenSharePending
            tooltip: (bar.screenShareOn || bar.screenSharePending) ? I18n.t("Dừng chia sẻ màn hình", "Stop sharing screen") : I18n.t("Chia sẻ màn hình", "Share screen")
            onClicked: ZaloClient.calls.capture.requestScreenShare()
        }
        CircleButton {
            visible: bar.active
            color: ZaloClient.calls.muted ? bar.dangerFill : ThemeManager.surfaceColor
            hoverColor: ZaloClient.calls.muted ? bar.dangerHover : ThemeManager.controlFillHoverColor
            borderColor: ZaloClient.calls.muted ? Theme.clearColor : ThemeManager.controlBorderColor
            borderWidth: 1
            iconSize: 26
            iconColor: ZaloClient.calls.muted ? Theme.textOnColor : ThemeManager.textColor
            iconName: ZaloClient.calls.muted ? "mic_off" : "mic"
            tooltip: ZaloClient.calls.muted ? I18n.t("Bật micro", "Unmute") : I18n.t("Tắt micro", "Mute")
            onClicked: ZaloClient.calls.setMuted(!ZaloClient.calls.muted)
        }
        CircleButton {
            visible: bar.phase !== "incoming"
            color: bar.dangerFill
            hoverColor: bar.dangerHover
            iconName: bar.phase === "ended" ? "close" : "call_end"
            tooltip: bar.phase === "ended" ? I18n.t("Đóng", "Close") : I18n.t("Kết thúc", "End call")
            onClicked: ZaloClient.calls.hangup()
        }
        PillButton {
            visible: bar.active
            iconName: "record"
            activeDanger: !!(ZaloClient.calls.recording)
            tooltip: ZaloClient.calls.recording ? I18n.t("Dừng ghi âm", "Stop recording") : I18n.t("Ghi âm cuộc gọi", "Record call")
            onClicked: ZaloClient.calls.setRecording(!ZaloClient.calls.recording)
        }
        PillButton {
            visible: bar.phase === "connected" && !ZaloClient.calls.isGroup
            iconName: "pause"
            activeAccent: !!(ZaloClient.calls.held)
            tooltip: ZaloClient.calls.held ? I18n.t("Tiếp tục cuộc gọi", "Resume call") : I18n.t("Giữ máy", "Hold call")
            onClicked: ZaloClient.calls.setHold(!ZaloClient.calls.held)
        }
        PillButton {
            id: callSettingsBtn
            objectName: "callSettingsBtn"
            visible: bar.active
            iconName: "settings"
            activeAccent: bar.deviceMenuOpen
            tooltip: I18n.t("Thiết bị & âm lượng", "Devices & volume")
            onClicked: bar.deviceMenuToggleRequested()
        }
    }

    ZPopupMenu {
        id: quickReplyMenu
        objectName: "callQuickReplyMenu"
        parent: ZOverlay.overlay
        onWidthChanged: bar.placeQuickReplyMenu()
        onHeightChanged: bar.placeQuickReplyMenu()
        contentItem: ColumnLayout {
            spacing: 0

            ZText {
                Layout.fillWidth: true
                Layout.margins: Theme.dp(8)
                visible: bar.quickReplies.length === 0
                wrapMode: Text.Wrap
                color: ThemeManager.secondaryTextColor
                text: I18n.t("Chưa có tin nhắn nhanh", "No quick messages yet")
            }

            Repeater {
                model: bar.quickReplies
                delegate: ZMenuRow {
                    id: replyRow
                    required property var modelData
                    QuickMessageView {
                        id: replyView
                        source: replyRow.modelData
                    }
                    Layout.fillWidth: true
                    label: replyView.text
                    onTriggered: {
                        ZaloClient.calls.rejectWithQuickReply(replyView.quickId);
                        quickReplyMenu.close();
                    }
                }
            }
        }
    }
}
