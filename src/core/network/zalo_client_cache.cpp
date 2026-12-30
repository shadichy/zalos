#include "../db/sqlite_db.h"
#include "base/image_failures.h"
#include "base/epoch_time.h"
#include "network/label_manager.h"
#include "media/voice_playback.h"
#include "gif_library.h"
#include "message_translator.h"
#include "pin_board.h"
#include "poll_board.h"
#include "business_tools.h"
#include "file_transfers.h"
#include "base/url_policy.h"
#include "offline/data_transfer.h"
#include "offline/media_archive.h"
#include "platform/avatar_image_provider.h"
#include "platform/icon_image_provider.h"
#include "platform/qr_image_provider.h"
#include "platform/storage_manager.h"
#include "views/bank_views.h"
#include "views/social_views.h"
#include "sync/mobile_history_sync.h"
#include "zalo_client_internal.h"
#include "composer_suggestions.h"
#include "message_parser.h"
#include "bank_accounts.h"
#include "bank_cards.h"
#include "conversation_actions.h"
#include "presence.h"
#include "reaction_board.h"
#include "bank_catalog.h"
#include "read_state.h"
#include "shared_media.h"
#include "sticker_store.h"
#include "base/app_settings.h"
#include "core/base/memory_tuning.h"
#include "base/json_view.h"
#include "guarded_network_access_manager.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QPointer>
#include <QPixmapCache>
#include <QThreadPool>
#include <QTimer>

#ifdef ZALOS_PLATFORM_ANDROID
#include "platform/android/android_bridge.h"
#endif

#include <functional>
#include <limits>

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

namespace {
bool mentionsSelfOrAll(const QJsonObject& raw, const QString& myUid) {
    for (const QJsonValue& v : raw.value(QLatin1String("mentions")).toArray()) {
        const QString uid = idOf(v.toObject().value(QLatin1String("uid")));
        if (!uid.isEmpty() && (uid == myUid || uid == QLatin1String("-1"))) return true;
    }
    return false;
}
}

bool ZaloClient::hydrateConversations() {
    const auto convs = m_offlineStore->loadConversations();
    QStringList needPrefix;
    for (const auto& c : convs)
        if (c.isGroup && c.senderPrefix.isEmpty() && !c.lastMessage.isEmpty()) needPrefix.append(c.id);
    const auto latestByConv = m_offlineStore->loadLatestMessages(needPrefix);
    const QString myUid = m_myUid;
    const QSet<QString> mentioned = m_offlineStore->conversationsWithUnreadMatching(
        [&myUid](const QJsonObject& raw) { return mentionsSelfOrAll(raw, myUid); });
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
        item.hasUnreadMention = item.unreadCount > 0 && mentioned.contains(item.id);
        if (item.isMuted) m_conversationActions->rememberMuted(item.id);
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

namespace {
bool rawHasRtfContent(const QJsonObject& raw) {
    const QJsonValue content = raw.value(QLatin1String("content"));
    if (content.isObject()) {
        const QJsonObject obj = content.toObject();
        return obj.value(QLatin1String("action")).toString().compare(QLatin1String("rtf"), Qt::CaseInsensitive) == 0
            || obj.contains(QLatin1String("styles"))
            || obj.contains(QLatin1String("textProperties"));
    }
    if (content.isString()) {
        const QString s = content.toString().trimmed();
        if (s.startsWith(QLatin1Char('{'))) {
            return s.contains(QLatin1String("\"rtf\""), Qt::CaseInsensitive)
                || s.contains(QLatin1String("\"styles\""));
        }
    }
    return false;
}
}

void ZaloClient::migrateCachedParses() {
    if (!m_offlineStore) return;
    const QString version = QString::number(kMessageParseVersion);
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
            if (!isReparsedOnLoad(msgType) && !webchatNotice && !rawHasRtfContent(raw) && !raw.contains("quote")
                && !raw.contains("mentions") && !raw.contains("textProperties")
                && !raw.contains("propertyExt") && !raw.contains("params")) return false;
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
        const qint64 before = cursor->afterRowId;
        if (m_offlineStore->reparseStoredChunk(parse, cursor->afterRowId, Offline::ZaloOfflineStore::kReparseChunkRows, cursor->touched,
                                               archivedUrl())) {
            timer->start(cursor->afterRowId == before ? 1000 : 0);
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
    if (!touched.isEmpty()) m_reactionBoard->refreshUnread();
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
        mergeCachedThreadAsync(thread);
        m_messageModel->loadConversation(thread);
    }
}

bool ZaloClient::claimCacheMerge(const QString& convId) {
    if (!m_offlineStore || convId.isEmpty() || m_cacheMerged.contains(convId)) return false;
    if (m_offlineStore->ownerUid().isEmpty() || m_offlineStore->ownerUid() != (m_myUid.isEmpty() ? m_cachedUid : m_myUid)) {
        return false;
    }
    m_cacheMerged.insert(convId);
    return true;
}

void ZaloClient::applyCachedFirstPage(const QString& convId, QVector<Models::MessageItem> rows,
                                      const QHash<QString, QJsonObject>& raws) {
    if (rows.isEmpty()) {
        m_cacheFloor.remove(convId);
    } else {
        m_cacheFloor.insert(convId, rows.first().ts);
    }
    mergeCacheRows(convId, std::move(rows), raws);
}

void ZaloClient::mergeCachedThreadAsync(const QString& convId, std::function<void()> done) {
    if (m_cacheMergeWaiters.contains(convId)) {
        if (done) m_cacheMergeWaiters[convId].append(std::move(done));
        return;
    }
    if (!claimCacheMerge(convId)) {
        if (done) done();
        return;
    }
    const QString dbPath = m_offlineStore->databasePath();
    if (dbPath.isEmpty()) {
        QHash<QString, QJsonObject> raws;
        QVector<Models::MessageItem> cached = m_offlineStore->loadMessages(convId, &raws, kCachePageRows);
        applyCachedFirstPage(convId, std::move(cached), raws);
        if (done) done();
        return;
    }
    const quint64 gen = m_logoutGen;
    const quint64 seq = ++m_cachePagingSeq;
    m_cachePagingInFlight.insert(convId, {gen, seq});
    QVector<std::function<void()>> waiters;
    if (done) waiters.append(std::move(done));
    m_cacheMergeWaiters.insert(convId, std::move(waiters));
    const bool ownsLoading = convId == m_currentConvId && !m_loadingHistory;
    if (ownsLoading) {
        m_loadingHistory = true;
        emit historyLoadingChanged();
    }
    QPointer<ZaloClient> guard(this);
    QThreadPool::globalInstance()->start([guard, this, dbPath, convId, gen, seq, ownsLoading]() {
        const Zalos::Core::ThreadHeapRelease heapRelease;
        auto page = Offline::ZaloOfflineStore::readPageAt(dbPath, convId, 0, kCachePageRows);
        QObject* app = QCoreApplication::instance();
        if (!app) return;
        QMetaObject::invokeMethod(
            app,
            [guard, this, convId, gen, seq, ownsLoading, page = std::move(page)]() mutable {
                if (!guard) return;
                const auto it = m_cachePagingInFlight.constFind(convId);
                const bool latest = it != m_cachePagingInFlight.cend() && it->logoutGen == gen && it->seq == seq;
                if (latest) m_cachePagingInFlight.remove(convId);
                if (latest && gen == m_logoutGen && cacheUsable() && m_cacheMerged.contains(convId)) {
                    applyCachedFirstPage(convId, std::move(page.rows), page.raws);
                }
                if (ownsLoading && gen == m_logoutGen && convId == m_currentConvId && m_loadingHistory) {
                    m_loadingHistory = false;
                    emit historyLoadingChanged();
                }
                if (gen != m_logoutGen) return;
                const QVector<std::function<void()>> waiters = m_cacheMergeWaiters.take(convId);
                for (const auto& waiter : waiters) waiter();
            },
            Qt::QueuedConnection);
    });
}

bool ZaloClient::loadOlderFromCache(const QString& convId) {
    if (!cacheUsable() || !m_cacheMerged.contains(convId)) return false;
    const qint64 floor = qMax(m_cacheFloor.value(convId), m_messageModel->oldestTimestamp(convId));
    if (floor <= 0) return false;
    const QString dbPath = m_offlineStore->databasePath();
    if (dbPath.isEmpty()) return false;
    const auto existing = m_cachePagingInFlight.constFind(convId);
    if (existing != m_cachePagingInFlight.cend() && existing->logoutGen == m_logoutGen) {
        return true;
    }
    const quint64 gen = m_logoutGen;
    const quint64 seq = ++m_cachePagingSeq;
    m_cachePagingInFlight.insert(convId, {gen, seq});
    if (convId == m_currentConvId && !m_loadingHistory) {
        m_loadingHistory = true;
        emit historyLoadingChanged();
    }
    QPointer<ZaloClient> guard(this);
    QThreadPool::globalInstance()->start([guard, this, dbPath, convId, floor, gen, seq]() {
        const Zalos::Core::ThreadHeapRelease heapRelease;
        auto page = Offline::ZaloOfflineStore::readPageAt(dbPath, convId, floor, kCachePageRows + 1);
        QObject* app = QCoreApplication::instance();
        if (!app) return;
        QMetaObject::invokeMethod(
            app,
            [guard, this, convId, floor, gen, seq, page = std::move(page)]() mutable {
                if (!guard) return;
                const auto it = m_cachePagingInFlight.constFind(convId);
                if (it != m_cachePagingInFlight.cend() && it->logoutGen == gen && it->seq == seq) {
                    m_cachePagingInFlight.remove(convId);
                }
                if (gen != m_logoutGen || !cacheUsable() || !m_cacheMerged.contains(convId)) {
                    if (convId == m_currentConvId && m_loadingHistory) {
                        m_loadingHistory = false;
                        emit historyLoadingChanged();
                    }
                    return;
                }
                const int before = m_messageModel->threadSize(convId);
                bool needMore = false;
                if (page.ok && !page.rows.isEmpty()) {
                    const qint64 next = page.rows.first().ts;
                    const bool stuck = next >= floor || page.rows.size() <= kCachePageRows;
                    const qint64 nextFloor = qMin(floor, next);
                    mergeCacheRows(convId, std::move(page.rows), page.raws);
                    m_cacheFloor.insert(convId, nextFloor);
                    needMore = !stuck && m_messageModel->threadSize(convId) == before;
                } else {
                    m_cacheFloor.insert(convId, floor);
                }
                if (needMore && loadOlderFromCache(convId)) return;
                if (convId == m_currentConvId && m_loadingHistory) {
                    m_loadingHistory = false;
                    emit historyLoadingChanged();
                }
            },
            Qt::QueuedConnection);
    });
    return true;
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
    if (m_offlineStore) m_offlineStore->beginBatch();
    const auto backfillBatch = qScopeGuard([this]() {
        if (m_offlineStore) m_offlineStore->endBatch();
    });
    for (Models::MessageItem& row : rows) {
        const QJsonObject raw = raws.value(row.id);
        if (!raw.isEmpty() && !row.isRecalled) {
            mergeSeenUids(&row.seenUids, raw.value(QLatin1String("seenUids")).toArray());
            const QString type = raw.value("msgType").toString();
            if (raw.contains("mentions") || raw.contains("quote") || raw.contains("textProperties")
                || raw.contains("propertyExt") || raw.contains("params") || rawHasRtfContent(raw) || isReparsedOnLoad(type)) {
                QString thread, preview;
                Models::MessageItem rebuilt = toMessageItem(raw, isGroup, &thread, &preview);
                if (rebuilt.messageType == QLatin1String("poll_update")) continue;
                rebuilt.id = row.id;
                rebuilt.status = row.status;
                rebuilt.reaction = row.reaction;
                Offline::ZaloOfflineStore::keepArchivedAttachment(row, &rebuilt, archivedUrl());
                mergeSeenUids(&rebuilt.seenUids, row.seenUids);
                row = std::move(rebuilt);
            }
        }
        if (!row.seenUids.isEmpty() && row.isMine && row.status.isEmpty()) row.status = QStringLiteral("seen");
        if (row.messageType == QLatin1String("bankcard")) m_bankCards->restoreHolder(convId, &row, raws.value(row.id));
    }
    m_messageModel->mergeMessages(convId, rows);
    if (m_offlineStore) m_offlineStore->beginBatch();
    const auto reactionBatch = qScopeGuard([this]() {
        if (m_offlineStore) m_offlineStore->endBatch();
    });
    QStringList ids;
    ids.reserve(rows.size());
    for (const auto& item : rows) {
        ids.append(item.id);
        resolveDeferredContent(convId, item, raws.value(item.id));
    }
    m_reactionBoard->refreshSummaries(convId, ids);
}

void ZaloClient::resolveDeferredContent(const QString& convId, const Models::MessageItem& item, const QJsonObject& raw) {
    if (item.messageType == QLatin1String("sticker") && !item.extra.contains(QStringLiteral("sticker"))) {
        const qint64 stickerId = raw.value(QLatin1String("content")).toObject().value(QLatin1String("id")).toVariant().toLongLong();
        if (stickerId > 0) resolveSticker(convId, item.id, stickerId);
    } else if (item.messageType == QLatin1String("bankcard")) {
        m_bankCards->resolve(convId, item);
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
            m_reactionBoard->forget(it.key());
            it = m_messageThread.erase(it);
        } else {
            ++it;
        }
    }
    for (const QString& t : evicted) {
        m_messageModel->clearThread(t);
        m_sharedMedia->forget(t);
        if (m_pinBoard) m_pinBoard->forget(t);
        m_cacheMerged.remove(t);
        m_cacheFloor.remove(t);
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
    dropInactiveRosters(m_compositeLookupInFlight || !m_compositeLookups.isEmpty());
    m_suggestions->trimMemory();
    m_sharedMedia->clear();
    m_bankCards->trimMemory();
    if (m_social) m_social->shrinkPools();
    if (m_bankAccounts && m_bankAccounts->list()) m_bankAccounts->list()->shrinkPools();
    if (m_business) m_business->shrinkPools();
    if (m_files) m_files->dropUnusedStates();
    if (m_pinBoard) m_pinBoard->trimMemory();
    if (m_polls) m_polls->trimMemory(m_currentConvId);
    if (m_translator) m_translator->trimMemory();
    if (m_gifs) m_gifs->trimMemory();
    if (m_reactionBoard) m_reactionBoard->prune();
    if (m_voicePlayback) m_voicePlayback->trimMemory();
    if (m_conversationModel) m_conversationModel->trimMemory();
    if (m_messageModel) m_messageModel->clearRichTextCache();
    if (m_stickerStore) m_stickerStore->releaseInfo();
    if (m_offlineStore) m_offlineStore->shrinkMemory();
    if (m_mediaArchive) m_mediaArchive->shrinkMemory();
    Platform::IconImageProvider::clearCaches();
    Platform::QrImageProvider::clearRegistry();
    ImageFailures::clear();
    QPixmapCache::clear();
    if (m_storage) {
        m_storage->cleanAvatarMemory();
        Platform::StorageManager::cleanTemporaryFiles();
    }
    m_presence->trimMemory();
    m_preloadPendingIds.clear();
    m_messageThread.squeeze();
    releaseFreedMemory();
}

void ZaloClient::trimIdleCaches() {
    if (cacheUsable()) {
        m_rawMessages.clear();
        m_rawMessages.squeeze();
        evictColdThreads(m_currentConvId.isEmpty() ? 0 : 1);
    }
    m_groupMembersCache.clear();
    dropInactiveRosters(true);
    if (m_files) m_files->dropUnusedStates();
    if (m_conversationModel) m_conversationModel->trimMemory();
    if (m_messageModel) m_messageModel->clearRichTextCache();
    if (m_stickerStore) m_stickerStore->releaseInfo();
    if (m_mediaArchive) m_mediaArchive->shrinkMemory();
    releaseFreedMemory();
}

void ZaloClient::dropInactiveRosters(bool keepPictureless) {
    for (auto it = m_groupRosters.begin(); it != m_groupRosters.end(); ++it) {
        if (it.key() == m_currentConvId || (keepPictureless && m_groups.value(it.key()).avatar.isEmpty())) continue;
        it->members = QStringList();
        if (!m_groupLookupInFlight.contains(it.key())) m_wantedRosters.remove(it.key());
    }
}

void ZaloClient::setWindowVisible(bool visible) {
    if (m_windowVisible == visible) return;
    m_windowVisible = visible;
    if (visible) endTrayLossWatch();
    if (visible && m_isLoggedIn) {
        m_readState->scheduleSync(1000);
        m_presence->resume();
        if (m_profileRefreshTimer) {
            const qint64 now = QDateTime::currentMSecsSinceEpoch();
            if (m_lastProfileRefreshMs > 0 && now - m_lastProfileRefreshMs >= m_profileRefreshTimer->interval()) {
                m_lastProfileRefreshMs = now;
                loadAccountData(true);
                loadAliases();
                m_readState->scheduleSync();
            }
            if (!m_profileRefreshTimer->isActive()) m_profileRefreshTimer->start();
        }
    } else {
        m_presence->pause();
        if (m_profileRefreshTimer) {
            if (m_lastProfileRefreshMs == 0) m_lastProfileRefreshMs = QDateTime::currentMSecsSinceEpoch();
            m_profileRefreshTimer->stop();
        }
    }
    m_presence->updateOwnStatus();
}

#ifdef ZALOS_PLATFORM_ANDROID
bool ZaloClient::windowEffectivelyVisible() const {
    return m_windowViewing && !Platform::Android::appBackgrounded();
}
#endif

void ZaloClient::setWindowViewing(bool viewing) {
    if (m_windowViewing == viewing) return;
    m_windowViewing = viewing;
    m_presence->updateOwnStatus();
    if (viewing) restoreLastChat();
    if (!viewing || !m_isLoggedIn || m_currentConvId.isEmpty()) return;
    if (m_readState->isMarkedUnread(m_currentConvId)) return;
    if (m_conversationModel->conversation(m_currentConvId).unreadCount > 0) m_conversationActions->markThreadsRead({m_currentConvId});
    else sendSeenForCurrent();
    emit conversationStatusChanged();
}

void ZaloClient::rememberMessageId(const QString& msgId) {
    if (msgId.isEmpty() || m_recentIds.contains(msgId)) return;
    m_recentIds.insert(msgId);
}

namespace {

void returnFreedHeap() {
    Zalos::Core::trimProcessHeap();
}

}

void ZaloClient::releaseFreedMemory() {
    if (!m_trimTimer) {
        m_trimTimer = new QTimer(this);
        m_trimTimer->setSingleShot(true);
        m_trimTimer->setInterval(2000);
        connect(m_trimTimer, &QTimer::timeout, this, []() {
            returnFreedHeap();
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
