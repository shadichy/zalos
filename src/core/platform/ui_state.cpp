#include "ui_state.h"

#include <utility>

namespace Zalos::Core::Platform {

UiState::UiState(QObject* parent) : QObject(parent) {}

void UiState::setShowSettingsModal(bool show) {
    if (m_showSettingsModal == show) return;
    m_showSettingsModal = show;
    emit settingsModalChanged();
}

void UiState::showSettings(const QString& initialTab) {
    m_settingsInitialTab = initialTab.isEmpty() ? QStringLiteral("appearance") : initialTab;
    m_showSettingsModal = true;
    setShowUserProfileModal(false);
    emit settingsModalChanged();
}

void UiState::closeSettings() { setShowSettingsModal(false); }

void UiState::setShowUserProfileModal(bool show) {
    if (m_showUserProfileModal == show) return;
    m_showUserProfileModal = show;
    emit userProfileModalChanged();
}

void UiState::setShowAddFriendModal(bool show) {
    if (m_showAddFriendModal == show) return;
    m_showAddFriendModal = show;
    emit addFriendModalChanged();
}

void UiState::openAddFriend() {
    setShowCreateGroupModal(false);
    setShowAddFriendModal(true);
}

void UiState::closeAddFriend() { setShowAddFriendModal(false); }

void UiState::setShowCreateGroupModal(bool show) {
    if (m_showCreateGroupModal == show) return;
    m_showCreateGroupModal = show;
    emit createGroupModalChanged();
}

void UiState::openCreateGroup() {
    setShowAddFriendModal(false);
    m_addMembersGroupId.clear();
    setShowCreateGroupModal(true);
    emit createGroupModalChanged();
}

void UiState::openAddMembers(const QString& groupId) {
    if (groupId.isEmpty()) return;
    setShowAddFriendModal(false);
    m_addMembersGroupId = groupId;
    setShowCreateGroupModal(true);
    emit createGroupModalChanged();
}

void UiState::closeCreateGroup() {
    m_addMembersGroupId.clear();
    setShowCreateGroupModal(false);
}

void UiState::setShowConversationInfo(bool show) {
    if (m_showConversationInfo == show) return;
    m_showConversationInfo = show;
    emit conversationInfoChanged();
}

void UiState::toggleConversationInfo() { setShowConversationInfo(!m_showConversationInfo); }

void UiState::setShowForwardModal(bool show) {
    if (m_showForwardModal == show) return;
    m_showForwardModal = show;
    emit forwardModalChanged();
}

void UiState::openForward(ForwardRequest request) {
    m_forward = std::move(request);
    m_showForwardModal = true;
    emit forwardModalChanged();
}

void UiState::closeForwardModal() {
    m_showForwardModal = false;
    m_forward = ForwardRequest{QStringLiteral("message"), {}, {}, {}, {}};
    emit forwardModalChanged();
}

void UiState::setShowCreatePollModal(bool show) {
    if (m_showCreatePollModal == show) return;
    m_showCreatePollModal = show;
    emit createPollModalChanged();
}

void UiState::openCreatePollModal() { setShowCreatePollModal(true); }

void UiState::closeCreatePollModal() { setShowCreatePollModal(false); }

void UiState::setShowBusinessToolsModal(bool show) {
    if (m_showBusinessToolsModal == show) return;
    m_showBusinessToolsModal = show;
    emit businessToolsModalChanged();
}

void UiState::closeBusinessTools() { setShowBusinessToolsModal(false); }

void UiState::openBankAccounts(const QString& prefillText) {
    m_bankPrefillText = prefillText;
    m_showBankAccountsModal = true;
    emit bankAccountsModalChanged();
}

void UiState::closeBankAccounts() {
    if (!m_showBankAccountsModal && m_bankPrefillText.isEmpty()) return;
    m_showBankAccountsModal = false;
    m_bankPrefillText.clear();
    emit bankAccountsModalChanged();
}

void UiState::openGroupCallPicker(const QString& groupId) {
    if (groupId.isEmpty() || m_groupCallPickerId == groupId) return;
    m_groupCallPickerId = groupId;
    emit groupCallPickerChanged();
}

void UiState::closeGroupCallPicker() {
    if (m_groupCallPickerId.isEmpty()) return;
    m_groupCallPickerId.clear();
    emit groupCallPickerChanged();
}

void UiState::requestLogoutConfirm() {
    emit logoutConfirmRequested();
}

void UiState::reset() {
    setShowSettingsModal(false);
    setShowUserProfileModal(false);
    closeGroupCallPicker();
    m_forward.sourceMsgIds.clear();
}

}
