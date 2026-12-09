#include "zalo_client_internal.h"
#include "platform/android/android_platform.h"
#include "platform/app_settings.h"
#include "platform/background_portal.h"
#include "platform/print_portal.h"
#include "platform/theme_manager.h"
#include "platform/vulkan_probe.h"

#include <QCollator>
#include <QSysInfo>
#include <QTimeZone>
#include <algorithm>

namespace Zalos::Core::Network {

using namespace Detail;

void ZaloClient::openSettings(const QString& initialTab) {
    qWarning("[zalos] openSettings tab=%s", qPrintable(initialTab));
    loadServerSettings();
    m_ui->showSettings(initialTab);
}

QString ZaloClient::profileUserId() const { return m_activeProfile.userId; }
bool ZaloClient::profileIsSelf() const { return m_activeProfile.userId.isEmpty() || m_activeProfile.userId == m_myUid; }
bool ZaloClient::profileIsOnline() const {
    return !m_activeProfile.userId.isEmpty() && m_onlineIds.contains(m_activeProfile.userId);
}
QString ZaloClient::profileDisplayName() const { return m_activeProfile.displayName; }
QString ZaloClient::profileZaloName() const { return m_activeProfile.zaloName; }
QString ZaloClient::profileAvatar() const { return m_activeProfile.avatar; }
QString ZaloClient::profileCover() const { return m_activeProfile.cover; }
int ZaloClient::profileGender() const { return m_activeProfile.gender; }
QString ZaloClient::profileDob() const {
    if (!m_activeProfile.sdob.isEmpty() && !(m_activeProfile.sdob == QLatin1String("01/01/1970") && m_activeProfile.dob == 0)) {
        return m_activeProfile.sdob;
    }
    if (m_activeProfile.dob > 0) {
        return QDateTime::fromSecsSinceEpoch(m_activeProfile.dob, QTimeZone::utc()).toString(QStringLiteral("dd/MM/yyyy"));
    }
    return {};
}
QString ZaloClient::profileBio() const { return m_activeProfile.status; }
QString ZaloClient::profilePhone() const { return m_activeProfile.phoneNumber; }
bool ZaloClient::profileIsFriend() const { return m_activeProfile.isFriend; }
bool ZaloClient::profileIsOfficial() const {
    return isOfficialOrSystemAccount(m_activeProfile.userId, m_activeProfile.displayName);
}
bool ZaloClient::isOfficialAccountForTesting(const QJsonObject& user) { return isOfficialAccount(user); }
bool ZaloClient::profileIsBlocked() const { return m_activeProfile.isBlocked; }
bool ZaloClient::profileIsInactive() const { return m_inactiveIds.contains(m_activeProfile.userId); }

bool ZaloClient::currentConversationBlocked() const {
    return !m_currentConvId.isEmpty() && !isGroupThread(m_currentConvId) && m_blockedIds.contains(m_currentConvId);
}

void ZaloClient::noteAccountFlags(const QString& uid, const QJsonObject& profile) {
    if (uid.isEmpty() || uid.startsWith('g')) return;
    if (isOfficialAccount(profile)) m_officialIds.insert(uid);
    else if (profile.contains("type") || profile.contains("oaInfo") || profile.contains("bizPkg")) m_officialIds.remove(uid);
    bool changed = false;
    if (const QJsonValue status = profile.value("accountStatus"); !status.isUndefined() && !status.isNull()) {
        const bool inactive = status.toVariant().toInt() != 0;
        changed |= inactive ? !m_inactiveIds.contains(uid) : m_inactiveIds.contains(uid);
        if (inactive) m_inactiveIds.insert(uid);
        else m_inactiveIds.remove(uid);
    }
    if (const QJsonValue blocked = profile.value("isBlocked"); !blocked.isUndefined() && !blocked.isNull()) {
        const bool on = blocked.toVariant().toInt() == 1 || blocked.toBool();
        changed |= on ? !m_blockedIds.contains(uid) : m_blockedIds.contains(uid);
        if (on) m_blockedIds.insert(uid);
        else m_blockedIds.remove(uid);
    }
    if (changed && uid == m_currentConvId) {
        emit composerStateChanged();
        emit conversationStatusChanged();
    }
}
bool ZaloClient::profileLoading() const { return m_profileLoading; }

void ZaloClient::openUserProfile() {
    viewProfile(m_myUid);
}

void ZaloClient::viewProfile(const QString& userId) {
    m_profileRelatedGroups.clear();
    if (userId.isEmpty() || userId == m_myUid) {
        if (m_myProfile.userId.isEmpty()) {
            m_myProfile.userId = m_myUid;
            m_myProfile.displayName = m_userName;
            m_myProfile.avatar = m_userAvatar;
            m_myProfile.phoneNumber = m_userPhone;
        }
        m_activeProfile = m_myProfile;
        m_profileLoading = false;
        emit currentProfileChanged();
        m_ui->setShowUserProfileModal(true);
        return;
    }

    m_profileLoading = true;
    m_activeProfile = UserProfileData{};
    m_activeProfile.userId = userId;
    if (m_users.contains(userId)) {
        m_activeProfile.displayName = m_users[userId].name;
        m_activeProfile.avatar = m_users[userId].avatar;
    }
    m_activeProfile.isFriend = m_friendIds.contains(userId);
    m_activeProfile.isBlocked = false;
    emit currentProfileChanged();
    m_ui->setShowUserProfileModal(true);

    if (m_isLoggedIn && m_apiClient->session()) {
        if (userId != myCloudId()) {
            m_apiClient->session()->fetchRelatedFriendGroups({userId}, [this, userId](bool ok, const QJsonValue& data, const QString&, int) {
                if (!ok || !m_ui->showUserProfileModal() || m_activeProfile.userId != userId) return;
                const QJsonObject relMap = data.toObject().value("groupRelateds").toObject();
                const QJsonArray arr = relMap.value(userId).toArray();
                QVariantList groups;
                for (const QJsonValue& v : arr) {
                    const QString gid = v.isObject() ? v.toObject().value("grid").toString() : v.toString();
                    if (gid.isEmpty()) continue;
                    const Profile gp = m_groups.value(gid);
                    groups.append(QVariantMap{
                        {"id", gid},
                        {"name", gp.name.isEmpty() ? gid : gp.name},
                        {"avatar", gp.avatar},
                        {"memberCount", gp.memberCount},
                    });
                }
                m_profileRelatedGroups = groups;
                emit currentProfileChanged();
            });
        }
        auto applyProfileJson = [this, userId](const QJsonObject& p) {
            if (p.isEmpty() || !m_ui->showUserProfileModal() || m_activeProfile.userId != userId) return;
            const QString name = pickName(p);
            if (!name.isEmpty()) m_activeProfile.displayName = name;
            m_activeProfile.zaloName = p.value("zaloName").toString(m_activeProfile.displayName);
            m_activeProfile.avatar = p.value("avatar").toString(m_activeProfile.avatar);
            m_activeProfile.cover = backgroundOf(p);
            m_activeProfile.gender = p.value("gender").toInt(0);
            m_activeProfile.dob = p.value("dob").toVariant().toLongLong();
            m_activeProfile.sdob = p.value("sdob").toString();
            m_activeProfile.status = p.value("status").toString();
            m_activeProfile.phoneNumber = p.value("phoneNumber").toString();
            m_activeProfile.isFriend = p.value("isFr").toInt() == 1 || m_friendIds.contains(userId);
            m_activeProfile.isBlocked = p.value("isBlocked").toInt() == 1 || m_blockedIds.contains(userId);
            if (!name.isEmpty()) {
                m_users[userId] = {name, m_activeProfile.avatar, 0};
                persistProfile(userId, false);
                if (m_conversationModel->contains(userId)) applyProfileToConversation(userId);
                m_groupMembersCache.clear();
            m_messageModel->refreshSenders();
            }
            noteAccountFlags(userId, p);
        };
        m_apiClient->session()->fetchUserInfo({userId}, [this, userId, applyProfileJson](bool ok, const QJsonValue& data,
                                                                                         const QString&, int) {
            QJsonObject p;
            if (ok) {
                const QJsonObject changed = data.toObject().value("changed_profiles").toObject();
                if (changed.contains(userId)) {
                    p = changed.value(userId).toObject();
                } else if (changed.contains(userId + "_0")) {
                    p = changed.value(userId + "_0").toObject();
                } else if (!changed.isEmpty()) {
                    p = changed.begin().value().toObject();
                }
            }
            if (!p.isEmpty()) {
                m_profileLoading = false;
                applyProfileJson(p);
                emit currentProfileChanged();
                return;
            }
            if (!m_isLoggedIn || !m_apiClient->session()) {
                m_profileLoading = false;
                emit currentProfileChanged();
                return;
            }
            m_apiClient->session()->fetchGroupMembersInfo({userId}, [this, userId, applyProfileJson](bool ok2,
                                                                                                     const QJsonValue& d2,
                                                                                                     const QString&, int) {
                m_profileLoading = false;
                if (ok2) {
                    const QJsonObject profiles = d2.toObject().value("profiles").toObject();
                    QJsonObject p2;
                    if (profiles.contains(userId)) p2 = profiles.value(userId).toObject();
                    else if (profiles.contains(userId + "_0")) p2 = profiles.value(userId + "_0").toObject();
                    else if (!profiles.isEmpty()) p2 = profiles.begin().value().toObject();
                    if (!p2.isEmpty()) applyProfileJson(p2);
                }
                emit currentProfileChanged();
            });
        });
    }
}

void ZaloClient::closeUserProfile() { m_ui->setShowUserProfileModal(false); }

void ZaloClient::updateMyProfile(const QString& name, int gender, const QString& dob, const QString& bio) {
    if (name.trimmed().isEmpty()) {
        emit notice(L("Tên hiển thị không được để trống", "Display name cannot be empty"));
        emit profileUpdateFinished(false);
        return;
    }
    if (!m_isLoggedIn || !m_apiClient->session()) {
        emit notice(L("Không thể cập nhật hồ sơ: ", "Failed to update profile: ") + friendlyError(QStringLiteral("not_logged_in")));
        emit profileUpdateFinished(false);
        return;
    }
    const QString cleanName = name.trimmed();
    const QString cleanBio = bio.trimmed();
    const QString rawDob = dob.trimmed();
    QString apiDob;
    QString displayDob;
    qint64 dobSecs = m_myProfile.dob;
    if (!rawDob.isEmpty()) {
        QDate parsed = QDate::fromString(rawDob, QStringLiteral("dd/MM/yyyy"));
        if (!parsed.isValid()) parsed = QDate::fromString(rawDob, QStringLiteral("d/M/yyyy"));
        if (!parsed.isValid()) parsed = QDate::fromString(rawDob, QStringLiteral("dd-MM-yyyy"));
        if (!parsed.isValid()) parsed = QDate::fromString(rawDob, QStringLiteral("yyyy-MM-dd"));
        if (!parsed.isValid() || parsed.year() < 1900 || parsed > QDate::currentDate()) {
            emit notice(L("Ngày sinh không hợp lệ (dùng định dạng dd/MM/yyyy)",
                          "Invalid birthday (use dd/MM/yyyy format)"));
            emit profileUpdateFinished(false);
            return;
        }
        apiDob = parsed.toString(QStringLiteral("yyyy-MM-dd"));
        displayDob = parsed.toString(QStringLiteral("dd/MM/yyyy"));
        dobSecs = parsed.startOfDay(QTimeZone::utc()).toSecsSinceEpoch();
    } else if (m_myProfile.dob > 0) {
        const QDate existing = QDateTime::fromSecsSinceEpoch(m_myProfile.dob, QTimeZone::utc()).date();
        if (existing.isValid()) {
            apiDob = existing.toString(QStringLiteral("yyyy-MM-dd"));
            displayDob = existing.toString(QStringLiteral("dd/MM/yyyy"));
        }
    }
    const bool bioChanged = cleanBio != m_myProfile.status;
    auto left = std::make_shared<int>(bioChanged ? 2 : 1);
    auto failed = std::make_shared<bool>(false);
    QPointer<ZaloClient> self(this);
    const auto settle = [self, left, failed]() {
        if (!self || !self->m_isLoggedIn || --*left > 0 || *failed) return;
        emit self->notice(self->L("Đã cập nhật thông tin cá nhân", "Profile updated successfully"));
        emit self->profileUpdateFinished(true);
    };

    auto* session = m_apiClient->session();
    session->updateProfile(cleanName, gender, apiDob, [self, left, failed, settle, cleanName, gender, displayDob, dobSecs](bool ok, const QJsonValue&, const QString& err, int) {
        if (!self || !self->m_isLoggedIn) return;
        if (ok) {
            self->m_myProfile.displayName = cleanName;
            self->m_myProfile.gender = gender;
            self->m_myProfile.dob = dobSecs;
            self->m_myProfile.sdob = displayDob;
            self->m_userName = cleanName;
            self->m_activeProfile = self->m_myProfile;
            emit self->userProfileChanged();
            emit self->currentProfileChanged();
            self->saveSession();
        } else {
            if (!*failed) emit self->profileUpdateFinished(false);
            *failed = true;
            emit self->notice(self->L("Không thể cập nhật hồ sơ: ", "Failed to update profile: ") + self->friendlyError(err));
        }
        settle();
    });
    if (bioChanged) {
        session->updateProfileBio(cleanBio, [self, left, failed, settle, cleanBio](bool ok, const QJsonValue&, const QString& err, int) {
            if (!self || !self->m_isLoggedIn) return;
            if (ok) {
                self->m_myProfile.status = cleanBio;
                if (self->m_activeProfile.userId == self->m_myUid || self->m_activeProfile.userId.isEmpty()) self->m_activeProfile.status = cleanBio;
                emit self->userProfileChanged();
                emit self->currentProfileChanged();
                self->saveSession();
            } else {
                if (!*failed) emit self->profileUpdateFinished(false);
                *failed = true;
                emit self->notice(self->L("Không thể cập nhật trạng thái: ", "Failed to update status: ") + self->friendlyError(err));
            }
            settle();
        });
    }
}

void ZaloClient::updateMyStatus(const QString& status) {
    const QString clean = status.trimmed();
    if (clean == m_myProfile.status) return;
    const QString previous = m_myProfile.status;
    m_myProfile.status = clean;
    if (m_activeProfile.userId == m_myUid || m_activeProfile.userId.isEmpty()) m_activeProfile.status = clean;
    emit userProfileChanged();
    emit currentProfileChanged();
    saveSession();
    if (!m_isLoggedIn || !m_apiClient->session()) return;
    m_apiClient->session()->updateProfileBio(clean, [this, previous](bool ok, const QJsonValue&, const QString& err, int) {
        if (ok) {
            emit notice(L("Đã cập nhật trạng thái", "Status updated"));
            return;
        }
        m_myProfile.status = previous;
        if (m_activeProfile.userId == m_myUid || m_activeProfile.userId.isEmpty()) m_activeProfile.status = previous;
        emit userProfileChanged();
        emit currentProfileChanged();
        emit notice(L("Không thể cập nhật trạng thái: ", "Failed to update status: ") + friendlyError(err));
    });
}

void ZaloClient::blockUser(const QString& userId) {
    if (userId.isEmpty() || userId == m_myUid) return;
    if (m_activeProfile.userId == userId) m_activeProfile.isBlocked = true;
    m_blockedIds.insert(userId);
    emit currentProfileChanged();
    emit composerStateChanged();
    emit notice(L("Bạn đã chặn tin nhắn và cuộc gọi từ người này", "You blocked messages and calls from this person"));

    if (m_isLoggedIn && m_apiClient->session()) {
        m_apiClient->session()->blockUser(userId, [this, userId](bool ok, const QJsonValue&, const QString& err, int) {
            if (ok) {
                refreshBlockedUsers();
                return;
            }
            m_blockedIds.remove(userId);
            if (m_activeProfile.userId == userId) m_activeProfile.isBlocked = false;
            emit currentProfileChanged();
            emit composerStateChanged();
            emit notice(L("Không thể chặn: ", "Failed to block: ") + friendlyError(err));
        });
    }
}

void ZaloClient::unblockUser(const QString& userId) {
    if (userId.isEmpty() || userId == m_myUid) return;
    if (m_activeProfile.userId == userId) m_activeProfile.isBlocked = false;
    m_blockedIds.remove(userId);
    emit currentProfileChanged();
    emit composerStateChanged();
    emit notice(L("Đã bỏ chặn người dùng này", "User unblocked"));

    if (m_isLoggedIn && m_apiClient->session()) {
        m_apiClient->session()->unblockUser(userId, [this, userId](bool ok, const QJsonValue&, const QString& err, int) {
            if (ok) {
                refreshBlockedUsers();
                return;
            }
            m_blockedIds.insert(userId);
            if (m_activeProfile.userId == userId) m_activeProfile.isBlocked = true;
            emit currentProfileChanged();
            emit composerStateChanged();
            emit notice(L("Không thể bỏ chặn: ", "Failed to unblock: ") + friendlyError(err));
        });
    }
}

void ZaloClient::refreshBlockedUsers() {
    if (!m_isLoggedIn || !m_apiClient->session()) return;
    constexpr int kCount = 100;
    constexpr int kMaxPages = 100;
    const quint64 gen = ++m_blockedFetchGen;
    m_blockedPending.clear();
    m_blockedPendingIds.clear();
    auto requestPage = std::make_shared<std::function<void(int)>>();
    const std::weak_ptr<std::function<void(int)>> weakRequest = requestPage;
    *requestPage = [this, gen, weakRequest](int page) {
        if (!m_isLoggedIn || !m_apiClient->session()) return;
        m_apiClient->session()->fetchBlockedUsers(page, kCount, [this, gen, page, keep = weakRequest.lock()](bool ok, const QJsonValue& data, const QString&, int) {
            if (!m_isLoggedIn || gen != m_blockedFetchGen) return;
            const QJsonObject obj = data.toObject();
            const bool wellFormed = ok && (obj.contains("profiles") || data.isArray());
            if (!wellFormed) {
                m_blockedPending.clear();
                m_blockedPendingIds.clear();
                return;
            }
            const QJsonArray arr = obj.contains("profiles") ? obj.value("profiles").toArray() : data.toArray();
            for (const QJsonValue& v : arr) {
                const QJsonObject u = v.toObject();
                const QString uid = idOf(u.value("userId"));
                if (uid.isEmpty() || m_blockedPendingIds.contains(uid)) continue;
                m_blockedPendingIds.insert(uid);
                const QString name = pickName(u);
                const QString avatar = pickAvatar(u);
                if (!name.isEmpty() || !avatar.isEmpty()) {
                    Profile p = m_users.value(uid);
                    if (!name.isEmpty()) p.name = name;
                    if (!avatar.isEmpty()) p.avatar = avatar;
                    m_users.insert(uid, p);
                }
                m_blockedPending.append(QVariantMap{
                    {"userId", uid},
                    {"name", !name.isEmpty() ? name : displayNameOf(uid)},
                    {"avatar", !avatar.isEmpty() ? avatar : avatarOf(uid)},
                });
            }
            if (arr.size() >= kCount && page < kMaxPages && keep) {
                (*keep)(page + 1);
                return;
            }
            if (m_blockedIds != m_blockedPendingIds) {
                m_blockedIds = m_blockedPendingIds;
                emit composerStateChanged();
                emit currentProfileChanged();
            }
            m_blockedUsers = m_blockedPending;
            m_blockedPending.clear();
            m_blockedPendingIds.clear();
            emit blockedUsersChanged();
        });
    };
    (*requestPage)(1);
}

void ZaloClient::removeFriend(const QString& userId) {
    if (userId.isEmpty() || userId == m_myUid) return;
    if (!m_isLoggedIn || !m_apiClient->session()) {
        emit notice(L("Không thể xóa bạn bè: ", "Failed to remove friend: ") + friendlyError(QStringLiteral("not_logged_in")));
        return;
    }
    m_apiClient->session()->removeFriend(userId, [this, userId](bool ok, const QJsonValue&, const QString& err, int) {
        if (!m_isLoggedIn) return;
        if (!ok) {
            emit notice(L("Không thể xóa bạn bè: ", "Failed to remove friend: ") + friendlyError(err));
            return;
        }
        m_friendIds.remove(userId);
        persistProfile(userId, false);
        if (m_activeProfile.userId == userId) m_activeProfile.isFriend = false;
        rebuildContacts();
        emit currentProfileChanged();
        emit notice(L("Đã xóa khỏi danh sách bạn bè", "Removed from friends list"));
    });
}

void ZaloClient::openShareCard(const QString& userId, const QString& name) {
    if (userId.isEmpty()) return;
    m_ui->openForward({QStringLiteral("card"), {}, {}, name.isEmpty() ? displayNameOf(userId) : name, userId});
}

void ZaloClient::openSendCardPicker() {
    if (m_currentConvId.isEmpty()) return;
    m_ui->openForward({QStringLiteral("pickContact"), {}, {}, L("Gửi danh thiếp tới ", "Send a contact card to ") + m_currentConvName, {}});
}

QVariantList ZaloClient::friendsForCard(const QString& query, const QString& excludeGroupId) const {
    const QStringList terms = Models::foldTerms(query.trimmed());
    QSet<QString> exclude;
    if (const auto roster = m_groupRosters.constFind(excludeGroupId); !excludeGroupId.isEmpty() && roster != m_groupRosters.cend())
        exclude = QSet<QString>(roster->members.cbegin(), roster->members.cend());
    struct Row {
        QCollatorSortKey key;
        QVariantMap map;
    };
    QCollator collator;
    QVector<Row> rows;
    rows.reserve(m_friendIds.size());
    for (const QString& id : m_friendIds) {
        const QString name = displayNameOf(id);
        if (name.isEmpty()) continue;
        if (exclude.contains(id)) continue;
        if (!terms.isEmpty() && !Models::containsAllTerms(Models::foldForSearch(name), terms)) continue;
        rows.append(Row{collator.sortKey(name), QVariantMap{{"id", id}, {"name", name}, {"avatar", m_users.value(id).avatar}}});
    }
    std::sort(rows.begin(), rows.end(), [](const Row& a, const Row& b) { return a.key < b.key; });
    QVariantList out;
    out.reserve(rows.size());
    for (const Row& row : rows) out.append(row.map);
    return out;
}

QVariantList ZaloClient::conversationsForForward(const QString& query) const {
    const QString trimmed = query.trimmed();
    const QStringList terms = Models::foldTerms(trimmed);
    const bool revealHidden = m_conversationModel->hiddenPinReveal();
    QVector<const Models::ConversationItem*> matched;
    const auto& items = m_conversationModel->conversations();
    matched.reserve(items.size());
    for (const auto& c : items) {
        if (!revealHidden && m_hiddenChats->contains(c.id)) continue;
        if (!terms.isEmpty()) {
            const QString foldedName = c.foldedName.isEmpty() ? Models::foldForSearch(c.name) : c.foldedName;
            if (!Models::containsAllTerms(foldedName, terms)) continue;
        }
        matched.append(&c);
    }
    std::sort(matched.begin(), matched.end(), [](const Models::ConversationItem* a, const Models::ConversationItem* b) {
        if (a->isPinned != b->isPinned) return a->isPinned;
        return a->lastTs > b->lastTs;
    });
    QVariantList out;
    out.reserve(matched.size());
    for (const auto* c : matched) {
        out.append(QVariantMap{
            {QStringLiteral("id"), c->id},
            {QStringLiteral("name"), c->name},
            {QStringLiteral("avatarUrl"), c->avatarUrl},
            {QStringLiteral("isGroup"), c->isGroup},
            {QStringLiteral("memberCount"), c->memberCount},
            {QStringLiteral("memberAvatars"), m_conversationModel->memberAvatars(c->id)},
            {QStringLiteral("lastMessage"), c->lastMessage},
        });
    }
    return out;
}

void ZaloClient::shareMessage(const QString& targetThreadId, const QString& msgId) {
    QPointer<ZaloClient> guard(this);
    sendForward(targetThreadId, msgId, true, [guard, targetThreadId](bool ok) {
        if (guard) emit guard->forwardResult(targetThreadId, ok);
    }, true);
}

void ZaloClient::openShareModal(const QString& msgId, const QString& previewText) {
    if (!(m_messageModel->getMessageById(msgId).value("actions").toInt() & Models::MessageModel::ActionForward)) {
        emit notice(L("Không thể chia sẻ tin nhắn này", "This message can't be shared"));
        return;
    }
    m_ui->openForward({QStringLiteral("share"), msgId, {}, previewText, {}});
}

void ZaloClient::rememberSharedOrigin(const QString& serverId, const QVariantMap& origin) {
    if (serverId.isEmpty() || origin.isEmpty() || m_myUid.isEmpty()) return;
    constexpr int kMaxSharedOrigins = 500;
    const QString key = QStringLiteral("shares/") + m_myUid;
    Platform::AppSettings::Scope settings;
    QVariantList list = settings.value(key).toList();
    QVariantMap entry = origin;
    entry.insert(QStringLiteral("id"), serverId);
    list.append(entry);
    while (list.size() > kMaxSharedOrigins) list.removeFirst();
    settings.setValue(key, list);
}

void ZaloClient::restoreSharedOrigins() {
    if (m_myUid.isEmpty()) return;
    Platform::AppSettings::Scope settings;
    const QVariantList list = settings.value(QStringLiteral("shares/") + m_myUid).toList();
    for (const QVariant& value : list) {
        QVariantMap entry = value.toMap();
        const QString id = entry.take(QStringLiteral("id")).toString();
        m_messageModel->setSharedOrigin(id, entry);
    }
}

void ZaloClient::openForwardModal(const QString& msgId, const QString& previewText) {
    if (!(m_messageModel->getMessageById(msgId).value("actions").toInt() & Models::MessageModel::ActionForward)) {
        emit notice(L("Không thể chuyển tiếp tin nhắn này", "This message can't be forwarded"));
        return;
    }
    m_ui->openForward({QStringLiteral("message"), msgId, {}, previewText, {}});
}

void ZaloClient::changeGroupName(const QString& groupId, const QString& newName) {
    if (groupId.isEmpty() || newName.trimmed().isEmpty()) return;
    const QString cleanName = newName.trimmed();
    if (!m_isLoggedIn || !m_apiClient->session()) {
        emit notice(L("Không đổi được tên nhóm: ", "Failed to rename group: ") + friendlyError(QStringLiteral("not_logged_in")));
        return;
    }
    m_apiClient->session()->changeGroupName(groupId, cleanName, [this, groupId, cleanName](bool ok, const QJsonValue&, const QString& err, int) {
        if (!m_isLoggedIn) return;
        if (!ok) {
            emit notice(L("Không đổi được tên nhóm: ", "Failed to rename group: ") + friendlyError(err));
            return;
        }
        if (m_currentConvId == groupId) {
            m_currentConvName = cleanName;
            emit currentConversationChanged();
        }
        m_conversationModel->updateProfile(groupId, cleanName, QString());
        if (m_groups.contains(groupId)) {
            m_groups[groupId].name = cleanName;
            persistProfile(groupId, true);
        }
        if (m_offlineStore) m_offlineStore->saveConversation(m_conversationModel->conversation(groupId));
        emit notice(L("Đã đổi tên nhóm thành công", "Group name updated successfully"));
    });
}

void ZaloClient::addMemberToGroup(const QString& groupId, const QString& memberId) {
    if (groupId.isEmpty() || memberId.isEmpty()) return;
    if (m_isLoggedIn && m_apiClient->session()) {
        m_apiClient->session()->addUserToGroup(groupId, {memberId}, [this](bool ok, const QJsonValue&, const QString& err, int) {
            if (!ok) {
                emit notice(L("Thêm thành viên thất bại: ", "Failed to add member: ") + friendlyError(err));
            } else {
                emit notice(L("Đã thêm thành viên vào nhóm", "Member added to group"));
            }
        });
    }
}

void ZaloClient::addMembersToGroup(const QString& groupId, const QStringList& memberIds) {
    if (groupId.isEmpty() || memberIds.isEmpty()) return;
    if (!m_isLoggedIn || !m_apiClient->session()) {
        emit groupMembersAddFinished(false, L("Bạn cần đăng nhập trước.", "Please sign in first."));
        return;
    }
    m_apiClient->session()->addUserToGroup(groupId, memberIds,
        [this, groupId, count = memberIds.size()](bool ok, const QJsonValue&, const QString& err, int code) {
            if (!ok) {
                emit groupMembersAddFinished(false, L("Thêm thành viên thất bại: ", "Failed to add members: ") + friendlyError(err, code));
                return;
            }
            loadGroupInfo({groupId});
            emit groupMembersAddFinished(true, L("Đã thêm %1 thành viên vào nhóm", "Added %1 member(s) to the group").arg(count));
        });
}

void ZaloClient::removeMemberFromGroup(const QString& groupId, const QString& memberId) {
    if (groupId.isEmpty() || memberId.isEmpty()) return;
    if (m_isLoggedIn && m_apiClient->session()) {
        m_apiClient->session()->removeUserFromGroup(groupId, memberId, [this, groupId](bool ok, const QJsonValue&, const QString& err, int code) {
            if (!ok) {
                emit notice(L("Xóa thành viên thất bại: ", "Failed to remove member: ") + friendlyError(err, code));
                return;
            }
            loadGroupInfo({groupId});
            emit notice(L("Đã xóa thành viên khỏi nhóm", "Member removed from group"));
        });
    }
}

void ZaloClient::leaveGroup(const QString& groupId, bool silent) {
    if (groupId.isEmpty()) return;
    if (m_isLoggedIn && m_apiClient->session()) {
        QPointer<ZaloClient> self(this);
        m_apiClient->session()->leaveGroup(groupId, silent, [self, groupId](bool ok, const QJsonValue&, const QString& err, int) {
            if (!self) return;
            if (!ok) {
                emit self->notice(self->L("Rời nhóm thất bại: ", "Failed to leave group: ") + self->friendlyError(err));
            } else {
                emit self->notice(self->L("Đã rời nhóm thành công", "Left group successfully"));
                self->markThreadReadOnly(groupId, QStringLiteral("removed"), QDateTime::currentMSecsSinceEpoch());
            }
        });
    }
}

void ZaloClient::leaveGroupWithOwner(const QString& groupId, const QString& newOwnerId, bool silent) {
    if (groupId.isEmpty()) return;
    if (newOwnerId.trimmed().isEmpty()) {
        leaveGroup(groupId, silent);
        return;
    }
    if (!m_isLoggedIn || !m_apiClient || !m_apiClient->session()) return;
    QPointer<ZaloClient> self(this);
    m_apiClient->session()->changeGroupOwner(groupId, newOwnerId,
        [self, groupId, newOwnerId, silent](bool ok, const QJsonValue&, const QString& err, int code) {
            if (!self || !self->m_isLoggedIn) return;
            if (!ok) {
                emit self->notice(self->L("Không chuyển được quyền trưởng nhóm: ", "Could not transfer ownership: ")
                                  + self->friendlyError(err, code));
                return;
            }
            self->m_groupRosters[groupId].creator = newOwnerId;
            self->m_groupRosters[groupId].admins.remove(newOwnerId);
            self->m_groupMembersCache.remove(groupId);
            emit self->groupMembersChanged(groupId);
            self->leaveGroup(groupId, silent);
        });
}

QVariantMap ZaloClient::fileInfoForUrl(const QString& fileUrlOrPath) {
    const QUrl url(fileUrlOrPath);
    const QString path = url.isLocalFile() ? url.toLocalFile() : fileUrlOrPath;
    const QFileInfo fi(path);
    const QString ext = fi.suffix().toLower();
    const bool isImg = (ext == "jpg" || ext == "jpeg" || ext == "png" || ext == "webp" || ext == "gif" || ext == "bmp");
    const bool isVid = (ext == "mp4" || ext == "mov" || ext == "webm" || ext == "mkv" || ext == "avi");
    QVariantMap item;
    item["url"] = url.isLocalFile() ? url.toString() : QUrl::fromLocalFile(path).toString();
    item["path"] = path;
    item["name"] = fi.fileName();
    item["isImage"] = isImg;
    item["isVideo"] = isVid;
    item["size"] = fi.size();
    return item;
}

QVariantList ZaloClient::takePendingDraftAttachments() {
    return std::exchange(m_pendingDraftAttachments, {});
}

bool ZaloClient::pasteClipboardToDraft() {
    QClipboard* clip = QGuiApplication::clipboard();
    if (!clip) return false;
    const QMimeData* mime = clip->mimeData();
    if (!mime) return false;

    if (mime->hasImage()) {
        const QImage img = qvariant_cast<QImage>(mime->imageData());
        if (!img.isNull()) {
            const QString tempDir = Platform::StorageManager::privateTempDir();
            const QString tempPath = QString("%1/zalos_paste_%2_%3.png")
                                         .arg(tempDir)
                                         .arg(QDateTime::currentMSecsSinceEpoch())
                                         .arg(++m_localSeq);
            QPointer<ZaloClient> self(this);
            const QString convId = m_currentConvId;
            QThreadPool::globalInstance()->start([self, img, tempPath, convId]() {
                if (!img.save(tempPath, "PNG")) return;
                QObject* app = QCoreApplication::instance();
                if (!app) {
                    QFile::remove(tempPath);
                    return;
                }
                QMetaObject::invokeMethod(app, [self, tempPath, convId]() {
                    if (!self || self->m_currentConvId != convId) {
                        QFile::remove(tempPath);
                        if (self) emit self->notice(self->L("Đã hủy dán ảnh vì bạn đã chuyển cuộc trò chuyện",
                                                            "Paste cancelled because you switched conversations"));
                        return;
                    }
                    emit self->clipboardAttachmentsReady({self->fileInfoForUrl(tempPath)});
                }, Qt::QueuedConnection);
            });
            return true;
        }
    }

    if (mime->hasUrls()) {
        QVariantList list;
        for (const QUrl& url : mime->urls()) {
            const QString path = url.toLocalFile();
            if (path.isEmpty() || !QFileInfo::exists(path)) continue;
            list.append(fileInfoForUrl(path));
        }
        if (!list.isEmpty()) {
            emit clipboardAttachmentsReady(list);
            return true;
        }
    }
    return false;
}

bool ZaloClient::tryPasteClipboardImage() {
    if (m_currentConvId.isEmpty()) return false;
    QClipboard* clip = QGuiApplication::clipboard();
    if (!clip) return false;
    const QMimeData* mime = clip->mimeData();
    if (!mime) return false;

    if (mime->hasImage()) {
        const QImage img = qvariant_cast<QImage>(mime->imageData());
        if (!img.isNull()) {
            const QString tempDir = Platform::StorageManager::privateTempDir();
            const QString tempPath = QString("%1/zalos_paste_%2_%3.png")
                                         .arg(tempDir)
                                         .arg(QDateTime::currentMSecsSinceEpoch())
                                         .arg(++m_localSeq);
            QPointer<ZaloClient> self(this);
            const QString convId = m_currentConvId;
            QThreadPool::globalInstance()->start([self, img, tempPath, convId]() {
                if (!img.save(tempPath, "PNG")) return;
                QObject* app = QCoreApplication::instance();
                if (!app) {
                    QFile::remove(tempPath);
                    return;
                }
                QMetaObject::invokeMethod(app, [self, tempPath, convId]() {
                    if (!self || self->m_currentConvId != convId) {
                        QFile::remove(tempPath);
                        if (self) emit self->notice(self->L("Đã hủy dán ảnh vì bạn đã chuyển cuộc trò chuyện",
                                                            "Paste cancelled because you switched conversations"));
                        return;
                    }
                    self->sendFile(QUrl::fromLocalFile(tempPath).toString(), QString());
                }, Qt::QueuedConnection);
            });
            return true;
        }
    }

    if (mime->hasUrls()) {
        bool sent = false;
        for (const QUrl& url : mime->urls()) {
            const QString path = url.toLocalFile();
            if (path.isEmpty() || !QFileInfo::exists(path)) continue;
            sendFile(QUrl::fromLocalFile(path).toString(), QString());
            sent = true;
        }
        return sent;
    }
    return false;
}

bool ZaloClient::hasPinnedMessage() const {
    return !m_pinBoard->pins().isEmpty();
}

QString ZaloClient::currentPinnedMessageText() const {
    return m_pinBoard->pins().value(0).toMap().value("title").toString();
}

void ZaloClient::pinMessage(const QString& msgId) {
    m_pinBoard->pinMessage(msgId);
}

void ZaloClient::unpinMessage() {
    const QString top = m_pinBoard->pins().value(0).toMap().value("id").toString();
    if (!top.isEmpty()) m_pinBoard->unpin(top);
}

void ZaloClient::changeFriendAlias(const QString& friendId, const QString& newAlias) {
    if (friendId.isEmpty()) return;
    if (!m_isLoggedIn) {
        emit notice(L("Không đổi được biệt danh: ", "Failed to change alias: ") + friendlyError(QStringLiteral("not_logged_in")));
        return;
    }
    const QString clean = newAlias.trimmed();
    if (clean.isEmpty()) {
        if (!m_aliases.contains(friendId)) return;
        m_apiClient->session()->removeFriendAlias(friendId, [this, friendId](bool ok, const QJsonValue&,
                                                                             const QString& err, int code) {
            if (!ok) {
                emit notice(L("Không xóa được biệt danh: ", "Failed to remove alias: ") + friendlyError(err, code));
                return;
            }
            QHash<QString, QString> next = m_aliases;
            next.remove(friendId);
            m_groupMembersCache.clear();
            applyAliases(next);
            emit notice(L("Đã xóa biệt danh", "Alias removed"));
        });
        return;
    }
    m_apiClient->session()->changeFriendAlias(friendId, clean, [this, friendId, clean](bool ok, const QJsonValue&,
                                                                                       const QString& err, int code) {
        if (!ok) {
            emit notice(L("Không đổi được biệt danh: ", "Failed to change alias: ") + friendlyError(err, code));
            return;
        }
        QHash<QString, QString> next = m_aliases;
        next.insert(friendId, clean);
        m_groupMembersCache.clear();
        applyAliases(next);
        emit notice(L("Đã cập nhật biệt danh bạn bè", "Friend alias updated"));
    });
}

void ZaloClient::sendContactCard(const QString& targetThreadId, const QString& contactId, const QString& contactName, const QString& phone) {
    startContactCard(targetThreadId, contactId, contactName, phone, nullptr);
}

void ZaloClient::startContactCard(const QString& targetThreadId, const QString& contactId, const QString& contactName,
                                  const QString& phone, std::function<void(bool ok)> done) {
    if (targetThreadId.isEmpty() || contactId.isEmpty()) {
        if (done) done(false);
        return;
    }
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    const bool isGroup = isGroupThread(targetThreadId);
    QString name = contactName.isEmpty() ? displayNameOf(contactId) : contactName;
    if (contactId == m_myUid) name = m_userName;
    const QString avatar = contactId == m_myUid ? m_userAvatar : m_users.value(contactId).avatar;

    Models::MessageItem local;
    local.id = QStringLiteral("local-%1-%2").arg(now).arg(++m_localSeq);
    m_lastClientId = qMax(now, m_lastClientId + 1);
    local.cliMsgId = QString::number(m_lastClientId);
    local.text = name.isEmpty() ? L("Danh thiếp", "Contact card") : name;
    local.messageType = QStringLiteral("card");
    local.mediaUrl = avatar;
    local.extra = {{"uid", contactId}, {"phone", phone}};
    local.ts = now;
    local.timeStr = QDateTime::fromMSecsSinceEpoch(now).toString("HH:mm");
    local.isMine = true;
    local.senderId = m_myUid;
    local.senderName = m_userName;
    local.senderAvatar = m_userAvatar;
    local.status = QStringLiteral("sending");
    m_messageModel->mergeMessages(targetThreadId, {local});
    m_conversationModel->recordMessage(targetThreadId, L("[Danh thiếp] ", "[Contact card] ") + local.text,
                                       L("Bạn: ", "You: "), now, false);

    if (!m_isLoggedIn) {
        m_messageModel->setStatus(targetThreadId, local.id, QStringLiteral("failed"));
        emit notice(L("Cần kết nối tới Zalo để gửi danh thiếp", "Connect to Zalo to send a contact card"));
        if (done) done(false);
        return;
    }
    const QString localId = local.id;
    const QString cliMsgId = local.cliMsgId;
    auto fail = [this, targetThreadId, localId, done](const QString& why) {
        m_messageModel->setStatus(targetThreadId, localId, QStringLiteral("failed"));
        emit notice(L("Không gửi được danh thiếp: ", "Contact card not sent: ") + why);
        if (done) done(false);
    };
    QPointer<ZaloSession> session(m_apiClient->session());
    session->fetchUserQr({contactId}, [this, session, targetThreadId, isGroup, contactId, phone, localId, cliMsgId, fail, done](
                                          bool ok, const QJsonValue& data, const QString& error, int code) {
        if (!session) {
            if (done) done(false);
            return;
        }
        const QString qr = ok ? data.toObject().value(contactId).toString() : QString();
        if (qr.isEmpty()) {
            fail(ok ? L("máy chủ không trả về mã QR của người này", "the server returned no QR code for this person")
                    : friendlyError(error, code));
            return;
        }
        session->sendContactCard(targetThreadId, isGroup, contactId, qr, phone, cliMsgId,
            [this, targetThreadId, localId, fail, done](bool sent, const QJsonValue& reply, const QString& err, int errCode) {
                if (!sent) {
                    fail(friendlyError(err, errCode));
                    return;
                }
                m_messageModel->setStatus(targetThreadId, localId, QStringLiteral("sent"));
                const QString serverId = idOf(reply.toObject().value("msgId"));
                if (!serverId.isEmpty()) m_messageModel->confirmMessage(targetThreadId, localId, serverId);
                if (done) done(true);
            });
    });
}

void ZaloClient::forwardMessage(const QString& targetThreadId, const QString& msgId) {
    QPointer<ZaloClient> guard(this);
    sendForward(targetThreadId, msgId, true, [guard, targetThreadId](bool ok) {
        if (guard) emit guard->forwardResult(targetThreadId, ok);
    });
}

void ZaloClient::sendForward(const QString& targetThreadId, const QString& msgId, bool notifySuccess,
                             std::function<void(bool ok)> done, bool share) {
    if (targetThreadId.isEmpty() || msgId.isEmpty()) {
        if (done) done(false);
        return;
    }
    const QVariantMap item = m_messageModel->getMessageById(msgId);
    if (item.isEmpty()) {
        emit notice(L("Không tìm thấy tin nhắn cần chuyển tiếp", "Message to forward not found"));
        if (done) done(false);
        return;
    }
    if (!(item.value("actions").toInt() & Models::MessageModel::ActionForward)) {
        emit notice(L("Không thể chuyển tiếp tin nhắn này", "This message can't be forwarded"));
        if (done) done(false);
        return;
    }

    const QString text = item.value("text").toString();
    const QString href = item.value("href").toString().trimmed();
    const QString msgType = item.value("messageType").toString();
    const QString mediaUrl = item.value("mediaUrl").toString();
    const bool isMediaForward = (msgType == "image" || msgType == "file" || msgType == "video");
    const bool isBankForward = msgType == QLatin1String("bankcard");
    const bool isCardForward = msgType == QLatin1String("card");
    const bool isStickerForward = msgType == QLatin1String("sticker");
    QString plainForwardText = text;
    if (!href.isEmpty() && !plainForwardText.contains(href)) {
        plainForwardText = plainForwardText.isEmpty() ? href : (plainForwardText + QStringLiteral("\n") + href);
    }
    const QString resolvedText = isMediaForward || isBankForward || isStickerForward ? text : plainForwardText;
    if (isCardForward) {
        m_ui->closeForwardModal();
        startContactCard(targetThreadId, item.value("uid").toString(), text, item.value("phone").toString(),
                         [this, notifySuccess, done](bool ok) {
                             if (ok && notifySuccess) emit notice(L("Đã chuyển tiếp tin nhắn thành công", "Message forwarded successfully"));
                             if (done) done(ok);
                         });
        return;
    }
    QVariantMap shareOrigin;
    if (share) {
        const bool ownerIsMe = item.value("isMine").toBool();
        shareOrigin = QVariantMap{{QStringLiteral("sharedConvId"), m_currentConvId},
                                  {QStringLiteral("sharedConvName"), m_currentConvName},
                                  {QStringLiteral("sharedMsgId"), msgId},
                                  {QStringLiteral("sharedName"), ownerIsMe ? m_userName : item.value("senderName").toString()},
                                  {QStringLiteral("sharedAvatar"), ownerIsMe ? m_userAvatar : item.value("senderAvatar").toString()}};
    }
    const bool isGroup = isGroupThread(targetThreadId);
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    m_lastClientId = qMax(now, m_lastClientId + 1);
    const QString cliId = QString::number(m_lastClientId);

    Models::MessageItem local;
    local.id = QStringLiteral("local-%1-%2").arg(now).arg(++m_localSeq);
    local.cliMsgId = cliId;
    local.text = resolvedText;
    local.messageType = isMediaForward || isBankForward || isStickerForward ? msgType : QStringLiteral("text");
    local.mediaUrl = mediaUrl;
    if (isBankForward) {
        const QString holder = item.value("bankHolder").toString();
        local.extra = {{"binBank", item.value("bankBin").toInt()},
                       {"bankName", item.value("bankName").toString()},
                       {"accountNumber", item.value("bankAccount").toString()},
                       {"accountHolder", holder},
                       {"desc", holder}};
    }
    local.ts = now;
    local.timeStr = QDateTime::fromMSecsSinceEpoch(now).toString("HH:mm");
    local.isMine = true;
    local.isForwarded = true;
    local.senderId = m_myUid;
    local.senderName = m_userName;
    local.senderAvatar = m_userAvatar;
    local.status = QStringLiteral("sending");

    for (auto it = shareOrigin.cbegin(); it != shareOrigin.cend(); ++it) local.extra.insert(it.key(), it.value());
    m_messageModel->mergeMessages(targetThreadId, {local});
    m_conversationModel->recordMessage(targetThreadId, text.isEmpty() ? L("[Tệp đính kèm]", "[Attachment]") : text, L("Bạn: ", "You: "), now, false);

    m_ui->closeForwardModal();

    if (!m_isLoggedIn || !m_apiClient->session()) {
        m_messageModel->setStatus(targetThreadId, local.id, QStringLiteral("failed"));
        emit notice(L("Không chuyển tiếp được tin nhắn: chưa đăng nhập", "Couldn't forward message: not logged in"));
        if (done) done(false);
        return;
    }

    const QString localId = local.id;
    QPointer<ZaloClient> guard(this);
    auto finish = [guard, targetThreadId, localId, notifySuccess, done, shareOrigin](bool ok, const QJsonValue& res, const QString& err) {
        if (!guard) {
            if (done) done(false);
            return;
        }
        guard->m_messageModel->setStatus(targetThreadId, localId, ok ? QStringLiteral("sent") : QStringLiteral("failed"));
        if (ok) {
            const QString serverId = idOf(res.toObject().value("msgId"));
            if (!serverId.isEmpty()) {
                guard->m_messageModel->confirmMessage(targetThreadId, localId, serverId);
                if (!shareOrigin.isEmpty()) {
                    guard->m_messageModel->setSharedOrigin(serverId, shareOrigin);
                    guard->rememberSharedOrigin(serverId, shareOrigin);
                }
            }
            if (notifySuccess) emit guard->notice(guard->L("Đã chuyển tiếp tin nhắn thành công", "Message forwarded successfully"));
        } else {
            emit guard->notice(guard->L("Không chuyển tiếp được tin nhắn: ", "Couldn't forward message: ") + guard->friendlyError(err));
        }
        if (done) done(ok);
    };

    if (msgType == "image" || msgType == "file" || msgType == "video") {
        const QString href = item.value("href").toString();
        const QString cleanCaption = msgType == QLatin1String("file")
            ? QString()
            : sanitizeMediaCaption(text, {mediaUrl, href});
        const QString localPath = item.value("isMine").toBool() ? forwardableLocalPath(mediaUrl) : QString();
        const QString sourceUrl = ((msgType == QLatin1String("file") || msgType == QLatin1String("image") || msgType == QLatin1String("video"))
                                   && href.startsWith(QLatin1String("http")))
            ? href
            : mediaUrl;
        QString archivedPath;
        if (localPath.isEmpty() && m_mediaArchive) {
            archivedPath = m_mediaArchive->localPathForUrl(sourceUrl);
            if (archivedPath.isEmpty() && !mediaUrl.isEmpty() && mediaUrl != sourceUrl) {
                archivedPath = m_mediaArchive->localPathForUrl(mediaUrl);
            }
            if (!archivedPath.isEmpty() && !QFileInfo::exists(archivedPath)) {
                archivedPath.clear();
            }
        }
        if (!localPath.isEmpty()) {
            m_apiClient->session()->sendAttachment(targetThreadId, isGroup, localPath, cleanCaption,
                [finish](bool ok, const QJsonValue& data, const QString& err, int) { finish(ok, data, err); },
                cliId);
        } else if (!archivedPath.isEmpty()) {
            m_apiClient->session()->sendAttachment(targetThreadId, isGroup, archivedPath, cleanCaption,
                [finish](bool ok, const QJsonValue& data, const QString& err, int) { finish(ok, data, err); },
                cliId);
        } else if (!sourceUrl.isEmpty() && (sourceUrl.startsWith("http://") || sourceUrl.startsWith("https://"))) {
            QString name = msgType == QLatin1String("file") ? QFileInfo(text.trimmed()).fileName() : QString();
            if (name.isEmpty()) name = suggestedMediaFileName(sourceUrl);
            if (QFileInfo(name).suffix().isEmpty()) {
                name += msgType == QLatin1String("image") ? QStringLiteral(".jpg")
                      : msgType == QLatin1String("video") ? QStringLiteral(".mp4")
                                                          : QString();
            }
            const QString tempDir = QDir(Platform::StorageManager::privateTempDir())
                                        .filePath(QStringLiteral("zalos_fwd_%1_%2").arg(now).arg(++m_localSeq));
            QDir().mkpath(tempDir);
            const QString tempPath = QDir(tempDir).filePath(name);
            downloadToFile(sourceUrl, tempPath, [this, targetThreadId, isGroup, cleanCaption, tempDir, tempPath, cliId, finish](const QString& err) {
                if (!err.isEmpty()) {
                    QDir(tempDir).removeRecursively();
                    finish(false, {}, err);
                    return;
                }
                if (!m_apiClient || !m_apiClient->session()) {
                    QDir(tempDir).removeRecursively();
                    finish(false, {}, QStringLiteral("not_logged_in"));
                    return;
                }
                m_apiClient->session()->sendAttachment(targetThreadId, isGroup, tempPath, cleanCaption,
                    [finish, tempDir](bool ok, const QJsonValue& res, const QString& sErr, int) {
                        QDir(tempDir).removeRecursively();
                        finish(ok, res, sErr);
                    },
                    cliId);
            });
        } else if (msgType == QLatin1String("file") && !text.trimmed().isEmpty()
                   && !isBareMediaUrl(text.trimmed()) && !isBareLocalMediaPath(text.trimmed())) {
            m_apiClient->session()->sendText(targetThreadId, isGroup, text.trimmed(),
                [finish](bool ok, const QJsonValue& data, const QString& err, int) { finish(ok, data, err); },
                cliId);
        } else {
            finish(false, {}, QStringLiteral("media_unavailable"));
        }
    } else if (isStickerForward) {
        m_apiClient->session()->sendSticker(targetThreadId, isGroup, item.value("stickerId").toLongLong(),
            item.value("stickerCateId").toLongLong(), item.value("stickerType").toInt(),
            [finish](bool ok, const QJsonValue& data, const QString& err, int) { finish(ok, data, err); },
            cliId);
    } else if (isBankForward) {
        m_apiClient->session()->sendBankCard(targetThreadId, isGroup, item.value("bankBin").toInt(),
            item.value("bankAccount").toString(), item.value("bankHolder").toString(),
            [finish](bool ok, const QJsonValue& data, const QString& err, int) { finish(ok, data, err); },
            cliId);
    } else {
        m_apiClient->session()->sendText(targetThreadId, isGroup, plainForwardText,
            [finish](bool ok, const QJsonValue& data, const QString& err, int) { finish(ok, data, err); },
            cliId);
    }
}

void ZaloClient::setMobileSyncState(int state, const QString& status, int progress) {
    m_mobileSyncState = state;
    m_mobileSyncStatus = status;
    m_mobileSyncProgress = progress;
    emit mobileSyncStateChanged();
    emit mobileSyncProgressChanged();
}

bool ZaloClient::shouldOfferMobileSync() const {
    if (!m_isLoggedIn || m_myUid.isEmpty() || m_showSyncPrompt) return false;
    Platform::AppSettings::Scope settings;
    if (m_syncPromptDismissedThisSession) return false;
    if (settings.value(QStringLiteral("mobileSync/neverAsk/") + m_myUid).toBool()) return false;
    if (m_mobileSyncState != 0 && m_mobileSyncState != 5) return false;
    if (!m_offlineStore || !m_offlineStore->isDatabaseOpen()) return false;

    const QString cloudId = myCloudId();
    int threads = 0;
    for (const auto& conv : m_conversationModel->conversations()) {
        if (!cloudId.isEmpty() && conv.id == cloudId) continue;
        ++threads;
    }
    if (threads == 0) return false;
    return m_offlineStore->countMessagesUpTo(threads + 1) <= threads;
}

void ZaloClient::maybeOfferMobileSync() {
    if (!shouldOfferMobileSync()) return;
    m_showSyncPrompt = true;
    emit syncPromptChanged();
}

void ZaloClient::acceptSyncPrompt() {
    m_showSyncPrompt = false;
    emit syncPromptChanged();
    openSettings(QStringLiteral("sync"));
    requestMobileSync();
}

void ZaloClient::dismissSyncPrompt(bool permanently) {
    m_syncPromptDismissedThisSession = true;
    if (permanently && !m_myUid.isEmpty()) Platform::AppSettings::setValue(QStringLiteral("mobileSync/neverAsk/") + m_myUid, true);
    m_showSyncPrompt = false;
    emit syncPromptChanged();
}

void ZaloClient::requestMobileSync() {
    if (!m_isLoggedIn) {
        setMobileSyncState(5, L("Bạn cần đăng nhập trước khi đồng bộ.", "Sign in before syncing."), 0);
        return;
    }
    if (!m_myUid.isEmpty()) Platform::AppSettings::removeKey(QStringLiteral("mobileSync/neverAsk/") + m_myUid);
    const QString host = QHostInfo::localHostName();
    m_historySync->setLanguage(m_appLanguage);
    m_historySync->start(m_myUid, host.isEmpty() ? QStringLiteral("zalos") : host);
}

void ZaloClient::cancelMobileSync() {
    m_historySync->cancel();
    setMobileSyncState(0, QString(), 0);
}

void ZaloClient::handleMobileSyncControl(const QJsonObject& content) {
    m_historySync->handleControl(content);
}

void ZaloClient::setCurrentNavigationTab(const QString& tab) {
    if (m_currentNavigationTab != tab) {
        m_currentNavigationTab = tab;
        emit navigationTabChanged();
    }
}

void ZaloClient::setNotifyNewMessage(bool val) {
    if (m_notifyNewMessage != val) {
        m_notifyNewMessage = val;
        setPref(QStringLiteral("settings/notifyNewMessage"), m_notifyNewMessage, &ZaloClient::settingsChanged);
    }
}

void ZaloClient::setAntiPeeking(bool val) {
    if (m_antiPeeking == val) return;
    m_antiPeeking = val;
    setPref(QStringLiteral("settings/antiPeeking"), m_antiPeeking, &ZaloClient::settingsChanged);
}

void ZaloClient::setHideStrangers(bool val) {
    if (m_hideStrangers == val) return;
    m_hideStrangers = val;
    m_conversationModel->setHideStrangers(val);
    setPref(QStringLiteral("settings/hideStrangers"), m_hideStrangers, &ZaloClient::settingsChanged);
}

void ZaloClient::setNotifySound(bool val) {
    if (m_notifySound != val) {
        m_notifySound = val;
        setPref(QStringLiteral("settings/notifySound"), m_notifySound, &ZaloClient::settingsChanged);
    }
}

void ZaloClient::setOwnMessageSide(const QString& side) {
    const QString normalized = side == QLatin1String("left") ? side : QStringLiteral("right");
    if (m_ownMessageSide == normalized) return;
    m_ownMessageSide = normalized;
    setPref(QStringLiteral("settings/ownMessageSide"), m_ownMessageSide, &ZaloClient::settingsChanged);
}

void ZaloClient::setChatBackgroundMode(const QString& mode) {
    const QString normalized = mode == QLatin1String("avatar") || mode == QLatin1String("custom")
                                  ? mode : QStringLiteral("none");
    if (m_chatBackgroundMode != normalized) {
        m_chatBackgroundMode = normalized;
        setPref(QStringLiteral("settings/chatBackgroundMode"), m_chatBackgroundMode, &ZaloClient::settingsChanged);
        emit currentConversationBackgroundChanged();
    }
}

void ZaloClient::setChatBackgroundOpacity(qreal opacity) {
    const qreal bounded = qBound(0.05, opacity, 0.80);
    if (!qFuzzyCompare(m_chatBackgroundOpacity, bounded)) {
        m_chatBackgroundOpacity = bounded;
        setPref(QStringLiteral("settings/chatBackgroundOpacity"), m_chatBackgroundOpacity, &ZaloClient::settingsChanged);
    }
}

QString ZaloClient::currentConversationBackground() const {
    if (m_chatBackgroundMode == QLatin1String("avatar")) return m_currentConvAvatar;
    if (m_chatBackgroundMode == QLatin1String("custom") && !m_chatBackgroundImage.isEmpty())
        return QUrl::fromLocalFile(m_chatBackgroundImage).toString();
    return QString();
}

void ZaloClient::setChatBackgroundImage(const QString& urlOrPath) {
    const QString source = urlOrPath.startsWith(QLatin1String("file:"))
                              ? QUrl(urlOrPath).toLocalFile() : urlOrPath;
    if (source.isEmpty() || !QFileInfo::exists(source)) return;

    const QString dir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    QDir().mkpath(dir);
    const QString previous = m_chatBackgroundImage;
    QString target = QFileInfo(source).absoluteFilePath();
    if (previous.isEmpty() || target != QFileInfo(previous).absoluteFilePath()) {
        const QString suffix = QFileInfo(source).suffix().toLower();
        target = dir + QStringLiteral("/background-") + QString::number(QDateTime::currentMSecsSinceEpoch()) + QLatin1Char('.')
                 + (suffix.isEmpty() ? QStringLiteral("png") : suffix);
        if (!QFile::copy(source, target)) return;
        if (!previous.isEmpty() && QFileInfo(previous).absolutePath() == QFileInfo(target).absolutePath()) QFile::remove(previous);
    }

    m_chatBackgroundImage = target;
    m_chatBackgroundMode = QStringLiteral("custom");
    saveSession();
    emit settingsChanged();
    emit chatBackgroundImageChanged();
    emit currentConversationBackgroundChanged();
}

void ZaloClient::clearChatBackgroundImage() {
    bool changed = false;
    if (!m_chatBackgroundImage.isEmpty()) {
        QFile::remove(m_chatBackgroundImage);
        m_chatBackgroundImage.clear();
        changed = true;
        emit chatBackgroundImageChanged();
    }
    if (m_chatBackgroundMode == QLatin1String("custom")) {
        m_chatBackgroundMode = QStringLiteral("none");
        changed = true;
    }
    if (changed) {
        saveSession();
        emit settingsChanged();
        emit currentConversationBackgroundChanged();
    }
}

void ZaloClient::setShowLabelFolders(bool val) {
    if (m_showLabelFolders != val) {
        m_showLabelFolders = val;
        setPref(QStringLiteral("settings/showLabelFolders"), m_showLabelFolders, &ZaloClient::settingsChanged);
    }
}

void ZaloClient::setLabelFolderStyle(const QString& style) {
    if (style != QLatin1String("classic") && style != QLatin1String("squircle")
        && style != QLatin1String("outline") && style != QLatin1String("glass")) {
        return;
    }
    if (m_labelFolderStyle != style) {
        m_labelFolderStyle = style;
        setPref(QStringLiteral("settings/labelFolderStyle"), m_labelFolderStyle, &ZaloClient::settingsChanged);
    }
}

void ZaloClient::setLabelFolderBadge(const QString& badge) {
    if (badge != QLatin1String("initials") && badge != QLatin1String("folder")
        && badge != QLatin1String("tag")) {
        return;
    }
    if (m_labelFolderBadge != badge) {
        m_labelFolderBadge = badge;
        setPref(QStringLiteral("settings/labelFolderBadge"), m_labelFolderBadge, &ZaloClient::settingsChanged);
    }
}

void ZaloClient::setLabelFolderShowCount(bool val) {
    if (m_labelFolderShowCount != val) {
        m_labelFolderShowCount = val;
        setPref(QStringLiteral("settings/labelFolderShowCount"), m_labelFolderShowCount, &ZaloClient::settingsChanged);
    }
}

QString ZaloClient::currentDeviceSummary() const {
    const QString os = QSysInfo::prettyProductName().trimmed();
    const QString host = QSysInfo::machineHostName().trimmed();
    if (!os.isEmpty() && !host.isEmpty()) return os + QStringLiteral(" · ") + host;
    if (!os.isEmpty()) return os;
    if (!host.isEmpty()) return host;
    return QStringLiteral("Linux");
}

void ZaloClient::setComposerCompact(bool val) {
    if (m_composerCompact != val) {
        m_composerCompact = val;
        setPref(QStringLiteral("settings/composerCompact"), m_composerCompact, &ZaloClient::settingsChanged);
    }
}

void ZaloClient::setMapProvider(const QString& provider) {
    const QString normalized = (provider == QLatin1String("google") || provider == QLatin1String("apple")
                                || provider == QLatin1String("osm") || provider == QLatin1String("here")
                                || provider == QLatin1String("waze") || provider == QLatin1String("vietmap"))
                               ? provider : QStringLiteral("google");
    if (m_mapProvider != normalized) {
        m_mapProvider = normalized;
        setPref(QStringLiteral("settings/mapProvider"), m_mapProvider, &ZaloClient::settingsChanged);
    }
}

void ZaloClient::setShowBusinessButton(bool val) {
    if (m_showBusinessButton != val) {
        m_showBusinessButton = val;
        if (!val) m_ui->closeBusinessTools();
        setPref(QStringLiteral("settings/showBusinessButton"), m_showBusinessButton, &ZaloClient::settingsChanged);
    }
}

void ZaloClient::setShowKikiButton(bool val) {
    if (m_showKikiButton != val) {
        m_showKikiButton = val;
        if (!val && m_currentNavigationTab == QLatin1String("kiki")) {
            setCurrentNavigationTab(QStringLiteral("messages"));
        }
        setPref(QStringLiteral("settings/showKikiButton"), m_showKikiButton, &ZaloClient::settingsChanged);
    }
}

void ZaloClient::setHardwareAcceleration(bool val) {
    if (m_hardwareAcceleration == val) return;
    m_hardwareAcceleration = val;
    if (val) m_hardwareAccelerationFailed = false;
    Platform::RenderGuard::setHardwareAccelerationEnabled(val);
    emit settingsChanged();
}

void ZaloClient::setRenderBackendChoice(const QString& choice) {
    const QString normalized = choice == QLatin1String("opengl") || choice == QLatin1String("vulkan") ? choice
                                                                                                       : QStringLiteral("auto");
    if (m_renderBackendChoice == normalized) return;
    m_renderBackendChoice = normalized;
    Platform::RenderGuard::setBackendChoice(normalized);
    emit settingsChanged();
}

bool ZaloClient::s_vulkanProbeDisabled = false;

void ZaloClient::disableVulkanProbeForTesting() {
    s_vulkanProbeDisabled = true;
}

void ZaloClient::probeVulkanSupport() {
    if (m_vulkanProbeStarted) return;
    m_vulkanProbeStarted = true;
    auto finish = [this](int state) {
        if (m_vulkanSupport == state) return;
        m_vulkanSupport = state;
        emit vulkanSupportChanged();
    };
#if !QT_CONFIG(vulkan)
    finish(-1);
#else
    if (s_vulkanProbeDisabled) {
        finish(-1);
        return;
    }
    const QString platform = QGuiApplication::platformName();
    if (const int cached = Platform::VulkanProbe::cachedVerdict(platform)) {
        finish(cached);
        return;
    }
    auto* proc = new QProcess(this);
    proc->setProcessChannelMode(QProcess::MergedChannels);
    auto* timer = new QTimer(proc);
    timer->setSingleShot(true);
    connect(timer, &QTimer::timeout, proc, [proc]() { proc->kill(); });
    connect(proc, &QProcess::finished, this, [proc, finish, platform](int code, QProcess::ExitStatus status) {
        const bool ok = status == QProcess::NormalExit && code == 0;
        Platform::VulkanProbe::storeVerdict(platform, ok);
        finish(ok ? 1 : -1);
        proc->deleteLater();
    });
    connect(proc, &QProcess::errorOccurred, this, [proc, finish](QProcess::ProcessError error) {
        if (error != QProcess::FailedToStart) return;
        finish(-1);
        proc->deleteLater();
    });
    timer->start(8000);
    proc->start(QCoreApplication::applicationFilePath(), {QStringLiteral("--probe-vulkan"), platform});
#endif
}

void ZaloClient::showRendererFallbackNotice(const QString& kind) {
    showNotice(kind == QLatin1String("crash")
                   ? L("Lần trước Zalos gặp sự cố khi vẽ bằng card đồ họa nên đã chuyển về chế độ thường (không dùng GPU).",
                       "Zalos ran into a problem drawing with the graphics card last time, so it switched back to normal mode (no GPU).")
                   : L("Máy này không dùng được Vulkan nên Zalos đã chuyển về chế độ thường (không dùng GPU).",
                       "Vulkan is not available on this machine, so Zalos switched back to normal mode (no GPU)."));
}

QString ZaloClient::defaultReactionEmoji() const {
    for (const auto& r : kReactions) {
        if (m_defaultReaction == QLatin1String(r.key)) return QString::fromUtf8(r.emoji);
    }
    return QStringLiteral("👍");
}

void ZaloClient::setDefaultReaction(const QString& key) {
    bool valid = false;
    for (const auto& r : kReactions) {
        if (key == QLatin1String(r.key)) {
            valid = true;
            break;
        }
    }
    if (!valid || m_defaultReaction == key) return;
    m_defaultReaction = key;
    setPref(QStringLiteral("settings/defaultReaction"), m_defaultReaction, &ZaloClient::settingsChanged);
}

QVariantList ZaloClient::defaultReactionOptions() const {
    static constexpr const char* kCuratedKeys[] = {
        "like", "heart", "haha", "wow", "cry", "angry",
        "ok", "thanks", "love", "kiss", "handclap", "peace"
    };
    QVariantList list;
    for (const char* k : kCuratedKeys) {
        for (const auto& r : kReactions) {
            if (QLatin1String(r.key) == QLatin1String(k)) {
                list.append(QVariantMap{
                    {QStringLiteral("key"), QString::fromLatin1(r.key)},
                    {QStringLiteral("emoji"), QString::fromUtf8(r.emoji)}
                });
                break;
            }
        }
    }
    return list;
}

int ZaloClient::normalizeInterfaceScale(int pct) {
    return Platform::ThemeManager::normalizeScalePercent(pct);
}

void ZaloClient::setInterfaceScale(int pct) {
    const int normalized = normalizeInterfaceScale(pct);
    if (m_interfaceScale == normalized) return;
    m_interfaceScale = normalized;
    Platform::AppSettings::Scope settings;
    settings.setValue("appearance/interfaceScale", m_interfaceScale);
    if (Platform::ThemeManager::s_instance) {
        Platform::ThemeManager::s_instance->setInterfaceScalePercent(m_interfaceScale);
        if (m_messageModel) m_messageModel->setUiScale(Platform::ThemeManager::s_instance->uiScale());
    } else if (m_messageModel && m_interfaceScale > 0) {
        m_messageModel->setUiScale(m_interfaceScale / 100.0);
    }
    emit settingsChanged();
}

int ZaloClient::stepInterfaceScale(int delta) {
    const int dir = delta > 0 ? 1 : (delta < 0 ? -1 : 0);
    const int next = std::clamp(m_interfaceScale + dir * Platform::ThemeManager::kInterfaceScaleStep,
                                Platform::ThemeManager::kMinInterfaceScale,
                                Platform::ThemeManager::kMaxInterfaceScale);
    setInterfaceScale(next);
    return m_interfaceScale;
}

int ZaloClient::resetInterfaceScale() {
    setInterfaceScale(100);
    return m_interfaceScale;
}

void ZaloClient::setCustomWindowFrame(bool on) {
    if (m_customWindowFrame == on) return;
    m_customWindowFrame = on;
    Platform::WindowFrame::setCustomFrameEnabled(on);
    emit settingsChanged();
}

void ZaloClient::restartApp() {
    emit restartRequested();
}

void ZaloClient::quitApp() {
    qWarning("[zalos] quitApp: calling finishActivity");
    // finishActivity() ends the Android activity; QGuiApplication::quit() alone
    // does not end the Qt activity on Android.
    Platform::Android::finishActivity();
    QGuiApplication::quit();
}

QString ZaloClient::appVersion() const {
#ifdef ZALOS_APP_VERSION
    return QStringLiteral(ZALOS_APP_VERSION);
#else
    return QCoreApplication::applicationVersion();
#endif
}

QString ZaloClient::qtRuntimeVersion() const {
    return QString::fromLatin1(qVersion());
}

bool ZaloClient::multimediaAvailable() const {
    return Platform::MultimediaSupport::available();
}

bool ZaloClient::effectsAvailable() const {
    return true;
}

QString ZaloClient::rendererBackend() const {
    switch (QQuickWindow::graphicsApi()) {
    case QSGRendererInterface::Vulkan:
        return QStringLiteral("Vulkan");
    case QSGRendererInterface::OpenGL:
        return QStringLiteral("OpenGL");
    case QSGRendererInterface::Software:
        return L("Phần mềm", "Software");
    default:
        return L("Mặc định", "Default");
    }
}

bool ZaloClient::softwareRenderer() const {
    return QQuickWindow::graphicsApi() == QSGRendererInterface::Software
        || QQuickWindow::sceneGraphBackend().compare(QLatin1String("software"), Qt::CaseInsensitive) == 0
        || qEnvironmentVariable("QT_QUICK_BACKEND").compare(QLatin1String("software"), Qt::CaseInsensitive) == 0;
}

QString ZaloClient::platformName() const {
    return QGuiApplication::platformName();
}

void ZaloClient::trimMessageCaches() {
    if (m_rawMessages.size() <= 4000) return;
    QStringList removeIds;
    removeIds.reserve(m_rawMessages.size() - 3000);
    for (auto it = m_rawMessages.constBegin(); it != m_rawMessages.constEnd(); ++it) {
        if (m_messageThread.value(it.key()) != m_currentConvId) {
            removeIds.append(it.key());
            if (m_rawMessages.size() - removeIds.size() <= 3000) break;
        }
    }
    for (const QString& id : std::as_const(removeIds)) {
        m_rawMessages.remove(id);
        m_messageThread.remove(id);
        m_reactions.remove(id);
    }
}


void ZaloClient::setStartHiddenInTray(bool val) {
    if (m_startHiddenInTray != val) {
        m_startHiddenInTray = val;
        setPref(QStringLiteral("settings/startHiddenInTray"), m_startHiddenInTray, &ZaloClient::settingsChanged);
    }
}

void ZaloClient::setBlockTyping(bool val) {
    if (m_blockTyping != val) {
        m_blockTyping = val;
        setPref(QStringLiteral("privacy/blockTyping"), m_blockTyping, &ZaloClient::privacySettingsChanged);
    }
}

void ZaloClient::setBlockDelivered(bool val) {
    if (m_blockDelivered != val) {
        m_blockDelivered = val;
        setPref(QStringLiteral("privacy/blockDelivered"), m_blockDelivered, &ZaloClient::privacySettingsChanged);
    }
}

void ZaloClient::setBlockSeen(bool val) {
    if (m_blockSeen != val) {
        m_blockSeen = val;
        setPref(QStringLiteral("privacy/blockSeen"), m_blockSeen, &ZaloClient::privacySettingsChanged);
    }
}

void ZaloClient::setCloseToTray(bool val) {
    if (m_closeToTray == val) return;
    m_closeToTray = val;
    setPref(QStringLiteral("settings/closeToTray"), m_closeToTray, &ZaloClient::settingsChanged);
}

void ZaloClient::setTrayMonochrome(bool val) {
    if (m_trayMonochrome == val) return;
    m_trayMonochrome = val;
    setPref(QStringLiteral("settings/trayMonochrome"), m_trayMonochrome, &ZaloClient::settingsChanged);
}

bool ZaloClient::trayAvailable() const {
    if (m_trayAvailableOverride >= 0) return m_trayAvailableOverride != 0;
    const auto* tray = Platform::SystemTrayController::s_instance;
    return tray && tray->cachedAvailable();
}

QString ZaloClient::autostartFilePath() {
    const QString snapData = qEnvironmentVariable("SNAP_USER_DATA");
    if (qEnvironmentVariableIsSet("SNAP") && !snapData.isEmpty()) return snapData + "/.config/autostart/zalos.desktop";
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + "/autostart/zalos.desktop";
}

bool ZaloClient::startWithSystem() const {
    if (Platform::BackgroundPortal::inFlatpak()) return Platform::AppSettings::value("settings/flatpakAutostart", false).toBool();
    return QFile::exists(autostartFilePath());
}

void ZaloClient::setStartWithSystem(bool val) {
    if (Platform::BackgroundPortal::inFlatpak()) {
        if (!m_backgroundPortal) {
            m_backgroundPortal = new Platform::BackgroundPortal(this);
            connect(m_backgroundPortal, &Platform::BackgroundPortal::finished, this, [this](bool ok, bool autostart) {
                const bool wanted = Platform::AppSettings::value("settings/flatpakAutostartWanted", false).toBool();
                Platform::AppSettings::setValue("settings/flatpakAutostart", ok && autostart);
                if (wanted && !(ok && autostart)) {
                    emit notice(ok ? L("Hệ thống chưa cho phép Zalos khởi động cùng máy.", "The system didn't allow Zalos to start at login.")
                                   : L("Máy này chưa hỗ trợ cho Zalos khởi động cùng hệ thống.", "Starting Zalos at login isn't available on this computer."));
                }
                emit settingsChanged();
            });
        }
        Platform::AppSettings::setValue("settings/flatpakAutostartWanted", val);
        m_backgroundPortal->requestAutostart(val, L("Mở Zalos khi đăng nhập để nhận tin nhắn", "Open Zalos at login to receive messages"));
        return;
    }
    const QString path = autostartFilePath();
    if (val == QFile::exists(path)) return;
    if (!val) {
        QFile::remove(path);
    } else {
        const QString exe = qEnvironmentVariableIsSet("SNAP")
                                ? qEnvironmentVariable("SNAP_NAME", QStringLiteral("zalos"))
                                : (Fs::FileUtils::trustedAppImagePath().isEmpty() ? QCoreApplication::applicationFilePath() : Fs::FileUtils::trustedAppImagePath());
        QDir().mkpath(QFileInfo(path).absolutePath());
        QFile file(path);
        if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            emit notice(L("Không tạo được mục khởi động cùng hệ thống.", "Couldn't create the autostart entry."));
            return;
        }
        QString quoted = exe;
        quoted.replace('"', "\\\"");
        file.write(QStringLiteral("[Desktop Entry]\nType=Application\nName=Zalos\nComment=Zalo cho Linux\n"
                                  "Exec=\"%1\" --autostart\nIcon=zalos\nTerminal=false\nStartupNotify=false\n"
                                  "X-GNOME-Autostart-enabled=true\n").arg(quoted).toUtf8());
    }
    emit settingsChanged();
}

void ZaloClient::setSelectedRingtone(const QString& val) {
    if (m_selectedRingtone != val) {
        m_selectedRingtone = val;
        setPref(QStringLiteral("sound/selectedRingtone"), m_selectedRingtone, &ZaloClient::soundSettingsChanged);
    }
}

void ZaloClient::setSelectedRingback(const QString& val) {
    if (m_selectedRingback != val) {
        m_selectedRingback = val;
        setPref(QStringLiteral("sound/selectedRingback"), m_selectedRingback, &ZaloClient::soundSettingsChanged);
    }
}

void ZaloClient::setSelectedNotiSound(const QString& val) {
    if (m_selectedNotiSound != val) {
        m_selectedNotiSound = val;
        setPref(QStringLiteral("sound/selectedNotiSound"), m_selectedNotiSound, &ZaloClient::soundSettingsChanged);
    }
}

QString ZaloClient::customSoundLabel(const QString& key) const {
    if (!Platform::SoundEngine::isSystemKey(key)) return {};
    const QFileInfo fi(key.mid(7));
    return fi.fileName();
}

QString ZaloClient::soundKeyFromFileUrl(const QString& fileUrl) const {
    const QUrl u(fileUrl);
    const QString local = u.isLocalFile() ? u.toLocalFile() : fileUrl;
    if (local.isEmpty() || !QFileInfo::exists(local)) return {};
    return QStringLiteral("system:") + local;
}

void ZaloClient::playSoundPreview(const QString& soundType, const QString& soundKey) {
    if (soundKey == QLatin1String("none")) {
        stopSoundPreview();
        return;
    }
    m_currentPreviewSound = soundKey;
    m_currentPreviewType = soundType;
    m_isPreviewPlaying = true;
    emit previewPlayingChanged();
    const QString kind = (soundType == QLatin1String("ringtone") || soundType == QLatin1String("ringback"))
                             ? soundType
                             : QStringLiteral("notification");
    m_sound->play(kind, soundKey, false);

    if (!m_previewTimer) {
        m_previewTimer = new QTimer(this);
        m_previewTimer->setSingleShot(true);
        connect(m_previewTimer, &QTimer::timeout, this, [this]() {
            m_isPreviewPlaying = false;
            m_currentPreviewSound.clear();
            m_currentPreviewType.clear();
            emit previewPlayingChanged();
        });
    }
    m_previewTimer->start(Platform::SoundEngine::isSystemKey(soundKey) ? 8000
                                                                         : qMax(300, Platform::SoundEngine::durationMs(soundKey)));
}

void ZaloClient::stopSoundPreview() {
    if (m_previewTimer) m_previewTimer->stop();
    m_sound->stop();
    m_isPreviewPlaying = false;
    m_currentPreviewSound.clear();
    m_currentPreviewType.clear();
    emit previewPlayingChanged();
}

void ZaloClient::triggerSimulatedIncomingCall(const QString& callerName) {
    m_incomingCallerName = callerName.isEmpty() ? L("Người gọi Zalo", "Zalo caller") : callerName;
    m_incomingCallActive = true;
    emit incomingCallStateChanged(true);

    notifyIncomingCallDbus(m_incomingCallerName);
}

void ZaloClient::answerCall(bool withCamera) {
    m_incomingCallActive = false;
    if (m_calls) m_calls->accept(!withCamera);
    emit incomingCallStateChanged(false);
}

void ZaloClient::declineCall() {
    m_incomingCallActive = false;
    if (m_calls) m_calls->reject();
    emit incomingCallStateChanged(false);
}

QString ZaloClient::cachedVideoThumbnail(const QString& key) const {
    return Media::MediaUtils::cachedVideoThumbPath(key);
}

void ZaloClient::syncOfflineData() {
    m_offlineStore->startSyncRecovery();
    if (m_isLoggedIn) m_apiClient->session()->probeRealtime();
    else if (m_restoringSession && m_restoreRetryTimer->isActive()) m_restoreRetryTimer->start(0);
}

QVariantMap ZaloClient::parseBinNetPayload(const QByteArray& payload) {
    QVariantMap res;
    if (payload.isEmpty()) return res;

    auto msg = Crypto::DbCross::parseBinNet(reinterpret_cast<const uint8_t*>(payload.constData()), payload.size());
    res["text"] = QString::fromStdString(msg.text);
    res["dataSource"] = QString::fromStdString(msg.dataSource);
    res["quoteStatus"] = msg.quoteStatus;

    if (!msg.quote.msg.empty() || msg.quote.ownerId != 0) {
        QVariantMap q;
        q["ownerId"] = static_cast<qint64>(msg.quote.ownerId);
        q["cliMsgId"] = static_cast<qint64>(msg.quote.cliMsgId);
        q["msg"] = QString::fromStdString(msg.quote.msg);
        res["quote"] = q;
    }

    QVariantList attachList;
    for (const auto& a : msg.attachs) {
        QVariantMap att;
        att["type"] = QString::fromStdString(a.type);
        att["id"] = a.id;
        att["title"] = QString::fromStdString(a.title);
        att["href"] = QString::fromStdString(a.href);
        att["thumb"] = QString::fromStdString(a.thumb);
        att["ext"] = QString::fromStdString(a.ext);
        attachList.append(att);
    }
    res["attachs"] = attachList;

    QVariantList mentionList;
    for (const auto& m : msg.mentions) {
        QVariantMap men;
        men["uid"] = static_cast<qint64>(m.uid);
        men["pos"] = m.pos;
        men["len"] = m.len;
        mentionList.append(men);
    }
    res["mentions"] = mentionList;
    return res;
}

QVariantMap ZaloClient::deriveSrtpKeys(const QString& sessId) {
    QVariantMap res;
    QByteArray master30 = sessId.toUtf8();
    if (master30.size() < 30) {
        master30 = master30.leftJustified(30, '0');
    }
    auto keys = Call::ZCallEngine::deriveSrtpSessionKeys(master30);
    res["encKey"] = keys.encKey.toHex();
    res["authKey"] = keys.authKey.toHex();
    res["saltKey"] = keys.saltKey.toHex();
    return res;
}

void ZaloClient::notifyIncomingCallDbus(const QString& callerName) {
    qWarning("[zalos] incoming call notify: caller=%s", qPrintable(callerName));
    Platform::DesktopNotifications::Request request;
    request.title = m_antiPeeking || m_appLock->locked() ? L("Cuộc gọi đến", "Incoming call")
                                  : L("Cuộc gọi đến từ %1", "Incoming call from %1").arg(callerName);
    request.body = L("Đang đổ chuông...", "Ringing...");
    request.icon = QStringLiteral("call-start");
    request.category = QStringLiteral("call.incoming");
    request.actions = {{QStringLiteral("default"), L("Mở", "Open")},
                       {QStringLiteral("answer"), L("Trả lời", "Answer")},
                       {QStringLiteral("decline"), L("Từ chối", "Decline")}};
    request.urgency = 2;
    request.timeoutMs = 0;
    m_notifications->show(QStringLiteral("call"), request);
}

void ZaloClient::requestScreenshot(bool hideWindow) {
    if (m_screenshot) m_screenshot->captureRegion(hideWindow, 0);
}

void ZaloClient::sendProductToCurrentChat(const QString& name, const QString& price, const QString& description, const QString& imageUrl) {
    if (m_currentConvId.isEmpty()) {
        emit notice(L("Vui lòng mở một cuộc trò chuyện để gửi sản phẩm", "Please open a conversation to send product"));
        return;
    }
    QString text = QStringLiteral("🛍️ %1\n💰 %2").arg(name, price);
    if (!description.trimmed().isEmpty()) text += QStringLiteral("\n📝 %1").arg(description.trimmed());
    sendMessage(text);
    if (!imageUrl.trimmed().isEmpty()) {
        sendFile(imageUrl);
    }
    m_ui->closeBusinessTools();
    emit notice(L("Đã gửi thông tin sản phẩm vào hội thoại", "Product sent to conversation"));
}

void ZaloClient::printMedia(const QString& url) {
    if (url.isEmpty()) return;
    if (m_printPortal && m_printPortal->busy()) {
        emit notice(L("Đang chuẩn bị in, vui lòng đợi.", "Printing is already being prepared."));
        return;
    }
    fetchBytes(url, [this](const QByteArray& data, const QString& error) {
        const QImage image = error.isEmpty() ? QImage::fromData(data) : QImage();
        if (image.isNull()) {
            emit notice(L("Không tải được hình ảnh để in.", "Couldn't load picture for printing."));
            return;
        }
        if (!m_printPortal) {
            m_printPortal = new Platform::PrintPortal(this);
            connect(m_printPortal, &Platform::PrintPortal::finished, this, [this](Platform::PrintPortal::Result result) {
                switch (result) {
                case Platform::PrintPortal::Result::Sent:
                    emit notice(L("Đã gửi ảnh tới máy in.", "Picture sent to the printer."));
                    break;
                case Platform::PrintPortal::Result::Cancelled:
                    break;
                case Platform::PrintPortal::Result::NoPrinter:
                    emit notice(L("Chưa có máy in nào trên máy tính này. Hãy thêm máy in trong cài đặt hệ thống rồi thử lại.",
                                  "No printer is set up on this computer. Add one in your system settings and try again."));
                    break;
                case Platform::PrintPortal::Result::Failed:
                    emit notice(L("Không gửi được lệnh in. Hãy kiểm tra máy in rồi thử lại.",
                                  "Couldn't send the picture to the printer. Check the printer and try again."));
                    break;
                }
            });
        }
        if (m_printPortal->busy()) return;
        m_printPortal->print(image, L("Ảnh từ Zalos", "Picture from Zalos"));
    });
}

QVariantMap ZaloClient::windowGeometry() const {
    Platform::AppSettings::Scope settings;
    const bool hasPos = settings.contains(QStringLiteral("window/x"))
                        && settings.contains(QStringLiteral("window/y"));
    int x = settings.value(QStringLiteral("window/x"), -1).toInt();
    int y = settings.value(QStringLiteral("window/y"), -1).toInt();
    int w = qMax(480, settings.value(QStringLiteral("window/width"), 1040).toInt());
    int h = qMax(440, settings.value(QStringLiteral("window/height"), 680).toInt());
    const bool maximized = settings.value(QStringLiteral("window/maximized"), false).toBool();

    QScreen* screen = nullptr;
    const QList<QScreen*> screens = QGuiApplication::screens();
    if (hasPos && !screens.isEmpty()) {
        const QRect saved(x, y, w, h);
        screen = QGuiApplication::screenAt(saved.center());
        if (!screen) {
            for (QScreen* s : screens) {
                if (s && s->availableGeometry().intersects(saved)) {
                    screen = s;
                    break;
                }
            }
        }
    }
    if (!screen) screen = QGuiApplication::primaryScreen();
    if (screen) {
        const QRect avail = screen->availableGeometry();
        if (avail.isValid()) {
            w = qBound(qMin(480, avail.width()), w, avail.width());
            h = qBound(qMin(440, avail.height()), h, avail.height());
            if (hasPos) {
                x = qBound(avail.left(), x, avail.right() - w + 1);
                y = qBound(avail.top(), y, avail.bottom() - h + 1);
            }
        }
    }

    QVariantMap map;
    map[QStringLiteral("x")] = x;
    map[QStringLiteral("y")] = y;
    map[QStringLiteral("hasPosition")] = hasPos && screen != nullptr;
    map[QStringLiteral("width")] = w;
    map[QStringLiteral("height")] = h;
    map[QStringLiteral("maximized")] = maximized;
    return map;
}

void ZaloClient::saveWindowGeometry(int x, int y, int width, int height, bool maximized) {
    Platform::AppSettings::Scope settings;
    if (!maximized && width > 0 && height > 0) {
        settings.setValue(QStringLiteral("window/x"), x);
        settings.setValue(QStringLiteral("window/y"), y);
        settings.setValue(QStringLiteral("window/width"), width);
        settings.setValue(QStringLiteral("window/height"), height);
    }
    settings.setValue(QStringLiteral("window/maximized"), maximized);
}

void ZaloClient::syncCallTrayState() {
    auto* tray = Platform::SystemTrayController::s_instance;
    if (!tray) return;
    if (m_boundTray != tray) {
        m_boundTray = tray;
        connect(tray, &Platform::SystemTrayController::showCallWindowRequested, this, [this]() {
            emit windowActivationRequested(QString());
        });
        connect(tray, &Platform::SystemTrayController::acceptCallRequested, this, [this](bool noCam) {
            if (m_calls) m_calls->accept(noCam);
        });
        connect(tray, &Platform::SystemTrayController::rejectCallRequested, this, [this]() {
            if (m_calls) m_calls->reject();
        });
        connect(tray, &Platform::SystemTrayController::hangupCallRequested, this, [this]() {
            if (m_calls) m_calls->hangup();
        });
        connect(tray, &Platform::SystemTrayController::toggleCallMuteRequested, this, [this]() {
            if (m_calls) m_calls->setMuted(!m_calls->muted());
        });
        connect(tray, &Platform::SystemTrayController::toggleCallSpeakerRequested, this, [this]() {
            if (m_calls) m_calls->setSpeakerOff(!m_calls->speakerOff());
        });
        connect(tray, &Platform::SystemTrayController::toggleCallCameraRequested, this, [this]() {
            if (m_calls) m_calls->setCamera(!m_calls->cameraOn());
        });
        connect(tray, &Platform::SystemTrayController::toggleCallScreenShareRequested, this, [this]() {
            if (m_calls) m_calls->setScreenShare(!m_calls->screenShareOn());
        });
    }
    if (m_calls) {
        tray->setCallState(m_calls->phase(), m_calls->peerName(), m_calls->isVideo(), m_calls->muted(),
                           m_calls->speakerOff(), m_calls->cameraOn(), m_calls->screenShareOn());
    }
}

void ZaloClient::notifyWindowVisibility(bool visible) {
    setWindowVisible(visible);
    if (Platform::SystemTrayController::s_instance) {
        Platform::SystemTrayController::s_instance->setWindowVisible(visible);
    }
    syncCallTrayState();
}

void ZaloClient::hideWindowToTray() {
    syncCallTrayState();
    emit hideWindowRequested();
}

}
