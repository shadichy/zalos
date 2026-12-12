#include "epoch_time.h"
#include "zalo_client_internal.h"
#include "bank_catalog.h"
#include "platform/app_settings.h"
#include "json_view.h"
#include "guarded_network_access_manager.h"

#include <QCoreApplication>
#include <QFile>
#include <QPointer>
#include <QImage>
#include <QImageReader>
#include <QThreadPool>
#include <QUuid>

#ifdef ZALOS_PLATFORM_ANDROID
#include "platform/android/android_bridge.h"
#endif

#include <functional>

namespace Zalos::Core::Network {

using namespace Detail;
bool ZaloClient::loadOfflineCache() {
    if (!m_offlineStore || m_cachedUid.isEmpty() || m_offlineStore->ownerUid() != m_cachedUid) return false;
    if (m_myUid.isEmpty()) m_myUid = m_cachedUid;
    if (m_mediaArchive) m_mediaArchive->bindAccount(m_cachedUid);
    if (m_dataTransfer) m_dataTransfer->refreshEstimateAsync();
    loadDrafts();
    hydrateProfilesFromStore();
    const bool hasConversations = hydrateConversations();
    migrateCachedParses();
    return hasConversations;
}

void ZaloClient::hydrateProfilesFromStore() {
    for (const auto& p : m_offlineStore->loadProfiles()) {
        if (p.isGroup) {
            if (!m_groups.contains(p.id)) m_groups[p.id] = {p.name, p.avatar, p.memberCount};
            m_groupIds.insert(p.id);
        } else {
            if (!m_users.contains(p.id)) m_users[p.id] = {p.name, p.avatar, 0};
            if (p.isFriend) {
                m_friendIds.insert(p.id);
                m_friendsKnown = true;
            }
            if (p.isOfficial && !p.isFriend) m_officialIds.insert(p.id);
        }
    }
}

bool ZaloClient::hydrateConversations() {
    const auto convs = m_offlineStore->loadConversations();
    QStringList needPrefix;
    for (const auto& c : convs)
        if (c.isGroup && c.senderPrefix.isEmpty() && !c.lastMessage.isEmpty()) needPrefix.append(c.id);
    const auto latestByConv = m_offlineStore->loadLatestMessages(needPrefix);
    m_conversationModel->beginBatch();
    struct BatchGuard {
        Models::ConversationModel* model;
        ~BatchGuard() { model->endBatch(); }
    } batchGuard{m_conversationModel};
    m_offlineStore->beginBatch();
    for (const auto& c : convs) {
        Models::ConversationItem item = c;
        if (item.name.compare(QLatin1String("Cloud của tôi"), Qt::CaseInsensitive) == 0
            || item.name.compare(QLatin1String("My Cloud"), Qt::CaseInsensitive) == 0
            || item.name.compare(QLatin1String("Truyền File"), Qt::CaseInsensitive) == 0) {
            item.name = L("My Documents", "My Documents");
        }
        item.isOnline = false;
        if (item.isMuted) m_mutedIds.insert(item.id);
        if (item.isGroup) m_groupIds.insert(item.id);
        if (item.isGroup && item.senderPrefix.isEmpty() && !item.lastMessage.isEmpty()) {
            const auto latest = latestByConv.constFind(item.id);
            if (latest != latestByConv.cend()) {
                const auto& last = *latest;
                item.senderPrefix = previewPrefixFor(last, true);
                if (!last.isMine && last.messageType != QLatin1String("system") && !last.senderId.isEmpty()) {
                    m_lastGroupSender.insert(item.id, {last.senderId, item.lastTs});
                    if (item.senderPrefix.isEmpty() && !m_users.contains(last.senderId)) {
                        m_pendingUserLookups.insert(last.senderId);
                        if (m_userLookupTimer) m_userLookupTimer->start();
                    }
                }
                if (!item.senderPrefix.isEmpty()) m_offlineStore->saveConversation(item);
            }
        }
        m_conversationModel->upsertConversation(item);
    }
    m_offlineStore->endBatch();
    if (m_labelManager && !m_labelManager->loaded()) {
        const QString cachedLabels = m_offlineStore->metaValue(QStringLiteral("labels_cache"));
        if (!cachedLabels.isEmpty()) {
            const QJsonDocument doc = QJsonDocument::fromJson(cachedLabels.toUtf8());
            if (doc.isObject()) m_labelManager->applyCached(doc.object());
        }
    }
    rebuildContacts();
    purgeExpiredMessages();
    return !convs.isEmpty();
}

void ZaloClient::migrateCachedParses() {
    if (!m_offlineStore) return;
    const QString version = QString::number(kCacheParseVersion);
    if (m_offlineStore->metaValue(QStringLiteral("parse_version")) == version) return;
    const QString migrationName = QStringLiteral("cachedParseMigration");
    if (findChild<QTimer*>(migrationName)) return;
    const QString owner = m_offlineStore->ownerUid();
    const Offline::ZaloOfflineStore::StoredReparseFn parse =
        [this](const QJsonObject& raw, bool isGroup, Models::MessageItem* out) {
            const QString msgType = raw.value("msgType").toString();
            const QJsonValue content = raw.value("content");
            const bool webchatNotice = msgType == QLatin1String("webchat")
                && (content.isObject() || (content.isString() && (content.toString().trimmed().startsWith(QLatin1Char('{'))
                                                                  || isFriendSystemNoticeText(content.toString()))));
            if (!isReparsedOnLoad(msgType) && !webchatNotice && !raw.contains("quote")
                && !raw.contains("mentions")) return false;
            QString thread, preview;
            *out = toMessageItem(raw, isGroup, &thread, &preview);
            return out->messageType != QLatin1String("poll_update");
        };
    struct Cursor {
        qint64 afterRowId{0};
        QSet<QString> touched;
    };
    auto cursor = std::make_shared<Cursor>();
    QTimer* timer = new QTimer(this);
    timer->setObjectName(migrationName);
    timer->setSingleShot(true);
    connect(timer, &QTimer::timeout, this, [this, timer, owner, parse, cursor, version]() {
        if (!m_offlineStore || m_offlineStore->ownerUid() != owner) {
            timer->deleteLater();
            return;
        }
        if (m_offlineStore->reparseStoredChunk(parse, cursor->afterRowId, Offline::ZaloOfflineStore::kReparseChunkRows, cursor->touched,
                                               archivedUrl())) {
            timer->start();
            return;
        }
        timer->deleteLater();
        m_conversationModel->beginBatch();
        m_offlineStore->beginBatch();
        const auto batch = qScopeGuard([this]() {
            m_offlineStore->endBatch();
            m_conversationModel->endBatch();
        });
        for (const QString& convId : std::as_const(cursor->touched)) {
            const auto latest = m_offlineStore->loadMessages(convId, nullptr, 1, 0);
            if (!latest.isEmpty()) {
                const QString prefix = previewPrefixFor(latest.first(), isGroupThread(convId));
                m_conversationModel->updateLastMessage(convId, latest.first().text, latest.first().timeStr, prefix, true);
                m_offlineStore->saveConversation(m_conversationModel->conversation(convId));
            }
        }
        m_offlineStore->setMetaValue(QStringLiteral("parse_version"), version);
    });
    timer->start(0);
}

void ZaloClient::purgeExpiredMessages() {
    if (!m_offlineStore) return;
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    QSet<QString> touched;
    for (const auto& [convId, msgId] : m_offlineStore->purgeExpired(now)) {
        m_messageModel->removeMessage(convId, msgId);
        m_rawMessages.remove(msgId);
        if (m_mediaArchive) m_mediaArchive->removeForMessage(convId, msgId);
        touched.insert(convId);
    }
    revalidateReplyTarget();
    if (touched.contains(m_currentConvId)) refreshUnreadReactions();
    for (const QString& convId : std::as_const(touched)) {
        const auto latest = m_offlineStore->loadMessages(convId, nullptr, 1, 0);
        const QString prefix = latest.isEmpty() ? QString() : previewPrefixFor(latest.first(), isGroupThread(convId));
        m_conversationModel->updateLastMessage(convId, latest.isEmpty() ? QString() : latest.first().text,
                                               latest.isEmpty() ? QString() : latest.first().timeStr, prefix, true);
        m_offlineStore->saveConversation(m_conversationModel->conversation(convId));
    }
    scheduleExpiry();
}

void ZaloClient::scheduleExpiry() {
    if (!m_offlineStore) return;
    if (!m_expiryTimer) {
        m_expiryTimer = new QTimer(this);
        m_expiryTimer->setSingleShot(true);
        connect(m_expiryTimer, &QTimer::timeout, this, &ZaloClient::purgeExpiredMessages);
    }
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    const qint64 next = m_offlineStore->nextExpiry(now);
    if (next <= 0) {
        m_expiryTimer->stop();
        return;
    }
    m_expiryTimer->start(int(qBound<qint64>(1000, next - now + 500, 6LL * 60 * 60 * 1000)));
}

QJsonArray ZaloClient::withoutServerCopies(const QJsonArray& messages, bool isGroup, int* dropped) {
    if (!m_offlineStore) return messages;
    QHash<QString, QString> serverIds;
    QJsonArray out;
    QHash<QString, QStringList> pendingByThread;
    for (const QJsonValue& v : messages) {
        const QJsonObject msg = v.toObject();
        if (!Sync::MobileHistorySync::isPhoneLocalId(msg.value("msgId").toString())) continue;
        const QString from = idOf(msg.value("uidFrom"));
        const bool mine = from == QLatin1String("0") || from == m_myUid;
        const QString thread = (isGroup || mine) ? idOf(msg.value("idTo")) : from;
        pendingByThread[thread].append(msg.value("cliMsgId").toVariant().toString());
    }
    QHash<QString, Offline::ZaloOfflineStore::ServerCopyMap> copiesByThread;
    for (auto it = pendingByThread.cbegin(); it != pendingByThread.cend(); ++it)
        copiesByThread.insert(it.key(), m_offlineStore->serverCopiesFor(it.key(), it.value()));
    for (const QJsonValue& v : messages) {
        QJsonObject msg = v.toObject();
        const QString id = msg.value("msgId").toString();
        if (Sync::MobileHistorySync::isPhoneLocalId(id)) {
            const QString from = idOf(msg.value("uidFrom"));
            const bool mine = from == QLatin1String("0") || from == m_myUid;
            const QString thread = (isGroup || mine) ? idOf(msg.value("idTo")) : from;
            const QString cli = msg.value("cliMsgId").toVariant().toString();
            QString serverId;
            for (const auto& cand : copiesByThread.value(thread).value(cli)) {
                if (mine ? cand.mine : (!cand.mine && cand.senderId == from)) {
                    serverId = cand.id;
                    break;
                }
            }
            if (!serverId.isEmpty()) {
                serverIds.insert(id, serverId);
                if (dropped) ++*dropped;
                continue;
            }
        }
        if (jsonStringIs(msg.value("msgType"), QLatin1StringView("chat.undo"))) {
            QJsonObject content = msg.value("content").toObject();
            const QString serverId = serverIds.value(content.value("globalMsgId").toString());
            if (!serverId.isEmpty()) {
                content["globalMsgId"] = serverId;
                msg["content"] = content;
                msg["msgId"] = QStringLiteral("undo:%1").arg(serverId);
                out.append(msg);
                continue;
            }
        }
        out.append(v);
    }
    return out;
}

int ZaloClient::applyCorrectedSenders(const QHash<QString, QString>& senders) {
    if (senders.isEmpty() || !m_offlineStore) return 0;
    const int changed = m_offlineStore->correctMessageSenders(senders);
    for (auto it = senders.cbegin(); it != senders.cend(); ++it) {
        const QString thread = m_messageThread.value(it.key());
        if (thread.isEmpty()) continue;
        const Models::MessageItem shown = m_messageModel->message(thread, it.key());
        if (shown.id.isEmpty() || shown.isMine || shown.senderId == it.value()) continue;
        m_messageModel->setSender(thread, it.key(), it.value());
        auto raw = m_rawMessages.find(it.key());
        if (raw != m_rawMessages.end()) raw->insert(QStringLiteral("uidFrom"), it.value());
    }
    return changed;
}

void ZaloClient::refreshPhoneImportedThreads() {
    const QSet<QString> threads = std::exchange(m_phoneImportedResident, {});
    for (const QString& thread : threads) {
        m_cacheMerged.remove(thread);
        if (thread != m_currentConvId) continue;
        mergeCachedThread(thread);
        m_messageModel->loadConversation(thread);
    }
}

void ZaloClient::mergeCachedThread(const QString& convId) {
    if (!m_offlineStore || convId.isEmpty() || m_cacheMerged.contains(convId)) return;
    if (m_offlineStore->ownerUid().isEmpty() || m_offlineStore->ownerUid() != (m_myUid.isEmpty() ? m_cachedUid : m_myUid)) {
        return;
    }
    m_cacheMerged.insert(convId);
    QHash<QString, QJsonObject> raws;
    const auto cached = m_offlineStore->loadMessages(convId, &raws, kCachePageRows);
    if (cached.isEmpty()) {
        m_cacheFloor.remove(convId);
    } else {
        m_cacheFloor.insert(convId, cached.first().ts);
    }
    mergeCacheRows(convId, cached, raws);
}

bool ZaloClient::loadOlderFromCache(const QString& convId) {
    if (!cacheUsable() || !m_cacheMerged.contains(convId)) return false;
    qint64 floor = qMax(m_cacheFloor.value(convId), m_messageModel->oldestTimestamp(convId));
    if (floor <= 0) return false;
    const int before = m_messageModel->threadSize(convId);
    while (true) {
        QHash<QString, QJsonObject> raws;
        const auto rows = m_offlineStore->loadMessages(convId, &raws, kCachePageRows + 1, floor);
        if (rows.isEmpty()) break;
        const qint64 next = rows.first().ts;
        mergeCacheRows(convId, rows, raws);
        const bool stuck = next >= floor || rows.size() <= kCachePageRows;
        floor = qMin(floor, next);
        if (stuck || m_messageModel->threadSize(convId) > before) break;
    }
    m_cacheFloor.insert(convId, floor);
    return m_messageModel->threadSize(convId) > before;
}

QJsonObject ZaloClient::rawMessage(const QString& msgId) const {
    if (msgId.isEmpty()) return {};
    const auto it = m_rawMessages.constFind(msgId);
    if (it != m_rawMessages.constEnd()) return it.value();
    if (!m_messageThread.contains(msgId) || !cacheUsable()) return {};
    return m_offlineStore->rawMessage(msgId);
}

void ZaloClient::mergeCacheRows(const QString& convId, QVector<Models::MessageItem> rows,
                                const QHash<QString, QJsonObject>& raws) {
    for (const auto& row : rows) m_messageThread.insert(row.id, convId);
    if (rows.isEmpty()) return;
    const bool isGroup = isGroupThread(convId);
    for (Models::MessageItem& row : rows) {
        const QJsonObject raw = raws.value(row.id);
        if (!raw.isEmpty() && !row.isRecalled) {
            const QJsonArray seenUids = raw.value(QLatin1String("seenUids")).toArray();
            QSet<QString> have(row.seenUids.cbegin(), row.seenUids.cend());
            for (const QJsonValue& v : seenUids) {
                const QString u = idOf(v);
                if (!u.isEmpty() && u != QLatin1String("0") && !have.contains(u)) {
                    have.insert(u);
                    row.seenUids.append(u);
                }
            }
            const QString type = raw.value("msgType").toString();
            if (raw.contains("mentions") || raw.contains("quote") || raw.contains("textProperties")
                || raw.contains("propertyExt") || isReparsedOnLoad(type)) {
                QString thread, preview;
                Models::MessageItem rebuilt = toMessageItem(raw, isGroup, &thread, &preview);
                if (rebuilt.messageType == QLatin1String("poll_update")) continue;
                rebuilt.id = row.id;
                rebuilt.status = row.status;
                rebuilt.reaction = row.reaction;
                Offline::ZaloOfflineStore::keepArchivedAttachment(row, &rebuilt, archivedUrl());
                QSet<QString> have(rebuilt.seenUids.cbegin(), rebuilt.seenUids.cend());
                for (const QString& u : row.seenUids) {
                    if (!have.contains(u)) {
                        have.insert(u);
                        rebuilt.seenUids.append(u);
                    }
                }
                row = rebuilt;
            }
        }
        if (!row.seenUids.isEmpty() && row.isMine && row.status.isEmpty()) row.status = QStringLiteral("seen");
    }
    m_messageModel->mergeMessages(convId, rows);
    if (m_offlineStore) m_offlineStore->beginBatch();
    const auto reactionBatch = qScopeGuard([this]() {
        if (m_offlineStore) m_offlineStore->endBatch();
    });
    for (const auto& item : rows) {
        if (hasReactions(item.id)) refreshReactionSummary(convId, item.id);
        if (item.messageType == "sticker" && !item.extra.contains("sticker")) {
            const qint64 stickerId = raws.value(item.id).value("content").toObject().value("id").toVariant().toLongLong();
            if (stickerId > 0) resolveSticker(convId, item.id, stickerId);
        } else if (item.messageType == "bankcard" && item.extra.value("accountNumber").toString().isEmpty()) {
            const QString dataUrl = item.extra.value("dataUrl").toString();
            if (!dataUrl.isEmpty()) resolveZInstantBankCard(convId, item.id, dataUrl);
        }
    }
}

bool ZaloClient::storeOnlyIngest(bool resident, bool cacheUsable, bool phoneImport) {
    return cacheUsable && (!resident || phoneImport);
}

bool ZaloClient::cacheUsable() const {
    if (!m_offlineStore) return false;
    const QString owner = m_offlineStore->ownerUid();
    return !owner.isEmpty() && owner == (m_myUid.isEmpty() ? m_cachedUid : m_myUid);
}

bool ZaloClient::isThreadResident(const QString& convId) const {
    return convId == m_currentConvId || m_cacheMerged.contains(convId) || m_messageModel->threadSize(convId) > 0;
}

void ZaloClient::touchResidentThread(const QString& convId) {
    if (convId.isEmpty()) return;
    m_residentThreads.removeAll(convId);
    m_residentThreads.append(convId);
}

void ZaloClient::evictColdThreads(int maxResident) {
    if (!cacheUsable()) return;
    constexpr int kResidentMessageBudget = 400;
    constexpr int kInactiveThreadWindow = 100;
    constexpr int kMinResidentThreads = 1;
    for (const QString& t : m_residentThreads) {
        if (t != m_currentConvId && !m_messageModel->hasLocalEcho(t)) {
            m_messageModel->trimThreadWindow(t, kInactiveThreadWindow);
        }
    }
    int residentMessages = 0;
    const QStringList& residentThreads = m_residentThreads;
    for (const QString& t : residentThreads) residentMessages += m_messageModel->threadSize(t);
    if (m_residentThreads.size() <= maxResident && residentMessages <= kResidentMessageBudget) return;
    QSet<QString> evicted;
    const auto stillOver = [&]() {
        const int remaining = m_residentThreads.size() - int(evicted.size());
        return remaining > maxResident || (residentMessages > kResidentMessageBudget && remaining > kMinResidentThreads);
    };
    for (int i = 0; i < m_residentThreads.size() && stillOver(); ++i) {
        const QString t = m_residentThreads.at(i);
        if (t == m_currentConvId || m_messageModel->hasLocalEcho(t)) continue;
        evicted.insert(t);
        residentMessages -= m_messageModel->threadSize(t);
    }
    if (evicted.isEmpty()) return;
    for (auto it = m_messageThread.begin(); it != m_messageThread.end();) {
        if (evicted.contains(it.value())) {
            m_rawMessages.remove(it.key());
            m_reactions.remove(it.key());
            m_seenSent.remove(it.key());
            it = m_messageThread.erase(it);
        } else {
            ++it;
        }
    }
    for (const QString& t : evicted) {
        m_messageModel->clearThread(t);
        m_serverSharedMedia.remove(t);
        m_cacheMerged.remove(t);
        m_residentThreads.removeAll(t);
    }
    releaseFreedMemory();
}

void ZaloClient::requestMemoryTrim() {
    if (m_memoryTrimTimer) m_memoryTrimTimer->start();
}

void ZaloClient::trimMemoryForBackground() {
    if (cacheUsable()) {
        m_rawMessages.clear();
        m_rawMessages.squeeze();
        evictColdThreads(m_currentConvId.isEmpty() ? 0 : 1);
    }
    m_groupMembersCache.clear();
    m_serverSharedMedia.clear();
    m_bankCardFetching.clear();
    if (m_conversationModel) m_conversationModel->trimMemory();
    if (m_storage) {
        m_storage->cleanAvatarMemory();
        Platform::StorageManager::cleanTemporaryFiles();
    }
    m_typingUser.clear();
    m_typingUntil.clear();
    if (m_seenSent.size() > 5000) {
        m_seenSent.clear();
        m_seenSent.squeeze();
    }
    releaseFreedMemory();
}

void ZaloClient::setWindowVisible(bool visible) {
    if (m_windowVisible == visible) return;
    m_windowVisible = visible;
    if (!m_presenceTimer) return;
    if (visible && m_isLoggedIn) {
        if (!m_currentConvId.isEmpty()) sendSeenForCurrent();
        scheduleReadPointSync(1000);
        refreshPresence();
        if (!m_presenceTimer->isActive()) m_presenceTimer->start();
    } else {
        m_presenceTimer->stop();
    }
}

#ifdef ZALOS_PLATFORM_ANDROID
// The Qt window stays "visible" while the activity is backgrounded; the
// Android activity state decides whether the user can actually see messages
// (and therefore whether they count as read / get Seen receipts).
bool ZaloClient::windowEffectivelyVisible() const {
    return m_windowVisible && !Platform::Android::appBackgrounded();
}
#endif

void ZaloClient::rememberMessageId(const QString& msgId) {
    constexpr int kMaxRecentIds = 5000;
    if (msgId.isEmpty() || m_recentIds.contains(msgId)) return;
    m_recentIds.insert(msgId);
    m_recentIdOrder.append(msgId);
    while (m_recentIdOrder.size() > kMaxRecentIds) m_recentIds.remove(m_recentIdOrder.takeFirst());
}

namespace {

void returnFreedHeap() {
#ifdef __GLIBC__
    malloc_trim(0);
#endif
}

}

void ZaloClient::releaseFreedMemory() {
    if (!m_trimTimer) {
        m_trimTimer = new QTimer(this);
        m_trimTimer->setSingleShot(true);
        m_trimTimer->setInterval(2000);
        connect(m_trimTimer, &QTimer::timeout, this, [this]() {
            if (!m_windowVisible) returnFreedHeap();
        });
    }
    m_trimTimer->start();
}

void ZaloClient::startIdleMemoryTrim() {
    if (m_idleTrimTimer) return;
    m_idleTrimTimer = new QTimer(this);
    m_idleTrimTimer->setInterval(5 * 60 * 1000);
    connect(m_idleTrimTimer, &QTimer::timeout, this, [this]() {
        if (!m_windowVisible) returnFreedHeap();
    });
    m_idleTrimTimer->start();
}

void ZaloClient::persistMessage(const QString& convId, const QString& msgId) {
    if (!m_offlineStore || convId.isEmpty() || msgId.isEmpty()) return;
    const Models::MessageItem item = m_messageModel->message(convId, msgId);
    if (item.id.isEmpty()) return;
    m_offlineStore->saveMessage(convId, item, m_rawMessages.value(msgId), isGroupThread(convId));
    if (m_mediaArchive) m_mediaArchive->enqueueMessage(convId, item);
}

void ZaloClient::persistProfile(const QString& id, bool isGroup) {
    if (!m_offlineStore || id.isEmpty() || m_myUid.isEmpty()) return;
    const Profile p = isGroup ? m_groups.value(id) : m_users.value(id);
    m_offlineStore->saveProfile({id, p.name, p.avatar, isGroup, p.memberCount, !isGroup && m_friendIds.contains(id),
                                 !isGroup && m_officialIds.contains(id)});
}

}
