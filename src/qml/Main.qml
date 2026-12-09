pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import QtQuick.Layouts
import Zalos

T.ApplicationWindow {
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
    font.family: Theme.fontFamily

    readonly property bool isCompactMode: width < Theme.dp(720)
    readonly property bool isShortMode: height < Theme.dp(600)
    readonly property bool isChatFocused: isCompactMode && ZaloClient.currentNavigationTab === "messages"
                                          && ZaloClient.currentConversationId !== ""
    property bool shortcutsHelpOpen: false
    readonly property bool anyModalOpen: mainWindow.shortcutsHelpOpen
                                      || ZaloClient.ui.showUserProfileModal
                                      || ZaloClient.pollDialogId > 0
                                      || ZaloClient.ui.showSettingsModal
                                      || ZaloClient.ui.showAddFriendModal
                                      || ZaloClient.ui.showCreateGroupModal
                                      || ZaloClient.ui.groupCallPickerId !== ""
                                      || ZaloClient.ui.showForwardModal
                                      || ZaloClient.ui.showCreatePollModal
                                      || ZaloClient.groupAdmin.manageOpen
                                      || ZaloClient.groupAdmin.joinOpen
                                      || ZaloClient.labels.manageOpen
                                      || ZaloClient.ui.showBusinessToolsModal
                                      || ZaloClient.ui.showBankAccountsModal
                                      || ZaloClient.showSyncPrompt
                                      || ZaloClient.screenshot.previewOpen
    readonly property CallOverlay callOverlay: callOverlayLoader.item as CallOverlay
    readonly property real callBarInset: callOverlay && !callOverlay.minimized ? callOverlay.controlBarHeight : 0
    function paneHasFocus(pane: Item): bool {
        let item = mainWindow.activeFocusItem;
        while (item) {
            if (item === pane) return true;
            item = item.parent;
        }
        return false;
    }
    function cyclePane(): void {
        const chat = chatAreaLoader.item as ChatArea;
        if (!chat) return;
        if (mainWindow.paneHasFocus(chatAreaLoader)) sidebar.focusConversationList();
        else chat.focusComposer();
    }
    function closeTopModal(): void {
        if (ZaloClient.screenshot.previewOpen) ZaloClient.screenshot.closePreview();
        else if (ZaloClient.showSyncPrompt) ZaloClient.dismissSyncPrompt(false);
        else if (mainWindow.shortcutsHelpOpen) mainWindow.shortcutsHelpOpen = false;
        else if (ZaloClient.ui.showUserProfileModal) {
            if (!(profileOverlay.item && (profileOverlay.item as UserProfileModal).cancelEditing())) ZaloClient.closeUserProfile();
        }
        else if (ZaloClient.pollDialogId > 0) {
            if (pollOverlay.item) (pollOverlay.item as PollVoteDialog).requestClose();
            else ZaloClient.closePollDialog();
        }
        else if (ZaloClient.ui.showBankAccountsModal) ZaloClient.ui.closeBankAccounts();
        else if (ZaloClient.ui.showBusinessToolsModal) ZaloClient.ui.closeBusinessTools();
        else if (ZaloClient.labels.manageOpen) ZaloClient.labels.manageOpen = false;
        else if (ZaloClient.groupAdmin.joinOpen) ZaloClient.groupAdmin.closeJoin();
        else if (ZaloClient.groupAdmin.manageOpen) ZaloClient.groupAdmin.closeManage();
        else if (ZaloClient.ui.groupCallPickerId !== "") ZaloClient.ui.closeGroupCallPicker();
        else if (ZaloClient.ui.showCreatePollModal) ZaloClient.ui.closeCreatePollModal();
        else if (ZaloClient.ui.showForwardModal) ZaloClient.ui.closeForwardModal();
        else if (ZaloClient.ui.showCreateGroupModal) ZaloClient.ui.closeCreateGroup();
        else if (ZaloClient.ui.showAddFriendModal) ZaloClient.ui.closeAddFriend();
        else if (ZaloClient.ui.showSettingsModal) ZaloClient.ui.closeSettings();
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
        const pct = delta === 0 ? ZaloClient.resetInterfaceScale() : ZaloClient.stepInterfaceScale(delta);
        mainWindow.showScaleNotice(pct);
    }
    readonly property bool inActiveCall: !!(ZaloClient.calls && ZaloClient.calls.phase.length > 0 && ZaloClient.calls.phase !== "ended")
    property bool forceQuit: false
    property int preHideVisibility: Window.AutomaticVisibility
    property int preScreenshotVisibility: Window.AutomaticVisibility
    property int lastShownVisibility: Window.Windowed

    flags: ZaloClient.customWindowFrameActive ? (Qt.Window | Qt.FramelessWindowHint) : Qt.Window

    header: WindowTitleBar {
        window: mainWindow
        visible: ZaloClient.customWindowFrameActive && mainWindow.visibility !== Window.FullScreen
        height: visible ? implicitHeight : 0
    }

    WindowResizeFrame {
        parent: T.Overlay.overlay
        window: mainWindow
        visible: ZaloClient.customWindowFrameActive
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
        if (!isMobile) {
            var geom = ZaloClient.windowGeometry()
            if (geom.width && geom.width >= minimumWidth) mainWindow.width = geom.width
            if (geom.height && geom.height >= minimumHeight) mainWindow.height = geom.height
            if (geom.hasPosition) {
                mainWindow.x = geom.x
                mainWindow.y = geom.y
            }
            if (geom.maximized) mainWindow.visibility = Window.Maximized
        } else {
            mainWindow.x = 0
            mainWindow.y = 0
        }
        ZaloClient.notifyWindowVisibility(mainWindow.visible && mainWindow.visibility !== Window.Hidden)
        mainWindow.ensureLoginWindowHeight()
    }

    function ensureLoginWindowHeight(): void {
        if (!loginLoader.active || !loginLoader.item) return;
        if (mainWindow.visibility !== Window.Windowed && mainWindow.visibility !== Window.AutomaticVisibility) return;
        var needed = (loginLoader.item as LoginView).requiredContentHeight || 0;
        var avail = Screen.desktopAvailableHeight > 0 ? Screen.desktopAvailableHeight - 40 : needed;
        var target = Math.min(needed, avail);
        if (target > mainWindow.height) {
            mainWindow.height = target;
        }
    }

    function recordGeometry(): void {
        if (mainWindow.visibility === Window.Maximized) {
            ZaloClient.saveWindowGeometry(mainWindow.x, mainWindow.y, mainWindow.width, mainWindow.height, true)
        } else if (mainWindow.visibility === Window.Windowed || mainWindow.visibility === Window.AutomaticVisibility) {
            ZaloClient.saveWindowGeometry(mainWindow.x, mainWindow.y, mainWindow.width, mainWindow.height, false)
        }
    }

    onXChanged: geomSaveTimer.restart()
    onYChanged: if (!isMobile) geomSaveTimer.restart()
    onWidthChanged: if (!isMobile) geomSaveTimer.restart()
    onHeightChanged: if (!isMobile) geomSaveTimer.restart()
    onVisibilityChanged: {
        recordGeometry()
        const shown = mainWindow.visibility
        if (shown === Window.Windowed || shown === Window.Maximized || shown === Window.FullScreen)
            lastShownVisibility = shown
        ZaloClient.notifyWindowVisibility(mainWindow.visible && mainWindow.visibility !== Window.Hidden)
    }
    onVisibleChanged: {
        ZaloClient.notifyWindowVisibility(mainWindow.visible && mainWindow.visibility !== Window.Hidden)
    }

    Timer {
        id: geomSaveTimer
        interval: 400
        repeat: false
        onTriggered: mainWindow.recordGeometry()
    }

    Connections {
        target: ZaloClient
        function onAppLanguageChanged(): void {
            if (I18n.currentLanguage !== ZaloClient.appLanguage) I18n.setLanguage(ZaloClient.appLanguage);
        }
        function onRequestHideForScreenshot(): void {
            if (mainWindow.visibility === Window.FullScreen
                    || mainWindow.visibility === Window.Maximized
                    || mainWindow.visibility === Window.Windowed) {
                mainWindow.preScreenshotVisibility = mainWindow.visibility;
            } else {
                mainWindow.preScreenshotVisibility = mainWindow.lastShownVisibility;
            }
            mainWindow.hide();
        }
        function onHideWindowRequested(): void {
            mainWindow.minimizeOrHideForCall();
        }
        function onRequestRestoreAfterScreenshot(): void {
            var target = mainWindow.preScreenshotVisibility;
            mainWindow.preScreenshotVisibility = Window.AutomaticVisibility;
            if (target === Window.AutomaticVisibility) {
                if (!mainWindow.visible
                        || mainWindow.visibility === Window.Hidden
                        || mainWindow.visibility === Window.Minimized) {
                    target = mainWindow.lastShownVisibility;
                }
            }
            if (target === Window.FullScreen) {
                if (!mainWindow.visible || mainWindow.visibility !== Window.FullScreen)
                    mainWindow.showFullScreen();
            } else if (target === Window.Maximized) {
                if (!mainWindow.visible || mainWindow.visibility !== Window.Maximized)
                    mainWindow.showMaximized();
            } else if (target !== Window.AutomaticVisibility) {
                if (!mainWindow.visible || mainWindow.visibility !== Window.Windowed)
                    mainWindow.showNormal();
            }
            mainWindow.raise();
            mainWindow.requestActivate();
        }
    }
    Connections {
        target: I18n
        function onLanguageChanged(lang: string): void {
            if (ZaloClient.appLanguage !== lang) ZaloClient.setAppLanguage(lang);
        }
    }

    function hideToTray(): void {
        mainWindow.recordGeometry();
        if (mainWindow.visibility === Window.Maximized || mainWindow.visibility === Window.FullScreen) {
            mainWindow.preHideVisibility = mainWindow.visibility;
        } else {
            mainWindow.preHideVisibility = Window.AutomaticVisibility;
        }
        mainWindow.hide();
    }

    function minimizeOrHideForCall(): void {
        if (ZaloClient.trayAvailable) {
            mainWindow.hideToTray();
        } else {
            mainWindow.recordGeometry();
            if (callOverlay) callOverlay.minimized = true;
            mainWindow.showMinimized();
        }
    }

    function toggleVisibility(): void {
        if (mainWindow.visible && mainWindow.visibility !== Window.Minimized) {
            mainWindow.hideToTray();
        } else {
            mainWindow.showAndActivate();
        }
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
            mainWindow.closeTopModal();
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

    onClosing: (close) => {
        if (mainWindow.forceQuit) return;
        if (isMobile) {
            // On Android an accepted window close does not finish the activity;
            // quit explicitly once navigation is exhausted.
            if (!mainWindow.mobileGoBack()) {
                // finish() must run before the accepted close tears the QML
                // engine down — a queued call would never execute.
                ZaloClient.quitApp();
                close.accepted = true;
            } else {
                close.accepted = false;
            }
            return;
        }
        mainWindow.recordGeometry();
        if (mainWindow.inActiveCall) {
            close.accepted = false;
            mainWindow.minimizeOrHideForCall();
        } else if (ZaloClient.closeToTray && ZaloClient.trayAvailable) {
            close.accepted = false;
            mainWindow.hideToTray();
        }
    }

    function showAndActivate(): void {
        if (mainWindow.preHideVisibility === Window.FullScreen) {
            mainWindow.showFullScreen();
        } else if (mainWindow.preHideVisibility === Window.Maximized) {
            mainWindow.showMaximized();
        } else if (mainWindow.visibility === Window.Minimized) {
            if (mainWindow.lastShownVisibility === Window.FullScreen)
                mainWindow.showFullScreen();
            else if (mainWindow.lastShownVisibility === Window.Maximized)
                mainWindow.showMaximized();
            else
                mainWindow.showNormal();
        } else {
            mainWindow.show();
        }
        mainWindow.preHideVisibility = Window.AutomaticVisibility;
        mainWindow.raise();
        mainWindow.requestActivate();
    }

    Rectangle {
        id: startupSplash
        anchors.fill: parent
        color: ThemeManager.backgroundColor
        visible: ZaloClient.isRestoringSession && !ZaloClient.isLoggedIn && !ZaloClient.isOfflineMode
        z: 999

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
                mipmap: true

                SequentialAnimation on scale {
                    running: startupSplash.visible && mainWindow.visible && mainWindow.visibility !== Window.Minimized
                    loops: Animation.Infinite
                    PropertyAnimation { to: 1.05; duration: 800; easing.type: Easing.InOutQuad }
                    PropertyAnimation { to: 1.0; duration: 800; easing.type: Easing.InOutQuad }
                }
            }

            Text {
                Layout.alignment: Qt.AlignHCenter
                text: "Zalos"
                font.family: Theme.fontFamily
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

                Text {
                    textFormat: Text.PlainText
                    text: ZaloClient.loginStatusMessage.length > 0 ? ZaloClient.loginStatusMessage
                                                                 : I18n.t("Đang kết nối tới máy chủ...", "Connecting to server...")
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.fontBody
                    color: ThemeManager.secondaryTextColor
                }
            }

            Text {
                Layout.alignment: Qt.AlignHCenter
                visible: ZaloClient.hasLoginError
                text: I18n.t("Đăng nhập bằng tài khoản khác", "Sign in with another account")
                font.family: Theme.fontFamily
                font.pixelSize: Theme.fontBody
                font.underline: switchAccountMouse.containsMouse
                color: Theme.zaloBlue
                MouseArea {
                    id: switchAccountMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: ZaloClient.logout()
                }
            }
        }
    }

    Loader {
        id: loginLoader
        active: !ZaloClient.isLoggedIn && !ZaloClient.isRestoringSession && !ZaloClient.isOfflineMode
        anchors.fill: parent
        source: active ? Qt.resolvedUrl("auth/LoginView.qml") : ""
        onLoaded: mainWindow.ensureLoginWindowHeight()
    }

    RowLayout {
        visible: ZaloClient.isLoggedIn || ZaloClient.isOfflineMode
        anchors.fill: parent
        spacing: 0

        NavigationRail {
            id: navigationRail
            objectName: "navigationRail"
            onShortcutsRequested: mainWindow.shortcutsHelpOpen = true
            onLogoutRequested: {
                clearMediaOnLogoutCheck.checked = false;
                logoutConfirmDialog.open();
            }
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
            active: ZaloClient.currentNavigationTab === "cloud"
            visible: active
            Layout.fillWidth: true
            Layout.fillHeight: true
            source: active ? Qt.resolvedUrl("sidebar/CloudView.qml") : ""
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

    readonly property bool shortcutsLive: (ZaloClient.isLoggedIn || ZaloClient.isOfflineMode)
                                       && !ZaloClient.appLock.locked
                                       && !mainWindow.anyModalOpen

    Shortcut {
        sequence: "Esc"
        enabled: mainWindow.anyModalOpen && !ZaloClient.appLock.locked && !ImageViewerState.open
        onActivated: mainWindow.closeTopModal()
    }

    Shortcut {
        sequences: ZaloClient.shortcuts.keySequences("privacy.antiPeeking")
        enabled: mainWindow.shortcutsLive
        onActivated: ZaloClient.setAntiPeeking(!ZaloClient.antiPeeking)
    }
    Shortcut {
        sequences: ZaloClient.shortcuts.keySequences("chat.next")
        enabled: mainWindow.shortcutsLive
        onActivated: ZaloClient.selectAdjacentConversation(1)
    }
    Shortcut {
        sequences: ZaloClient.shortcuts.keySequences("chat.previous")
        enabled: mainWindow.shortcutsLive
        onActivated: ZaloClient.selectAdjacentConversation(-1)
    }
    Shortcut {
        sequences: ZaloClient.shortcuts.keySequences("chat.nextPane")
        enabled: mainWindow.shortcutsLive && chatAreaLoader.active
        onActivated: mainWindow.cyclePane()
    }
    Shortcut {
        sequences: ZaloClient.shortcuts.keySequences("chat.previousPane")
        enabled: mainWindow.shortcutsLive && chatAreaLoader.active
        onActivated: mainWindow.cyclePane()
    }
    Repeater {
        model: 5
        delegate: Item {
            id: pinnedShortcut
            required property int index
            Shortcut {
                sequences: ZaloClient.shortcuts.keySequences("chat.pinned" + (pinnedShortcut.index + 1))
                enabled: mainWindow.shortcutsLive
                onActivated: ZaloClient.openPinnedConversation(pinnedShortcut.index + 1)
            }
        }
    }
    Shortcut {
        sequences: ZaloClient.shortcuts.keySequences("composer.voice")
        enabled: mainWindow.shortcutsLive && ZaloClient.currentConversationId.length > 0
        onActivated: {
            if (ZaloClient.voiceRecorder.recording) ZaloClient.voiceRecorder.stop();
            else ZaloClient.voiceRecorder.start();
        }
    }
    Shortcut {
        sequences: ZaloClient.shortcuts.keySequences("app.lock")
        enabled: ZaloClient.appLock.hasPasscode && !ZaloClient.appLock.locked
        onActivated: ZaloClient.appLock.lock()
    }
    Shortcut {
        sequences: ZaloClient.shortcuts.keySequences("app.hide")
        onActivated: {
            if (ZaloClient.trayAvailable) mainWindow.hideToTray();
            else mainWindow.showMinimized();
        }
    }
    Shortcut {
        sequences: ZaloClient.shortcuts.keySequences("app.screenshot")
        enabled: mainWindow.shortcutsLive
        onActivated: ZaloClient.requestScreenshot(false)
    }
    Shortcut {
        sequences: ZaloClient.shortcuts.keySequences("app.screenshotWindow")
        enabled: mainWindow.shortcutsLive
        onActivated: ZaloClient.screenshot.captureZalosWindow(0)
    }
    Shortcut {
        sequences: ZaloClient.shortcuts.keySequences("app.shortcuts")
        enabled: !ZaloClient.appLock.locked && (mainWindow.shortcutsLive || mainWindow.shortcutsHelpOpen)
        onActivated: mainWindow.shortcutsHelpOpen = !mainWindow.shortcutsHelpOpen
    }
    Shortcut {
        sequences: ZaloClient.shortcuts.keySequences("app.quit")
        onActivated: {
            mainWindow.forceQuit = true;
            Qt.quit();
        }
    }
    Shortcut {
        sequences: ZaloClient.shortcuts.keySequences("app.zoomIn")
        enabled: !mainWindow.wheelZoomSuppressed
        onActivated: mainWindow.applyZoomStep(1)
    }
    Shortcut {
        sequences: ZaloClient.shortcuts.keySequences("app.zoomOut")
        enabled: !mainWindow.wheelZoomSuppressed
        onActivated: mainWindow.applyZoomStep(-1)
    }
    Shortcut {
        sequences: ZaloClient.shortcuts.keySequences("app.zoomReset")
        enabled: !mainWindow.wheelZoomSuppressed
        onActivated: mainWindow.applyZoomStep(0)
    }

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
            friendToast.senderName = name;
            friendToast.requestMessage = message;
            friendToast.visible = true;
            friendToastTimer.restart();
        }
    }

    Rectangle {
        id: friendToast
        objectName: "friendRequestToast"
        property string senderName: ""
        property string requestMessage: ""
        visible: false
        z: 2502
        anchors.right: parent.right
        anchors.rightMargin: Theme.dp(16)
        anchors.top: parent.top
        anchors.topMargin: Theme.dp(16)
        width: Math.min(parent.width - Theme.dp(32), Theme.dp(360))
        height: friendToastRow.implicitHeight + Theme.dp(18)
        radius: Theme.radiusMedium
        color: ThemeManager.surfaceColor
        border.color: Theme.zaloBlue
        border.width: 1

        RowLayout {
            id: friendToastRow
            anchors.fill: parent
            anchors.leftMargin: Theme.dp(12)
            anchors.rightMargin: Theme.dp(10)
            spacing: Theme.dp(10)

            ZIcon {
                name: "user_add"
                size: 20
                color: Theme.zaloBlueTonalText
            }
            ColumnLayout {
                Layout.fillWidth: true
                spacing: Theme.dp(2)
                Text {
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    text: friendToast.senderName.length > 0
                          ? I18n.t("%1 đã gửi lời mời kết bạn", "%1 sent you a friend request").arg(friendToast.senderName)
                          : I18n.t("Có lời mời kết bạn mới", "New friend request")
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.fontSmall
                    font.weight: Font.DemiBold
                    color: ThemeManager.textColor
                    elide: Text.ElideRight
                }
                Text {
                    textFormat: Text.PlainText
                    visible: friendToast.requestMessage.length > 0
                    Layout.fillWidth: true
                    text: friendToast.requestMessage
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.fontCaption
                    color: ThemeManager.secondaryTextColor
                    elide: Text.ElideRight
                }
            }
            ZButton {
                objectName: "friendToastViewButton"
                variant: "tonal"
                text: I18n.t("Xem", "View")
                onClicked: {
                    friendToast.visible = false;
                    friendToastTimer.stop();
                    ZaloClient.openFriendRequests();
                }
            }
            ZIconButton {
                iconName: "close"
                width: Theme.dp(24)
                height: Theme.dp(24)
                iconSize: 14
                tooltip: I18n.t("Đóng", "Close")
                onClicked: {
                    friendToast.visible = false;
                    friendToastTimer.stop();
                }
            }
        }
        Timer {
            id: friendToastTimer
            interval: 6000
            onTriggered: friendToast.visible = false
        }
    }

    Rectangle {
        id: undoDeleteBar
        objectName: "undoDeleteBar"
        visible: ZaloClient.pendingDeleteConversation.length > 0
        z: 2501
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: Theme.dp(24) + mainWindow.callBarInset + (noticeBox.visible ? noticeBox.height + Theme.dp(8) : 0)
        width: Math.min(parent.width - Theme.dp(32), undoRow.implicitWidth + Theme.dp(24))
        height: Theme.dp(44)
        radius: Theme.dp(8)
        color: ThemeManager.surfaceColor
        border.color: ThemeManager.borderColor
        border.width: 1

        RowLayout {
            id: undoRow
            anchors.fill: parent
            anchors.leftMargin: Theme.dp(16)
            anchors.rightMargin: Theme.dp(8)
            spacing: Theme.dp(12)
            Text {
                Layout.fillWidth: true
                text: I18n.t("Đã xóa hội thoại", "Conversation deleted")
                elide: Text.ElideRight
                font.family: Theme.fontFamily
                font.pixelSize: Theme.fontBody
                color: ThemeManager.textColor
            }
            ZButton {
                objectName: "undoDeleteButton"
                variant: "tonal"
                text: I18n.t("Hoàn tác", "Undo")
                onClicked: ZaloClient.undoDeleteConversation()
            }
        }
    }

    Rectangle {
        id: undoRecallBar
        objectName: "undoRecallBar"
        visible: ZaloClient.pendingRecallMessage !== ""
        z: 2501
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: Theme.dp(24) + mainWindow.callBarInset
                              + (undoDeleteBar.visible ? undoDeleteBar.height + Theme.dp(8) : 0)
                              + (noticeBox.visible ? noticeBox.height + Theme.dp(8) : 0)
        width: Math.min(parent.width - Theme.dp(32), undoRecallRow.implicitWidth + Theme.dp(24))
        height: Theme.dp(44)
        radius: Theme.dp(8)
        color: ThemeManager.surfaceColor
        border.color: ThemeManager.borderColor
        border.width: 1

        RowLayout {
            id: undoRecallRow
            anchors.fill: parent
            anchors.leftMargin: Theme.dp(16)
            anchors.rightMargin: Theme.dp(8)
            spacing: Theme.dp(12)
            Text {
                Layout.fillWidth: true
                text: I18n.t("Tin nhắn sẽ được thu hồi", "Message will be recalled")
                elide: Text.ElideRight
                font.family: Theme.fontFamily
                font.pixelSize: Theme.fontBody
                color: ThemeManager.textColor
            }
            ZButton {
                objectName: "undoRecallButton"
                variant: "tonal"
                text: I18n.t("Hoàn tác", "Undo")
                onClicked: ZaloClient.undoRecallMessage()
            }
        }
    }

    Rectangle {
        id: noticeBox
        objectName: "noticeBox"
        visible: false
        z: 2500
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: Theme.dp(24) + mainWindow.callBarInset
        width: Math.min(parent.width - Theme.dp(32), noticeText.implicitWidth + Theme.dp(32))
        height: noticeText.implicitHeight + Theme.dp(20)
        radius: Theme.dp(8)
        color: ThemeManager.surfaceColor
        border.color: ThemeManager.borderColor
        border.width: 1

        Text {
            id: noticeText
            objectName: "noticeText"
            anchors.centerIn: parent
            width: Math.min(implicitWidth, parent.width - Theme.dp(32))
            wrapMode: Text.Wrap
            horizontalAlignment: Text.AlignHCenter
            font.family: Theme.fontFamily
            font.pixelSize: Theme.fontSmall
            color: ThemeManager.textColor
        }
        Timer {
            id: noticeTimer
            interval: 4000
            onTriggered: noticeBox.visible = false
        }
    }

    component LazyOverlay: Loader {
        anchors.fill: parent
        z: 900
    }
    LazyOverlay { active: ZaloClient.ui.showSettingsModal; source: active ? Qt.resolvedUrl("settings/SettingsModal.qml") : "" }
    LazyOverlay { id: profileOverlay; z: 920; active: ZaloClient.ui.showUserProfileModal; source: active ? Qt.resolvedUrl("modals/UserProfileModal.qml") : "" }
    LazyOverlay { active: ZaloClient.ui.showAddFriendModal; source: active ? Qt.resolvedUrl("modals/AddFriendModal.qml") : "" }
    LazyOverlay { active: ZaloClient.ui.showCreateGroupModal; source: active ? Qt.resolvedUrl("modals/CreateGroupModal.qml") : "" }
    LazyOverlay { active: ZaloClient.ui.showForwardModal; source: active ? Qt.resolvedUrl("modals/ForwardMessageModal.qml") : "" }
    LazyOverlay { active: ZaloClient.ui.showCreatePollModal; source: active ? Qt.resolvedUrl("modals/CreatePollModal.qml") : "" }
    LazyOverlay { active: ZaloClient.ui.groupCallPickerId !== ""; source: active ? Qt.resolvedUrl("modals/GroupCallPickerModal.qml") : "" }
    LazyOverlay { id: pollOverlay; z: 905; active: ZaloClient.pollDialogId > 0; source: active ? Qt.resolvedUrl("modals/PollVoteDialog.qml") : "" }
    LazyOverlay { active: ZaloClient.groupAdmin.manageOpen; source: active ? Qt.resolvedUrl("modals/GroupManageModal.qml") : "" }
    LazyOverlay { active: ZaloClient.groupAdmin.joinOpen; source: active ? Qt.resolvedUrl("modals/GroupJoinModal.qml") : "" }
    LazyOverlay { active: ZaloClient.labels.manageOpen; source: active ? Qt.resolvedUrl("modals/LabelManageModal.qml") : "" }
    LazyOverlay { active: ZaloClient.ui.showBusinessToolsModal; source: active ? Qt.resolvedUrl("modals/BusinessToolsModal.qml") : "" }
    LazyOverlay { active: ZaloClient.ui.showBankAccountsModal; source: active ? Qt.resolvedUrl("modals/BankAccountsModal.qml") : "" }
    LazyOverlay {
        id: shortcutsHelpLoader
        z: 930
        active: mainWindow.shortcutsHelpOpen
        source: active ? Qt.resolvedUrl("settings/ShortcutsDialog.qml") : ""
    }
    Connections {
        target: UiWindow
        function onShortcutsRequested(): void { mainWindow.shortcutsHelpOpen = true; }
    }
    Connections {
        target: shortcutsHelpLoader.item
        ignoreUnknownSignals: true
        function onCloseRequested(): void { mainWindow.shortcutsHelpOpen = false; }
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
        active: ImageViewerState.open
        source: active ? Qt.resolvedUrl("chat/ImageViewer.qml") : ""
        onActiveChanged: if (!active) ZaloClient.requestMemoryTrim()
    }

    LazyOverlay {
        z: 1550
        active: ZaloClient.screenshot.previewOpen
        source: active ? Qt.resolvedUrl("modals/ScreenshotPreviewModal.qml") : ""
        onActiveChanged: if (!active) ZaloClient.requestMemoryTrim()
    }

    LazyOverlay {
        id: callOverlayLoader
        z: 2000
        active: !!(ZaloClient.calls && ZaloClient.calls.phase.length > 0)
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

    ZConfirmDialog {
        id: logoutConfirmDialog
        objectName: "logoutConfirmDialog"
        maxWidth: Theme.dp(380)
        danger: true
        title: I18n.t("Đăng xuất khỏi Zalos?", "Sign out of Zalos?")
        okText: I18n.t("Đăng xuất", "Log out")
        Text {
            textFormat: Text.PlainText
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            text: I18n.t("Zalos sẽ xóa lịch sử tin nhắn tạm trên máy. Bạn có thể giữ lại các ảnh, video và tệp đã tự lưu để không bị mất khi đăng nhập lại.",
                         "Zalos will clear temporary message history on this device. You can keep auto-saved photos, videos and files so nothing is lost when you sign back in.")
            font.family: Theme.fontFamily
            font.pixelSize: Theme.fontBody
            color: ThemeManager.textColor
        }
        ZCheckBox {
            id: clearMediaOnLogoutCheck
            objectName: "clearMediaOnLogoutCheck"
            Layout.fillWidth: true
            checked: false
            text: I18n.t("Xóa ảnh, video và tệp đã tự lưu trên máy", "Delete auto-saved photos, videos and files on this computer")
            onToggled: (v) => clearMediaOnLogoutCheck.checked = v
        }
        onAccepted: ZaloClient.logout(clearMediaOnLogoutCheck.checked)
    }

    Connections {
        target: ZaloClient.ui
        function onLogoutConfirmRequested() {
            ZaloClient.ui.closeSettings();
            clearMediaOnLogoutCheck.checked = false;
            logoutConfirmDialog.open();
        }
    }
}
