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
    readonly property int memberCount: memberRoster.allCount
    readonly property IdSet selectedMembers: IdSet {}
    readonly property int selectedCount: root.selectedMembers.count
    MemberRoster {
        id: memberRoster
    }
    property string filterText: ""
    readonly property bool canCall: root.selectedCount > 0

    function loadMembers(): void {
        memberRoster.setAll(ZaloClient.groupMembers(root.groupId));
        root.updateFilter();
    }

    function updateFilter(): void {
        memberRoster.filterByName(root.filterText);
    }

    function toggleMember(id: string): void {
        if (!root.selectedMembers.contains(id) && root.selectedCount >= root.maxOthers) return;
        root.selectedMembers.toggle(id);
    }

    function resetState(): void {
        root.filterText = "";
        searchInput.text = "";
        root.loadMembers();
        if (memberRoster.allCount <= root.maxOthers) root.selectedMembers.replace(memberRoster.ids());
        else root.selectedMembers.clear();
    }

    function closeModal(): void {
        ZaloClient.ui.closeGroupCallPicker();
    }

    function submit(): void {
        if (!root.canCall) return;
        var gid = root.groupId;
        var ids = root.selectedMembers.ids();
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
                    model: memberRoster.shown
                    T.ScrollBar.vertical: ZScrollBar { policy: T.ScrollBar.AsNeeded }

                    delegate: Rectangle {
                        id: memberRow
                        required property SocialMemberView modelData
                        readonly property string memberId: modelData.id
                        readonly property string memberName: modelData.name
                        readonly property string memberAvatar: modelData.avatar
                        readonly property bool selected: root.selectedMembers.count > 0 && root.selectedMembers.contains(memberRow.memberId)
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
                    width: Math.min(memberListView.width - 32, 320)
                    busy: root.memberCount === 0 && ZaloClient.currentConversationMemberCount > 1
                    iconName: root.memberCount === 0 ? "group" : "search"
                    title: root.memberCount === 0
                           ? (ZaloClient.currentConversationMemberCount > 1
                              ? I18n.t("Đang tải danh sách thành viên…", "Loading members…")
                              : I18n.t("Không có thành viên khác trong nhóm", "No other members in this group"))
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

                ZButton {
                    variant: "secondary"
                    text: I18n.t("Hủy", "Cancel")
                    onClicked: root.closeModal()
                }

                ZButton {
                    objectName: "groupCallPickerSubmit"
                    variant: "primary"
                    enabled: root.canCall
                    text: I18n.t("Gọi video", "Video call")
                    onClicked: root.submit()
                }
            }
        }
    }
}
