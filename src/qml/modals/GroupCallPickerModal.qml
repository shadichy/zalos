pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import QtQuick.Layouts
import Zalos

Item {
    id: root
    readonly property string groupId: ZaloClient.ui.groupCallPickerId
    visible: root.groupId.length > 0
    anchors.fill: parent
    z: 200

    readonly property int maxOthers: 7
    property var members: []
    property var filteredMembers: []
    property var selectedMembers: ({})
    property int selectedCount: 0
    property string filterText: ""
    readonly property bool canCall: root.selectedCount > 0

    function foldText(t: string): string {
        return (t || "").toLowerCase().normalize("NFD").replace(/[̀-ͯ]/g, "").replace(/đ/g, "d");
    }

    function loadMembers(): void {
        var all = ZaloClient.groupMembers(root.groupId) || [];
        var others = [];
        for (var i = 0; i < all.length; ++i) {
            if (!all[i].isMe && all[i].id) others.push(all[i]);
        }
        root.members = others;
        root.updateFilter();
    }

    function updateFilter(): void {
        var q = root.foldText(root.filterText.trim());
        if (q.length === 0) {
            root.filteredMembers = root.members;
            return;
        }
        var out = [];
        for (var i = 0; i < root.members.length; ++i) {
            var m = root.members[i];
            var folded = m.foldedName !== undefined && m.foldedName !== null ? m.foldedName : root.foldText(m.name);
            if (folded.indexOf(q) >= 0) out.push(m);
        }
        root.filteredMembers = out;
    }

    function isSelected(id: string): bool {
        return Boolean(root.selectedMembers && root.selectedMembers[id]);
    }

    function toggleMember(id: string): void {
        var s = Object.assign({}, root.selectedMembers || {});
        if (s[id]) {
            delete s[id];
        } else {
            if (Object.keys(s).length >= root.maxOthers) return;
            s[id] = true;
        }
        root.selectedMembers = s;
        root.selectedCount = Object.keys(s).length;
    }

    function resetState(): void {
        root.filterText = "";
        searchInput.text = "";
        root.loadMembers();
        var s = {};
        if (root.members.length <= root.maxOthers) {
            for (var i = 0; i < root.members.length; ++i) s[root.members[i].id] = true;
        }
        root.selectedMembers = s;
        root.selectedCount = Object.keys(s).length;
    }

    function closeModal(): void {
        ZaloClient.ui.closeGroupCallPicker();
    }

    function submit(): void {
        if (!root.canCall) return;
        var gid = root.groupId;
        var ids = Object.keys(root.selectedMembers);
        root.closeModal();
        ZaloClient.startGroupCallWith(gid, ids);
    }

    Component.onCompleted: if (visible) root.resetState()
    onGroupIdChanged: if (visible) root.resetState()

    Connections {
        target: ZaloClient
        function onGroupMembersChanged(changedId: string): void {
            if (root.visible && changedId === root.groupId) root.loadMembers();
        }
    }

    ZModalScrim {
        shown: root.visible
        fadeDuration: 150
        onDismissed: root.closeModal()
    }

    Rectangle {
        id: modalCard
        objectName: "groupCallPickerCard"
        anchors.centerIn: parent
        width: Math.min(root.width - Theme.dp(32), Theme.dp(440))
        height: Math.min(root.height - Theme.dp(32), Theme.dp(560))
        scale: root.visible ? 1.0 : 0.94
        opacity: root.visible ? 1.0 : 0.0
        Behavior on scale { NumberAnimation { duration: 180; easing.type: Easing.OutBack } }
        Behavior on opacity { NumberAnimation { duration: 150 } }
        radius: Theme.dp(12)
        color: ThemeManager.surfaceColor
        border.color: ThemeManager.borderColor
        border.width: 1

        MouseArea { anchors.fill: parent }

        ColumnLayout {
            anchors.fill: parent
            anchors.margins: 20
            spacing: 12

            RowLayout {
                Layout.fillWidth: true
                spacing: 8

                Text {
                    Layout.fillWidth: true
                    text: I18n.t("Chọn người tham gia cuộc gọi", "Choose who to call")
                    textFormat: Text.PlainText
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.fontTitle
                    font.weight: Font.DemiBold
                    color: ThemeManager.textColor
                    elide: Text.ElideRight
                }

                ZIconButton {
                    Layout.alignment: Qt.AlignRight | Qt.AlignVCenter
                    width: Theme.dp(28)
                    height: Theme.dp(28)
                    iconName: "close"
                    iconSize: 16
                    iconColor: ThemeManager.secondaryTextColor
                    tooltip: I18n.t("Đóng", "Close")
                    onClicked: root.closeModal()
                }
            }

            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 1
                color: ThemeManager.borderColor
            }

            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: Theme.dp(36)
                radius: Theme.dp(8)
                color: ThemeManager.hoverColor
                border.color: searchInput.activeFocus ? Theme.zaloBlue : ThemeManager.borderColor
                border.width: 1

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 10
                    anchors.rightMargin: 10
                    spacing: 8

                    ZIcon {
                        name: "search"
                        size: 15
                        color: ThemeManager.secondaryTextColor
                    }

                    TextInput {
                        id: searchInput
                        ZEditMenu {
                            id: searchInputEditMenu
                            target: searchInput
                        }
                        TapHandler {
                            acceptedButtons: Qt.RightButton

                            enabled: !mainWindow.isMobile
                            onTapped: (point) => searchInputEditMenu.openAt(point.position)
                        }
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        verticalAlignment: TextInput.AlignVCenter
                        color: ThemeManager.textColor
                        font.family: Theme.fontFamily
                        font.pixelSize: Theme.fontSmall
                        selectByMouse: true
                        clip: true
                        onTextChanged: {
                            root.filterText = text;
                            root.updateFilter();
                        }

                        Text {
                            textFormat: Text.PlainText
                            anchors.fill: parent
                            verticalAlignment: Text.AlignVCenter
                            text: I18n.t("Tìm thành viên theo tên", "Search members by name")
                            color: ThemeManager.secondaryTextColor
                            font.family: Theme.fontFamily
                            font.pixelSize: Theme.fontSmall
                            elide: Text.ElideRight
                            visible: !searchInput.text && !searchInput.activeFocus
                        }
                    }
                }
            }

            Item {
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.minimumHeight: 80

                ListView {
                    id: memberListView
                    anchors.fill: parent
                    clip: true
                    spacing: 2
                    model: root.filteredMembers
                    T.ScrollBar.vertical: ZScrollBar { policy: T.ScrollBar.AsNeeded }

                    delegate: Rectangle {
                        id: memberRow
                        required property var modelData
                        readonly property string memberId: modelData.id || ""
                        readonly property string memberName: modelData.name || ""
                        readonly property string memberAvatar: modelData.avatar || ""
                        readonly property bool selected: root.isSelected(memberRow.memberId)
                        readonly property bool blocked: !memberRow.selected && root.selectedCount >= root.maxOthers
                        width: memberListView.width
                        height: Math.max(Theme.dp(52), memberRowLayout.implicitHeight + Theme.dp(10))
                        radius: Theme.dp(8)
                        opacity: memberRow.blocked ? 0.5 : 1.0
                        color: itemMouse.containsMouse && !memberRow.blocked ? ThemeManager.hoverColor : ThemeManager.hoverClearColor

                        RowLayout {
                            id: memberRowLayout
                            anchors.fill: parent
                            anchors.leftMargin: Theme.dp(8)
                            anchors.rightMargin: Theme.dp(8)
                            spacing: Theme.dp(12)

                            Rectangle {
                                Layout.preferredWidth: Theme.dp(20)
                                Layout.preferredHeight: Theme.dp(20)
                                radius: Theme.dp(10)
                                border.color: memberRow.selected ? Theme.zaloBlue : ThemeManager.borderColor
                                border.width: 2
                                color: memberRow.selected ? Theme.zaloBlue : "transparent"

                                ZIcon {
                                    visible: memberRow.selected
                                    anchors.centerIn: parent
                                    name: "check"
                                    size: 14
                                    color: "#FFFFFF"
                                }
                            }

                            ZAvatar {
                                size: 36
                                avatarUrl: memberRow.memberAvatar
                                name: memberRow.memberName
                            }

                            Text {
                                Layout.fillWidth: true
                                text: memberRow.memberName
                                textFormat: Text.PlainText
                                font.family: Theme.fontFamily
                                font.pixelSize: Theme.fontBody
                                color: ThemeManager.textColor
                                elide: Text.ElideRight
                            }
                        }

                        MouseArea {
                            id: itemMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: memberRow.blocked ? Qt.ArrowCursor : Qt.PointingHandCursor
                            onClicked: root.toggleMember(memberRow.memberId)
                        }
                    }
                }

                ZEmptyState {
                    objectName: "groupCallPickerEmptyState"
                    visible: memberListView.count === 0
                    anchors.centerIn: parent
                    width: Math.min(parent.width - 32, 320)
                    iconName: root.members.length === 0 ? "group_add" : "search"
                    title: root.members.length === 0
                           ? I18n.t("Đang tải danh sách thành viên", "Loading members")
                           : I18n.t("Không tìm thấy thành viên phù hợp", "No matching members")
                }
            }

            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 1
                color: ThemeManager.borderColor
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 8

                Text {
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    text: I18n.t("Đã chọn " + root.selectedCount + "/" + root.maxOthers,
                                 root.selectedCount + "/" + root.maxOthers + " selected")
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.fontSmall
                    color: ThemeManager.secondaryTextColor
                    elide: Text.ElideRight
                }

                Rectangle {
                    Layout.preferredWidth: cancelLabel.implicitWidth + 28
                    Layout.preferredHeight: 36
                    radius: 8
                    color: btnCancelMouse.containsMouse ? ThemeManager.hoverColor : ThemeManager.hoverClearColor
                    border.color: ThemeManager.borderColor
                    border.width: 1

                    Text {
                        id: cancelLabel
                        anchors.centerIn: parent
                        text: I18n.t("Hủy", "Cancel")
                        textFormat: Text.PlainText
                        font.family: Theme.fontFamily
                        font.pixelSize: Theme.fontBody
                        color: ThemeManager.textColor
                    }

                    MouseArea {
                        id: btnCancelMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: root.closeModal()
                    }
                }

                Rectangle {
                    objectName: "groupCallPickerSubmit"
                    Layout.preferredWidth: submitLabel.implicitWidth + 28
                    Layout.preferredHeight: 36
                    radius: 8
                    color: root.canCall ? (btnSubmitMouse.containsMouse ? Theme.zaloBlueHover : Theme.zaloBlue)
                                        : ThemeManager.dividerColor

                    Text {
                        id: submitLabel
                        anchors.centerIn: parent
                        text: I18n.t("Gọi video", "Video call")
                        textFormat: Text.PlainText
                        font.family: Theme.fontFamily
                        font.pixelSize: Theme.fontBody
                        font.weight: Font.DemiBold
                        color: root.canCall ? "#FFFFFF" : "#94A3B8"
                    }

                    MouseArea {
                        id: btnSubmitMouse
                        anchors.fill: parent
                        enabled: root.canCall
                        hoverEnabled: true
                        cursorShape: root.canCall ? Qt.PointingHandCursor : Qt.ArrowCursor
                        onClicked: root.submit()
                    }
                }
            }
        }
    }
}
