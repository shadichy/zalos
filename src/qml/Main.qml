pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import Zalos

Window {
    id: mainWindow
    visible: !ZaloClient.launchHidden
    // Android: the platform sizes the surface; hard desktop defaults would
    // create a surface larger than the display and offset every touch.
    readonly property bool isMobile: Qt.platform.os === "android" || Qt.platform.os === "ios"
    width: isMobile ? Screen.width : 1040
    height: isMobile ? Screen.height : 680
    visibility: isMobile ? Window.Maximized : Window.AutomaticVisibility
    minimumWidth: Theme.dp(360)
    minimumHeight: Theme.dp(420)
    title: "Zalos"
    color: ThemeManager.backgroundColor

    readonly property bool isCompactMode: width < Theme.dp(720)
    readonly property bool isChatFocused: isCompactMode && ZaloClient.currentNavigationTab === "messages"
                                          && ZaloClient.currentConversationId !== ""
    readonly property bool anyModalOpen: ZaloClient.ui.anyModalOpen
    onAnyModalOpenChanged: if (mainWindow.anyModalOpen) UiWindow.dismissMenusRequested()
    Connections {
        target: ImageViewerState
        function onOpenChanged(): void {
            if (ImageViewerState.open) UiWindow.dismissMenusRequested();
        }
    }
    readonly property CallStageItem callStage: callOverlayLoader.item as CallStageItem
    readonly property real callBarInset: mainWindow.callStage ? mainWindow.callStage.barInset : 0
    function paneHasFocus(pane: Item): bool {
        let item = mainWindow.activeFocusItem;
        while (item) {
            if (item === pane) return true;
            item = item.parent;
        }
        return false;
    }
    signal cyclePaneRequested()
    function cyclePane(): void {
        mainWindow.cyclePaneRequested();
    }
    Connections {
        target: ZaloClient.ui
        function onProfileCloseRequested(): void {
            if (!(profileOverlay.item && (profileOverlay.item as UserProfileModal).cancelEditing())) ZaloClient.ui.showUserProfileModal = false;
        }
        function onPollCloseRequested(): void {
            if (pollOverlay.item) (pollOverlay.item as PollVoteDialog).requestClose();
            else ZaloClient.polls.closeDialog();
        }
    }
    readonly property bool wheelZoomSuppressed: ImageViewerState.open || ZaloClient.appLock.locked || ZaloClient.screenshot.previewOpen
    function showScaleNotice(pct: int): void {
        noticeText.text = I18n.t("Tỉ lệ giao diện: %1%", "Interface scale: %1%").arg(pct);
        noticeBox.visible = true;
        noticeTimer.interval = 1400;
        noticeTimer.restart();
    }
    function applyZoomStep(delta: int): void {
        if (mainWindow.wheelZoomSuppressed) return;
        const pct = delta === 0 ? ZaloClient.settings.resetInterfaceScale() : ZaloClient.settings.stepInterfaceScale(delta);
        mainWindow.showScaleNotice(pct);
    }
    readonly property bool inActiveCall: !!(ZaloClient.calls.phase !== "" && ZaloClient.calls.phase !== "ended")
    property bool forceQuit: false

    flags: ZaloClient.settings.customWindowFrameActive ? (Qt.Window | Qt.FramelessWindowHint) : Qt.Window

    Loader {
        id: customTitleBar
        z: 500
        anchors.top: mainWindow.contentItem.top
        anchors.left: mainWindow.contentItem.left
        anchors.right: mainWindow.contentItem.right
        active: ZaloClient.settings.customWindowFrameActive
        visible: active && mainWindow.visibility !== Window.FullScreen
        height: visible ? implicitHeight : 0
        sourceComponent: WindowTitleBar {
            window: mainWindow
        }
    }

    Loader {
        active: ZaloClient.settings.customWindowFrameActive
        sourceComponent: WindowResizeFrame {
            parent: ZOverlay.overlay
            window: mainWindow
            visible: true
        }
    }

    ZTip {
        id: globalTooltip
        objectName: "globalTooltip"
        parent: ZOverlay.overlay
        width: Math.min(globalTooltip.implicitWidth, Theme.dp(300), mainWindow.width - Theme.dp(12))
        readonly property Item target: UiWindow.tooltipItem
        readonly property real anchorX: globalTooltip.target !== null && ZOverlay.overlay !== null
                                        ? PopupPlacement.mapX(globalTooltip.target, ZOverlay.overlay, 0, 0) : 0
        readonly property real anchorY: globalTooltip.target !== null && ZOverlay.overlay !== null
                                        ? PopupPlacement.mapY(globalTooltip.target, ZOverlay.overlay, 0, 0) : 0
        readonly property real targetWidth: globalTooltip.target !== null ? globalTooltip.target.width : 0
        readonly property real targetHeight: globalTooltip.target !== null ? globalTooltip.target.height : 0
        x: Math.round(Math.max(Theme.dp(6), Math.min(mainWindow.width - width - Theme.dp(6),
                                                     globalTooltip.anchorX + (globalTooltip.targetWidth - width) / 2)))
        y: {
            const above = globalTooltip.anchorY - height - Theme.dp(6);
            if (above >= Theme.dp(6)) return Math.round(above);
            return Math.round(Math.min(mainWindow.height - height - Theme.dp(6),
                                       globalTooltip.anchorY + globalTooltip.targetHeight + Theme.dp(6)));
        }
        shown: globalTooltip.target !== null && UiWindow.tooltipText !== ""
        openDelay: UiWindow.tooltipDelay
        text: UiWindow.tooltipText
    }

    Binding {
        target: UiWindow
        property: "anyModalOpen"
        value: mainWindow.anyModalOpen
    }
    Binding {
        target: UiWindow
        property: "isChatFocused"
        value: mainWindow.isChatFocused
    }

    Component.onCompleted: {
        UiWindow.window = mainWindow
        ZaloClient.screenshot.registerWindow(mainWindow)
        I18n.setLanguage(ZaloClient.appLanguage)
        // Mobile: the platform owns window geometry; restoring a desktop-saved
        // frame offsets the window and desynchronizes touch mapping.
        if (isMobile) {
            mainWindow.x = 0
            mainWindow.y = 0
        } else {
            windowState.restore(ZaloClient.launchHidden)
        }
        ZaloClient.notifyWindowVisibility(mainWindow.visible && mainWindow.visibility !== Window.Hidden)
        mainWindow.ensureLoginWindowHeight()
    }

    WindowStateKeeper {
        id: windowState
        window: mainWindow
        onHiddenToTray: ZaloClient.autostart.noteHiddenToTray()
    }

    function ensureLoginWindowHeight(): void {
        if (loginLoader.active && loginLoader.item)
            windowState.growHeight((loginLoader.item as LoginView).requiredContentHeight);
    }

    onVisibilityChanged: ZaloClient.notifyWindowVisibility(mainWindow.visible && mainWindow.visibility !== Window.Hidden)
    onVisibleChanged: ZaloClient.notifyWindowVisibility(mainWindow.visible && mainWindow.visibility !== Window.Hidden)

    Connections {
        target: ZaloClient
        function onAppLanguageChanged(): void {
            if (I18n.currentLanguage !== ZaloClient.appLanguage) I18n.setLanguage(ZaloClient.appLanguage);
        }
        function onRequestHideForScreenshot(): void { windowState.hideForScreenshot(); }
        function onHideWindowRequested(): void {
            mainWindow.minimizeOrHideForCall();
        }
        function onRequestRestoreAfterScreenshot(): void { windowState.restoreAfterScreenshot(); }
    }
    Connections {
        target: I18n
        function onLanguageChanged(lang: string): void {
            if (ZaloClient.appLanguage !== lang) ZaloClient.setAppLanguage(lang);
        }
    }

    function hideToTray(): void { windowState.hideToTray(); }
    function toggleVisibility(): void { windowState.toggle(); }
    function showAndActivate(): void { windowState.showAndActivate(); }

    function minimizeOrHideForCall(): void {
        if (ZaloClient.trayAvailable) {
            windowState.hideToTray();
            return;
        }
        windowState.record();
        if (mainWindow.callStage) mainWindow.callStage.minimized = true;
        mainWindow.showMinimized();
    }

    // Android back button/gesture. Returns true when the press was consumed
    // (navigation happened) and false when nothing is left to pop and the app
    // should exit.
    function mobileGoBack(): bool {
        if (ImageViewerState.open) {
            ImageViewerState.close();
            return true;
        }
        if (mainWindow.anyModalOpen) {
            ZaloClient.ui.closeTopModal();
            return true;
        }
        if (mainWindow.isChatFocused) {
            ZaloClient.openWelcomeScreen();
            return true;
        }
        if (ZaloClient.currentNavigationTab !== "messages") {
            ZaloClient.setCurrentNavigationTab("messages");
            return true;
        }
        return false; // nothing left to pop: let the app exit
    }

    onClosing: function(close: CloseEvent) {
        if (mainWindow.forceQuit) return;
        if (isMobile) {
            // On Android an accepted window close does not finish the activity;
            // quit explicitly once navigation is exhausted.
            if (!mainWindow.mobileGoBack()) {
                ZaloClient.quitApp();
                close.accepted = true;
            } else {
                close.accepted = false;
            }
            return;
        }
        windowState.record();
        if (mainWindow.inActiveCall) {
            close.accepted = false;
            mainWindow.minimizeOrHideForCall();
        } else if (ZaloClient.settings.closeToTray && ZaloClient.trayAvailable) {
            close.accepted = false;
            mainWindow.hideToTray();
        }
    }

    Loader {
        objectName: "startupSplashLoader"
        anchors.top: customTitleBar.bottom
        anchors.bottom: mainWindow.contentItem.bottom
        anchors.left: mainWindow.contentItem.left
        anchors.right: mainWindow.contentItem.right
        z: 999
        active: ZaloClient.isRestoringSession && !ZaloClient.isLoggedIn && !ZaloClient.isOfflineMode
        sourceComponent: Rectangle {
            id: startupSplash
            color: ThemeManager.backgroundColor

            ColumnLayout {
                anchors.centerIn: parent
                spacing: 16

                Image {
                    Layout.alignment: Qt.AlignHCenter
                    source: "qrc:/Zalos/assets/icons/zalos.svg"
                    sourceSize.width: Math.ceil(80 * Screen.devicePixelRatio)
                    sourceSize.height: Math.ceil(80 * Screen.devicePixelRatio)
                    width: 80
                    height: 80
                    smooth: true

                    SequentialAnimation on scale {
                        running: startupSplash.visible && mainWindow.visible && mainWindow.visibility !== Window.Minimized
                        loops: Animation.Infinite
                        PropertyAnimation { to: 1.05; duration: 800; easing.type: Easing.InOutQuad }
                        PropertyAnimation { to: 1.0; duration: 800; easing.type: Easing.InOutQuad }
                    }
                }

                ZText {
                    Layout.alignment: Qt.AlignHCenter
                    text: "Zalos"
                    font.pixelSize: Theme.fontDisplay
                    font.weight: Font.DemiBold
                    color: Theme.zaloBlue
                }

                RowLayout {
                    Layout.alignment: Qt.AlignHCenter
                    spacing: 8

                    Row {
                        spacing: 4
                        Repeater {
                            model: 3
                            Rectangle {
                                id: splashDot
                                required property int index
                                width: 6
                                height: 6
                                radius: 3
                                color: Theme.zaloBlue
                                SequentialAnimation on y {
                                    running: startupSplash.visible && mainWindow.visible && mainWindow.visibility !== Window.Minimized
                                    loops: Animation.Infinite
                                    PauseAnimation { duration: splashDot.index * 140 }
                                    PropertyAnimation { to: -5; duration: 280; easing.type: Easing.OutQuad }
                                    PropertyAnimation { to: 0; duration: 280; easing.type: Easing.InQuad }
                                    PauseAnimation { duration: (2 - splashDot.index) * 140 }
                                }
                            }
                        }
                    }

                    ZText {
                        text: ZaloClient.loginStatusMessage !== "" ? ZaloClient.loginStatusMessage
                                                                     : I18n.t("Đang kết nối tới máy chủ...", "Connecting to server...")
                        color: ThemeManager.secondaryTextColor
                    }
                }

                ZLinkText {
                    Layout.alignment: Qt.AlignHCenter
                    visible: ZaloClient.hasLoginError
                    text: I18n.t("Đăng nhập bằng tài khoản khác", "Sign in with another account")
                    font.pixelSize: Theme.fontBody
                    color: Theme.zaloBlue
                    onClicked: ZaloClient.logout()
                }
            }
        }
    }

    Loader {
        id: loginLoader
        objectName: "loginLoader"
        active: !ZaloClient.isLoggedIn && !ZaloClient.isRestoringSession && !ZaloClient.isOfflineMode
        anchors.top: customTitleBar.bottom
        anchors.bottom: mainWindow.contentItem.bottom
        anchors.left: mainWindow.contentItem.left
        anchors.right: mainWindow.contentItem.right
        source: active ? Qt.resolvedUrl("auth/LoginView.qml") : ""
        onLoaded: mainWindow.ensureLoginWindowHeight()
    }

    Loader {
        id: mainShellLoader
        objectName: "mainShellLoader"
        active: ZaloClient.isLoggedIn || ZaloClient.isOfflineMode
        visible: active
        anchors.top: customTitleBar.bottom
        anchors.bottom: mainWindow.contentItem.bottom
        anchors.left: mainWindow.contentItem.left
        anchors.right: mainWindow.contentItem.right
        sourceComponent: RowLayout {
            id: mainShell
            spacing: 0

            Connections {
                target: mainWindow
                function onCyclePaneRequested(): void {
                    const chat = chatAreaLoader.item as ChatArea;
                    if (!chat) return;
                    if (mainWindow.paneHasFocus(chatAreaLoader)) sidebar.focusConversationList();
                    else chat.focusComposer();
                }
            }

            NavigationRail {
                id: navigationRail
                objectName: "navigationRail"
                portraitWindow: mainWindow.height > mainWindow.width
                onShortcutsRequested: ZaloClient.ui.showShortcutsHelp = true
                onLogoutRequested: mainWindow.openLogoutDialog()
                visible: !mainWindow.isChatFocused
                Layout.preferredWidth: mainWindow.isCompactMode ? Theme.dp(52) : Theme.railWidth
                z: 10
                Layout.minimumWidth: mainWindow.isCompactMode ? Theme.dp(52) : Theme.railWidth
                Layout.maximumWidth: mainWindow.isCompactMode ? Theme.dp(52) : Theme.railWidth
                Layout.fillHeight: true
            }

            RowLayout {
                visible: ZaloClient.currentNavigationTab === "messages"
                Layout.fillWidth: true
                Layout.fillHeight: true
                spacing: 0

                Sidebar {
                    id: sidebar
                    visible: !mainWindow.isCompactMode || ZaloClient.currentConversationId === ""
                    onFocusChatRequested: if (chatAreaLoader.item) (chatAreaLoader.item as ChatArea).focusComposer()
                    Layout.preferredWidth: mainWindow.isCompactMode
                                           ? -1
                                           : Math.max(Theme.dp(260), Math.min(Theme.sidebarWidth, Math.round(mainWindow.width * 0.34)))
                    Layout.fillWidth: mainWindow.isCompactMode
                    Layout.minimumWidth: mainWindow.isCompactMode ? Theme.dp(200) : Theme.dp(260)
                    Layout.maximumWidth: mainWindow.isCompactMode ? -1 : Theme.dp(390)
                    Layout.fillHeight: true
                }

                Loader {
                    active: !mainWindow.isCompactMode && ZaloClient.currentConversationId === ""
                    visible: active
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    Layout.minimumWidth: Theme.dp(260)
                    source: active ? Qt.resolvedUrl("auth/WelcomeArea.qml") : ""
                }

                Loader {
                    id: chatAreaLoader
                    active: ZaloClient.currentConversationId !== ""
                    visible: active
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    Layout.minimumWidth: Theme.dp(260)
                    source: active ? Qt.resolvedUrl("chat/ChatArea.qml") : ""
                }
                Connections {
                    target: chatAreaLoader.item as ChatArea
                    ignoreUnknownSignals: true
                    function onFocusSidebarRequested(): void { sidebar.focusConversationList(); }
                }
            }

            Loader {
                active: ZaloClient.currentNavigationTab === "contacts"
                visible: active
                Layout.fillWidth: true
                Layout.fillHeight: true
                source: active ? Qt.resolvedUrl("sidebar/ContactsView.qml") : ""
            }

            Loader {
                active: ZaloClient.currentNavigationTab === "kiki"
                visible: active
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.minimumWidth: 0
                source: active ? Qt.resolvedUrl("modals/KikiView.qml") : ""
            }
        }
    }

    readonly property bool shortcutsLive: (ZaloClient.isLoggedIn || ZaloClient.isOfflineMode)
                                       && !ZaloClient.appLock.locked
                                       && !mainWindow.anyModalOpen

    Shortcut {
        sequence: "Esc"
        enabled: mainWindow.anyModalOpen && !ZaloClient.appLock.locked && !ImageViewerState.open
        onActivated: ZaloClient.ui.closeTopModal()
    }

    component CommandShortcut: Shortcut {
        id: commandShortcut
        required property string command
        sequences: ZaloClient.shortcuts.keySequences(commandShortcut.command)
        enabled: mainWindow.shortcutsLive
    }
    CommandShortcut { command: "privacy.antiPeeking"; onActivated: ZaloClient.settings.antiPeeking = !ZaloClient.settings.antiPeeking }
    CommandShortcut { command: "chat.next"; onActivated: ZaloClient.selectAdjacentConversation(1) }
    CommandShortcut { command: "chat.previous"; onActivated: ZaloClient.selectAdjacentConversation(-1) }
    CommandShortcut { command: "chat.nextPane"; enabled: mainWindow.shortcutsLive && ZaloClient.currentConversationId !== ""; onActivated: mainWindow.cyclePane() }
    CommandShortcut { command: "chat.previousPane"; enabled: mainWindow.shortcutsLive && ZaloClient.currentConversationId !== ""; onActivated: mainWindow.cyclePane() }
    CommandShortcut { command: "chat.pinned1"; onActivated: ZaloClient.openPinnedConversation(1) }
    CommandShortcut { command: "chat.pinned2"; onActivated: ZaloClient.openPinnedConversation(2) }
    CommandShortcut { command: "chat.pinned3"; onActivated: ZaloClient.openPinnedConversation(3) }
    CommandShortcut { command: "chat.pinned4"; onActivated: ZaloClient.openPinnedConversation(4) }
    CommandShortcut { command: "chat.pinned5"; onActivated: ZaloClient.openPinnedConversation(5) }
    CommandShortcut {
        command: "composer.voice"
        enabled: mainWindow.shortcutsLive && ZaloClient.currentConversationId !== ""
        onActivated: {
            if (ZaloClient.voiceRecorder.recording) ZaloClient.voiceRecorder.stop();
            else ZaloClient.voiceRecorder.start();
        }
    }
    CommandShortcut { command: "app.lock"; enabled: ZaloClient.appLock.hasPasscode && !ZaloClient.appLock.locked; onActivated: ZaloClient.appLock.lock() }
    CommandShortcut {
        command: "app.hide"
        enabled: true
        onActivated: {
            if (ZaloClient.trayAvailable) mainWindow.hideToTray();
            else mainWindow.showMinimized();
        }
    }
    CommandShortcut { command: "app.screenshot"; onActivated: ZaloClient.requestScreenshot(false) }
    CommandShortcut { command: "app.screenshotWindow"; onActivated: ZaloClient.screenshot.captureZalosWindow() }
    CommandShortcut {
        command: "app.shortcuts"
        enabled: !ZaloClient.appLock.locked && (mainWindow.shortcutsLive || ZaloClient.ui.showShortcutsHelp)
        onActivated: ZaloClient.ui.showShortcutsHelp = !ZaloClient.ui.showShortcutsHelp
    }
    CommandShortcut {
        command: "app.quit"
        enabled: true
        onActivated: {
            mainWindow.forceQuit = true;
            Qt.quit();
        }
    }
    CommandShortcut { command: "app.zoomIn"; enabled: !mainWindow.wheelZoomSuppressed; onActivated: mainWindow.applyZoomStep(1) }
    CommandShortcut { command: "app.zoomOut"; enabled: !mainWindow.wheelZoomSuppressed; onActivated: mainWindow.applyZoomStep(-1) }
    CommandShortcut { command: "app.zoomReset"; enabled: !mainWindow.wheelZoomSuppressed; onActivated: mainWindow.applyZoomStep(0) }

    Connections {
        target: ZaloClient
        function onNotice(message: string): void {
            noticeText.text = message;
            noticeBox.visible = true;
            noticeTimer.interval = 4000;
            noticeTimer.restart();
        }
        function onInterfaceZoomRequested(delta: int): void {
            mainWindow.applyZoomStep(delta);
        }
        function onFriendRequestArrived(uid: string, name: string, avatar: string, message: string): void {
            friendToastLoader.active = true;
            (friendToastLoader.item as FriendRequestToast).show(name, message);
        }
    }

    Loader {
        id: friendToastLoader
        active: false
        z: 2502
        anchors.right: mainWindow.contentItem.right
        anchors.rightMargin: Theme.dp(16)
        anchors.top: mainWindow.contentItem.top
        anchors.topMargin: Theme.dp(16)
        sourceComponent: FriendRequestToast {
            objectName: "friendRequestToast"
            room: mainWindow.contentItem.width - Theme.dp(32)
            onCloseRequested: friendToastLoader.active = false
        }
    }

    Column {
        id: bottomBars
        readonly property real room: mainWindow.contentItem.width - Theme.dp(32)
        z: 2501
        anchors.horizontalCenter: mainWindow.contentItem.horizontalCenter
        anchors.bottom: mainWindow.contentItem.bottom
        anchors.bottomMargin: Theme.dp(24) + mainWindow.callBarInset
        spacing: Theme.dp(8)

        Loader {
            active: ZaloClient.removal.pendingRecallMessage !== ""
            visible: active
            anchors.horizontalCenter: bottomBars.horizontalCenter
            sourceComponent: UndoBar {
                id: undoRecallBar
                objectName: "undoRecallBar"
                room: bottomBars.room
                secondsLeft: 3
                message: (mainWindow.width < Theme.dp(520) ? I18n.t("%1 giây", "%1 s")
                                                           : I18n.t("Tin nhắn sẽ được thu hồi sau %1 giây", "Message will be recalled in %1 s"))
                         .arg(undoRecallBar.secondsLeft)
                undoName: "undoRecallButton"
                undoText: I18n.t("Hoàn tác", "Undo")
                onUndoRequested: ZaloClient.removal.undoRecallMessage()
                ZButton {
                    objectName: "recallNowButton"
                    variant: "danger"
                    text: I18n.t("Thu hồi ngay", "Recall now")
                    onClicked: ZaloClient.removal.commitPendingRecall()
                }
            }
        }

        Loader {
            active: ZaloClient.removal.pendingMessageDeleteCount > 0
            visible: active
            anchors.horizontalCenter: bottomBars.horizontalCenter
            sourceComponent: UndoBar {
                id: undoMessageDeleteBar
                objectName: "undoMessageDeleteBar"
                room: bottomBars.room
                secondsLeft: 5
                message: ZaloClient.removal.pendingMessageDeleteCount > 1
                         ? I18n.t("%1 tin nhắn đã xóa", "%1 messages deleted").arg(ZaloClient.removal.pendingMessageDeleteCount)
                         : I18n.t("1 tin nhắn đã xóa", "1 message deleted")
                undoName: "undoMessageDeleteButton"
                undoText: I18n.t("Khôi phục (%1)", "Restore (%1)").arg(undoMessageDeleteBar.secondsLeft)
                onUndoRequested: ZaloClient.removal.undoDeleteMessages()
            }
        }

        Loader {
            active: ZaloClient.removal.pendingDeleteConversation !== ""
            visible: active
            anchors.horizontalCenter: bottomBars.horizontalCenter
            sourceComponent: UndoBar {
                objectName: "undoDeleteBar"
                room: bottomBars.room
                message: ZaloClient.removal.pendingDeleteCount > 1
                         ? I18n.t("Đã xóa %1 hội thoại", "%1 conversations deleted").arg(ZaloClient.removal.pendingDeleteCount)
                         : I18n.t("Đã xóa hội thoại", "Conversation deleted")
                undoName: "undoDeleteButton"
                undoText: I18n.t("Hoàn tác", "Undo")
                onUndoRequested: ZaloClient.removal.undoDeleteConversation()
            }
        }

        ZSurface {
            id: noticeBox
            objectName: "noticeBox"
            visible: false
            anchors.horizontalCenter: bottomBars.horizontalCenter
            width: Math.min(bottomBars.room, noticeText.implicitWidth + Theme.dp(32))
            height: noticeText.implicitHeight + Theme.dp(20)
            radius: Theme.dp(8)

            ZText {
                id: noticeText
                objectName: "noticeText"
                anchors.centerIn: noticeBox
                width: Math.min(implicitWidth, noticeBox.width - Theme.dp(32))
                wrapMode: Text.Wrap
                horizontalAlignment: Text.AlignHCenter
                font.pixelSize: Theme.fontSmall
            }
            Timer {
                id: noticeTimer
                interval: 4000
                onTriggered: noticeBox.visible = false
            }
        }
    }

    component LazyOverlay: Loader {
        id: lazyOverlay
        anchors.top: customTitleBar.bottom
        anchors.bottom: mainWindow.contentItem.bottom
        anchors.left: mainWindow.contentItem.left
        anchors.right: mainWindow.contentItem.right
        z: 900
        onActiveChanged: if (!lazyOverlay.active) ZaloClient.requestMemoryTrim()
    }
    LazyOverlay { active: ZaloClient.ui.showSettingsModal; source: active ? Qt.resolvedUrl("settings/SettingsModal.qml") : "" }
    LazyOverlay { id: profileOverlay; z: 920; active: ZaloClient.ui.showUserProfileModal; source: active ? Qt.resolvedUrl("modals/UserProfileModal.qml") : "" }
    LazyOverlay { id: myDocsProfileOverlay; z: 920; active: ZaloClient.ui.showMyDocsProfileModal; source: active ? Qt.resolvedUrl("modals/MyDocsProfileModal.qml") : "" }
    LazyOverlay { active: ZaloClient.ui.showAddFriendModal; source: active ? Qt.resolvedUrl("modals/AddFriendModal.qml") : "" }
    LazyOverlay { active: ZaloClient.ui.showCreateGroupModal; source: active ? Qt.resolvedUrl("modals/CreateGroupModal.qml") : "" }
    LazyOverlay { z: 905; active: ZaloClient.ui.labelMembersId > 0; source: active ? Qt.resolvedUrl("modals/LabelMembersModal.qml") : "" }
    LazyOverlay { active: ZaloClient.ui.showForwardModal; source: active ? Qt.resolvedUrl("modals/ForwardMessageModal.qml") : "" }
    LazyOverlay { active: ZaloClient.ui.showCreatePollModal; source: active ? Qt.resolvedUrl("modals/CreatePollModal.qml") : "" }
    LazyOverlay { active: ZaloClient.ui.groupCallPickerId !== ""; source: active ? Qt.resolvedUrl("modals/GroupCallPickerModal.qml") : "" }
    LazyOverlay { id: pollOverlay; z: 905; active: ZaloClient.polls.dialogId > 0; source: active ? Qt.resolvedUrl("modals/PollVoteDialog.qml") : "" }
    LazyOverlay { active: ZaloClient.groupAdmin.manageOpen; source: active ? Qt.resolvedUrl("modals/GroupManageModal.qml") : "" }
    LazyOverlay { active: ZaloClient.groupAdmin.joinOpen; source: active ? Qt.resolvedUrl("modals/GroupJoinModal.qml") : "" }
    LazyOverlay { active: ZaloClient.labels.manageOpen; source: active ? Qt.resolvedUrl("modals/LabelManageModal.qml") : "" }
    LazyOverlay { active: ZaloClient.ui.showBusinessToolsModal; source: active ? Qt.resolvedUrl("modals/BusinessToolsModal.qml") : "" }
    LazyOverlay { active: ZaloClient.ui.showBankAccountsModal; source: active ? Qt.resolvedUrl("modals/BankAccountsModal.qml") : "" }
    LazyOverlay {
        id: shortcutsHelpLoader
        z: 930
        active: ZaloClient.ui.showShortcutsHelp
        source: active ? Qt.resolvedUrl("settings/ShortcutsDialog.qml") : ""
    }
    Connections {
        target: shortcutsHelpLoader.item
        ignoreUnknownSignals: true
        function onCloseRequested(): void { ZaloClient.ui.showShortcutsHelp = false; }
    }

    Loader {
        id: appLinkPopupLoader
        active: false
        source: Qt.resolvedUrl("modals/AppLinkPopup.qml")
    }
    Connections {
        target: appLinkPopupLoader.item
        ignoreUnknownSignals: true
        function onClosed(): void { appLinkPopupLoader.active = false; }
    }
    Loader {
        id: hiddenPinPopupLoader
        active: false
        source: Qt.resolvedUrl("chat/HiddenPinPopup.qml")
    }
    Connections {
        target: hiddenPinPopupLoader.item
        ignoreUnknownSignals: true
        function onClosed(): void { hiddenPinPopupLoader.active = false; }
    }
    Connections {
        target: ZaloClient
        function onAppOnlyLinkRequested(url: string, title: string, thumb: string): void {
            appLinkPopupLoader.active = true;
            (appLinkPopupLoader.item as AppLinkPopup).show(url, title, thumb);
        }
        function onHiddenFlowRequested(flow: string, convId: string, convName: string, bypass: bool): void {
            hiddenPinPopupLoader.active = true;
            (hiddenPinPopupLoader.item as HiddenPinPopup).start(flow, convId, convName, bypass);
        }
    }

    LazyOverlay {
        z: 1500
        active: ImageViewerState.open || ZaloClient.screenshot.previewOpen
        source: active ? Qt.resolvedUrl("chat/ImageViewer.qml") : ""
    }

    LazyOverlay {
        id: callOverlayLoader
        z: 2000
        active: !!(ZaloClient.calls.phase !== "")
        source: active ? Qt.resolvedUrl("call/CallOverlay.qml") : ""
    }

    LazyOverlay {
        z: 950
        active: ZaloClient.showSyncPrompt && !ZaloClient.appLock.locked
        source: active ? Qt.resolvedUrl("modals/SyncPromptDialog.qml") : ""
    }

    Connections {
        target: ZaloClient.appLock
        function onLockedChanged(): void {
            if (!ZaloClient.appLock.locked) return;
            if (appLinkPopupLoader.item) (appLinkPopupLoader.item as AppLinkPopup).close();
            if (hiddenPinPopupLoader.item) (hiddenPinPopupLoader.item as HiddenPinPopup).close();
            ZaloClient.screenshot.closePreview();
        }
    }

    LazyOverlay {
        z: 3000
        active: ZaloClient.appLock.locked
        source: active ? Qt.resolvedUrl("auth/LockScreen.qml") : ""
    }

    function openLogoutDialog(): void {
        logoutDialogLazy.open();
    }
    LazyPopup {
        id: logoutDialogLazy
        ZConfirmDialog {
            id: logoutConfirmDialog
            objectName: "logoutConfirmDialog"
            parent: mainWindow.contentItem
            maxWidth: 380
            onAboutToShow: clearMediaOnLogoutCheck.checked = false
            danger: true
            title: I18n.t("Đăng xuất khỏi Zalos?", "Sign out of Zalos?")
            message: I18n.t("Zalos sẽ xóa lịch sử tin nhắn tạm trên máy. Bạn có thể giữ lại các ảnh, video và tệp đã tự lưu để không bị mất khi đăng nhập lại.",
                            "Zalos will clear temporary message history on this device. You can keep auto-saved photos, videos and files so nothing is lost when you sign back in.")
            okText: I18n.t("Đăng xuất", "Log out")
            ZCheckBox {
                id: clearMediaOnLogoutCheck
                objectName: "clearMediaOnLogoutCheck"
                Layout.fillWidth: true
                checked: false
                text: I18n.t("Xóa ảnh, video và tệp đã tự lưu trên máy", "Delete auto-saved photos, videos and files on this computer")
                onToggled: function(v: bool) { clearMediaOnLogoutCheck.checked = v; }
            }
            onAccepted: ZaloClient.logout(clearMediaOnLogoutCheck.checked)
        }
    }
}
