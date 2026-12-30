#include "base/epoch_time.h"
#include "call/call_bridge.h"
#include "crypto/db_cross.h"
#include "models/message_splitter.h"
#include "models/rich_composer.h"
#include "network/hidden_chats.h"
#include "network/message_scheduler.h"
#include "network/zalo_api_client.h"
#include "offline/media_archive.h"
#include "platform/app_lock.h"
#include "platform/desktop_notifications.h"
#include "platform/sound_engine.h"
#include <QGuiApplication>
#include "zalo_client_internal.h"
#ifdef ZALOS_PLATFORM_ANDROID
#include "platform/android/android_bridge.h"
#endif
#include "link_opener.h"
#include "bank_directory.h"
#include "incoming_batch.h"
#include "message_parser.h"
#include "message_removal.h"
#include "sticker_store.h"
#include "bank_cards.h"
#include "conversation_actions.h"
#include "presence.h"
#include "poll_board.h"
#include "read_state.h"
#include "held_notices.h"
#include "reaction_board.h"
#include "app_preferences.h"
#include "bank_catalog.h"
#include "base/app_settings.h"
#include "base/json_view.h"
#include "../models/encrypted_payload.h"
#include "guarded_network_access_manager.h"
#include "base/text_fold.h"

#include <QCoreApplication>
#include <QPointer>
#include <QScopeGuard>
#include <QSet>

#include <functional>

namespace Zalos::Core::Network {

using namespace Detail;

class ClientMessageContext final : public MessageContext {
public:
    explicit ClientMessageContext(const ZaloClient& client)
        : MessageContext(client.m_myUid, client.m_appLanguage == QLatin1String("en")), c(client) {}

    QString displayName(const QString& uid) const override { return c.displayNameOf(uid); }
    QString alias(const QString& uid) const override { return c.m_aliases.value(uid); }
    std::optional<QString> knownName(const QString& uid) const override {
        const auto user = c.m_users.constFind(uid);
        return user == c.m_users.cend() ? std::nullopt : std::optional<QString>(user->name);
    }
    QString avatar(const QString& uid) const override { return c.m_users.value(uid).avatar; }
    QString senderName(const Models::MessageItem& item) const override { return c.resolvedSenderName(item); }
    Models::MessageItem storedMessage(const QString& threadId, const QString& msgId) const override {
        return c.m_messageModel->message(threadId, msgId);
    }
    QVariantMap stickerInfo(const QString& id) const override { return c.m_stickerStore->info(id); }
    QVariantMap pollView(qint64 pollId) const override {
        return c.m_polls->contains(pollId) ? c.m_polls->view(pollId) : QVariantMap();
    }
    QVariantList banks() const override { return c.m_bankDirectory->banks(); }

private:
    const ZaloClient& c;
};

Models::MessageItem ZaloClient::toMessageItem(const QJsonObject& msg, bool isGroup, QString* threadId, QString* preview) const {
    return MessageParser(ClientMessageContext(*this), msg, isGroup).run(threadId, preview);
}

namespace Detail {

int leadingSpaces(const QString& text) {
    int lead = 0;
    while (lead < text.size() && text.at(lead).isSpace()) ++lead;
    return lead;
}

QJsonArray composerMentions(const QVariantList& mentionList, int lead, qsizetype length) {
    QJsonArray mentions;
    for (const QVariant& v : mentionList) {
        const QVariantMap m = v.toMap();
        const QString uid = m.value("uid").toString();
        const int pos = m.value("pos").toInt() - lead;
        const int len = m.value("len").toInt();
        if (uid.isEmpty() || pos < 0 || len <= 0 || pos + len > length) continue;
        mentions.append(QJsonObject{{"uid", uid}, {"pos", pos}, {"len", len}});
    }
    return mentions;
}

QJsonArray composerStyles(const QVariantList& styleList, int lead, qsizetype length) {
    QJsonArray styles;
    for (const QVariant& v : styleList) {
        const QVariantMap m = v.toMap();
        const QString st = m.value("st").toString();
        int start = m.value("start").toInt() - lead;
        int end = start + m.value("len").toInt();
        start = qMax(0, start);
        end = qMin(end, int(length));
        if (!Models::RichComposer::isKnownStyle(st) || end <= start) continue;
        styles.append(QJsonObject{{"start", start}, {"len", end - start}, {"st", st}});
    }
    return styles;
}

}


void ZaloClient::handleIncomingMessages(const QJsonArray& messages, bool isGroup, bool isOld, bool replayed) {
    if (isOld) setSyncing(false);
    if (!isOld) m_readState->deferSync();
    m_conversationModel->beginBatch();
    const auto modelBatch = qScopeGuard([model = m_conversationModel]() { model->endBatch(); });
    if (m_offlineStore) m_offlineStore->beginBatch();
    if (m_mediaArchive) m_mediaArchive->beginBatch();
    IncomingRecalls recalls = recallsIn(messages, isGroup, m_myUid,
                                        {L("Tin nhắn đã bị xóa", "Message deleted"), L("Tin nhắn đã được thu hồi", "Message recalled")});
    IncomingBatch batch{.isGroup = isGroup, .isOld = isOld, .replayed = replayed, .recalls = std::move(recalls.byTarget)};
    batch.noticeSourcesDirty = !batch.recalls.isEmpty();

    for (qsizetype i = 0; i < messages.size(); ++i) {
        const QJsonObject msg = messages.at(i).toObject();
        if (jsonStringIs(msg.value("msgType"), QLatin1StringView("chat.delete"))) {
            const QJsonValue content = msg.value("content");
            handleRemoteDeletes(content.isArray() ? content.toArray() : QJsonArray{content}, idOf(msg.value("uidFrom")), isGroup);
            ++m_ingestDrops[QStringLiteral("remote_delete")];
        } else if (recalls.carriers.at(i)) {
            ++m_ingestDrops[QStringLiteral("undo_target")];
        } else {
            ingestMessage(batch, msg);
        }
    }

    announceIncoming(batch);
    saveColdThreads(batch);
    for (auto it = batch.resident.cbegin(); it != batch.resident.cend(); ++it) mergeResidentThread(batch, it.key(), it.value());
    applyRecalls(batch);
    if (m_mediaArchive) m_mediaArchive->endBatch();
    if (m_offlineStore) m_offlineStore->endBatch();

    settleOwnReplies(batch.ownNewest);
    m_reactionBoard->syncUnread();
    if (batch.noticeSourcesDirty) emit notificationSourcesChanged();
    scheduleExpiry();
    if (!batch.resident.isEmpty()) evictColdThreads();
    trimMessageCaches();
    sendDeliveredReceipts(batch.receipts, isGroup);
    if (m_windowViewing && batch.resident.contains(m_currentConvId)) {
        sendSeenForCurrent();
        emit conversationStatusChanged();
    }
}

void ZaloClient::ingestMessage(IncomingBatch& batch, const QJsonObject& msg) {
    QString threadId;
    QString preview;
    Models::MessageItem item = toMessageItem(msg, batch.isGroup, &threadId, &preview);
    if (threadId.isEmpty() || item.id.isEmpty()) {
        ++m_ingestDrops[QStringLiteral("no_thread_or_id")];
        return;
    }
    if (!m_phoneImporting && item.ts >= kMinPlausibleEpochMs) item.tsOrigin = Models::TsOrigin::Server;
    if (const QString reason = refuseIncoming(batch, threadId, &item, &preview); !reason.isEmpty()) {
        ++m_ingestDrops[reason];
        return;
    }
    if (item.messageType == QLatin1String("poll")) attachPoll(batch, threadId, &item);

    const bool replayOfPreloaded = !batch.isOld && m_preloadPendingIds.remove(item.id) > 0 && m_readState->pointOf(threadId) == 0;
    const bool alreadySeen = !replayOfPreloaded && (m_messageThread.contains(item.id) || m_recentIds.contains(item.id));
    const bool fresh = !batch.isOld && !item.isMine && !alreadySeen;
    rememberMessageId(item.id);
    if (storeOnlyIngest(isThreadResident(threadId), cacheUsable(), m_phoneImporting)) {
        batch.cold[threadId].append(qMakePair(item, msg));
    } else {
        batch.resident[threadId].append(item);
        batch.raws.insert(item.id, msg);
        if (!cacheUsable()) m_rawMessages.insert(item.id, msg);
        m_messageThread.insert(item.id, threadId);
        resolveDeferredContent(threadId, item, msg);
    }
    const bool alreadyAlerted = batch.isGroup && noteReminderCard(threadId, item);
    if (!batch.isOld && !item.isMine) m_presence->stopTyping(threadId);
    ensureConversation(threadId, batch.isGroup);
    if (!item.isMine && !item.senderId.isEmpty() && !m_users.contains(item.senderId)) {
        m_pendingUserLookups.insert(item.senderId);
        m_userLookupTimer->start();
    }

    if (fresh) batch.receipts.append(msg);
    if (!batch.isOld && item.isMine && !item.isRecalled) {
        if (const qulonglong ownId = numericMessageId(item.id); ownId > 0) {
            batch.ownNewest[threadId] = qMax(batch.ownNewest.value(threadId), ownId);
        }
    }
    const bool quiet = isQuietMessageType(msg.value("msgType").toString()) || item.extra.contains(QStringLiteral("pollEvent"));
    const qulonglong numericId = numericMessageId(item.id);
    const bool alreadyRead = numericId > 0 && numericId <= m_readState->pointOf(threadId);
    recordIncoming(batch, threadId, item, preview, fresh, quiet, alreadyRead);
    if (!item.isMine && item.messageType == QLatin1String("call")) batch.noticeSourcesDirty = true;
    if (!fresh || quiet || alreadyRead || alreadyAlerted) return;
#ifdef ZALOS_PLATFORM_ANDROID
    const bool viewing = threadId == m_currentConvId && windowEffectivelyVisible();
#else
    const bool viewing = threadId == m_currentConvId && m_windowViewing;
#endif
    const bool silenced = m_hiddenChats->contains(threadId) || m_conversationActions->isThreadMuted(threadId);
    if (batch.replayed && !viewing && !silenced) {
        if (!item.isRecalled) m_heldNotices->hold({threadId, batch.isGroup, item, preview});
        return;
    }
    if (!batch.replayed) m_heldNotices->forgetThread(threadId);
    queueNotice(batch, threadId, item, preview);
}

QString ZaloClient::refuseIncoming(IncomingBatch& batch, const QString& threadId, Models::MessageItem* item, QString* preview) {
    if (batch.isGroup && isGroupChatDeleted(threadId)) return QStringLiteral("deleted_group");
    if (cacheUsable() && m_offlineStore) {
        if (!batch.tombstones.contains(threadId)) batch.tombstones.insert(threadId, m_offlineStore->tombstonesForConversation(threadId));
        const auto known = batch.tombstones.value(threadId);
        const auto tomb = known.constFind(item->id);
        if (tomb != known.constEnd() && tomb->actor == item->senderId && !tomb->kind.isEmpty()) {
            if (tomb->kind == QLatin1String("remove")) return QStringLiteral("tombstone");
            applyRecalled(item, tomb->text, tomb->kind);
            *preview = tomb->text;
        }
    }
    if (const auto recall = batch.recalls.constFind(item->id); recall != batch.recalls.cend()) {
        const QString sender = actorOf(item->senderId, m_myUid);
        if (!sender.isEmpty() && recall->actor == sender) {
            applyRecalled(item, recall->placeholder, recall->kind);
            *preview = recall->placeholder;
            batch.recalls.erase(recall);
        }
    }
    const qint64 expireOn = item->extra.value(QStringLiteral("expireOn")).toLongLong();
    if (expireOn <= 0 || expireOn > QDateTime::currentMSecsSinceEpoch()) return {};
    if (m_offlineStore) m_offlineStore->deleteMessage(item->id);
    if (m_mediaArchive) m_mediaArchive->removeForMessage(threadId, item->id, item->cliMsgId);
    batch.noticeSourcesDirty = true;
    return QStringLiteral("expired_ttl");
}

void ZaloClient::attachPoll(const IncomingBatch& batch, const QString& threadId, Models::MessageItem* item) {
    const qint64 pollId = item->pollData.value(QStringLiteral("poll_id")).toLongLong();
    if (pollId <= 0) return;
    m_polls->setGroup(pollId, threadId);
    if (m_polls->contains(pollId)) item->pollData = m_polls->view(pollId);
    if (item->extra.contains(QStringLiteral("pollEvent")) && !batch.isOld) m_polls->refresh(pollId, true);
}

void ZaloClient::recordIncoming(const IncomingBatch& batch, const QString& threadId, const Models::MessageItem& item,
                                const QString& preview, bool fresh, bool quiet, bool alreadyRead) {
    const QString prefix = previewPrefixFor(item, batch.isGroup);
    if (item.isMine && item.tsOrigin == Models::TsOrigin::Server && m_conversationModel->lastTsOf(threadId) > item.ts) {
        m_conversationModel->replaceLastTs(threadId, m_messageModel->provisionalTsOf(threadId, item.id, item.cliMsgId), item.ts);
    }
    if (batch.isGroup && item.ts >= m_conversationModel->lastTsOf(threadId)) {
        if (!item.isMine && item.messageType != QLatin1String("system") && !item.senderId.isEmpty()) {
            m_lastGroupSender.insert(threadId, {item.senderId, item.ts});
        } else {
            m_lastGroupSender.remove(threadId);
        }
    }
    const qulonglong numericId = numericMessageId(item.id);
#ifdef ZALOS_PLATFORM_ANDROID
    const bool viewing = threadId == m_currentConvId && windowEffectivelyVisible();
#else
    const bool viewing = threadId == m_currentConvId && m_windowViewing;
#endif
    const bool unread = fresh && !quiet && !viewing && !alreadyRead;
    if (fresh && viewing && numericId > 0) m_readState->advancePoint(threadId, item.id);
    m_conversationModel->recordMessage(threadId, preview, prefix, item.ts, unread, unread && mentionsUser(item, m_myUid));
}

void ZaloClient::queueNotice(IncomingBatch& batch, const QString& threadId, const Models::MessageItem& item, const QString& preview) {
    if (m_hiddenChats->contains(threadId)) {
        if (threadId != m_currentConvId && !m_conversationActions->isThreadMuted(threadId)) m_hiddenChats->markUnread(item.ts);
        return;
    }
    if (m_conversationActions->isThreadMuted(threadId)) return;
    const auto* app = qobject_cast<QGuiApplication*>(QCoreApplication::instance());
    const bool ringing = m_calls && (m_calls->phase() == QLatin1String("incoming") || m_calls->phase() == QLatin1String("outgoing"));
#ifdef ZALOS_PLATFORM_ANDROID
    // The Qt window stays "focused" while the activity is backgrounded; use the
    // real activity state, and notify for another conversation even in the
    // foreground — the user is reading a different chat.
    const bool focused = !Platform::Android::appBackgrounded() && threadId == m_currentConvId;
#else
    const bool focused = app && app->focusWindow();
#endif
    const NoticePlan plan = noticePlan({m_settings->notifyWhileOpen(), m_settings->notifySound(), m_settings->notifyNewMessage()},
                                       {threadId == m_currentConvId, focused, ringing});
    if (plan.sound) batch.playSound = true;
    if (plan.popup) {
        batch.notices.insert(threadId, noticeFor(item, m_groups.value(threadId).name, batch.isGroup, resolvedSenderName(item), preview));
    }
}

void ZaloClient::announceIncoming(const IncomingBatch& batch) {
    if (batch.playSound) m_sound->play("notification", m_settings->selectedNotiSound());
    for (auto it = batch.notices.cbegin(); it != batch.notices.cend(); ++it) {
        showMessageNotification(it.key(), it->title, it->body);
        m_notifiedMsgIds.insert(it.key(), it->msgId);
        while (m_notifiedMsgIds.size() > 500) m_notifiedMsgIds.removeOldest();
    }
}

bool ZaloClient::heldStillUnread(const HeldNotice& held) const {
    if (!m_conversationModel->contains(held.threadId)) return false;
    const qint64 expireOn = held.item.extra.value(QStringLiteral("expireOn")).toLongLong();
    if (expireOn > 0 && expireOn <= QDateTime::currentMSecsSinceEpoch()) return false;
    const qulonglong id = numericMessageId(held.item.id);
    if (id == 0) return true;
    return id > m_readState->pointOf(held.threadId) && id > numericMessageId(m_notifiedMsgIds.value(held.threadId));
}

bool ZaloClient::announceHeld(const QVector<HeldNotice>& notices, bool soundAllowed) {
    IncomingBatch due{.isGroup = false, .isOld = false};
    for (const HeldNotice& held : notices) {
        IncomingBatch single{.isGroup = held.isGroup, .isOld = false};
        queueNotice(single, held.threadId, held.item, held.preview);
        due.notices.insert(single.notices);
        due.playSound = due.playSound || (soundAllowed && single.playSound);
    }
    announceIncoming(due);
    return due.playSound;
}

void ZaloClient::saveColdThreads(const IncomingBatch& batch) {
    for (auto it = batch.cold.cbegin(); it != batch.cold.cend(); ++it) {
        if (m_phoneImporting && isThreadResident(it.key())) m_phoneImportedResident.insert(it.key());
        for (const auto& [item, raw] : it.value()) {
            m_offlineStore->saveMessage(it.key(), item, raw, batch.isGroup);
            if (m_mediaArchive) m_mediaArchive->enqueueMessage(it.key(), item);
        }
        m_offlineStore->saveConversation(m_conversationModel->conversation(it.key()));
    }
}

void ZaloClient::mergeResidentThread(const IncomingBatch& batch, const QString& threadId, const QVector<Models::MessageItem>& items) {
    mergeCachedThreadAsync(threadId);
    touchResidentThread(threadId);
    m_messageModel->mergeMessages(threadId, items);
    QStringList ids;
    ids.reserve(items.size());
    for (const Models::MessageItem& item : items) {
        Models::MessageItem saved = item;
        QJsonObject raw = batch.raws.value(item.id);
        if (item.messageType == QLatin1String("bankcard")) m_bankCards->keepMerged(threadId, &saved, &raw);
        else if (item.messageType == QLatin1String("text")) keepMergedStyles(threadId, &saved, &raw);
        if (m_offlineStore) m_offlineStore->saveMessage(threadId, saved, raw, batch.isGroup);
        if (m_mediaArchive) m_mediaArchive->enqueueMessage(threadId, saved);
        ids.append(item.id);
    }
    m_reactionBoard->refreshSummaries(threadId, ids);
    if (m_offlineStore) m_offlineStore->saveConversation(m_conversationModel->conversation(threadId));
}

void ZaloClient::keepMergedStyles(const QString& threadId, Models::MessageItem* item, QJsonObject* raw) {
    if (!item->extra.value(QStringLiteral("styles")).toList().isEmpty()) return;
    const Models::MessageItem existing = m_messageModel->message(threadId, item->id);
    if (existing.id.isEmpty()) return;
    const QVariantList styles = existing.extra.value(QStringLiteral("styles")).toList();
    if (styles.isEmpty()) return;
    raw->insert(QStringLiteral("textProperties"), QJsonObject{{QStringLiteral("styles"), QJsonArray::fromVariantList(styles)},
                                                              {QStringLiteral("ver"), 0}});
    m_rawMessages.insert(item->id, *raw);
    *item = existing;
}

void ZaloClient::applyRecalls(const IncomingBatch& batch) {
    QHash<QString, QString> shownSenders;
    QStringList unknown;
    for (auto it = batch.recalls.cbegin(); it != batch.recalls.cend(); ++it) {
        const Models::MessageItem target = m_messageModel->message(it->thread, it.key());
        if (!target.id.isEmpty()) shownSenders.insert(it.key(), target.senderId);
        if (target.senderId.isEmpty()) unknown.append(it.key());
    }
    QHash<QString, QString> savedSenders;
    if (m_offlineStore && !unknown.isEmpty()) savedSenders = m_offlineStore->savedMessageSenders(unknown);

    for (auto it = batch.recalls.cbegin(); it != batch.recalls.cend(); ++it) {
        const QString& msgId = it.key();
        const Recall& recall = it.value();
        const auto record = [&]() { m_offlineStore->recordRecall(recall.thread, msgId, recall.kind, recall.actor, recall.placeholder, recall.ts); };
        if (!shownSenders.contains(msgId) && !savedSenders.contains(msgId)) {
            if (m_offlineStore && cacheUsable()) record();
            continue;
        }
        const QString shown = shownSenders.value(msgId);
        const QString sender = actorOf(shown.isEmpty() ? savedSenders.value(msgId) : shown, m_myUid);
        if (sender.isEmpty() || sender != recall.actor) continue;
        m_messageModel->markRecalled(recall.thread, msgId, recall.placeholder, recall.kind);
        forgetRecalledContent(msgId);
        m_heldNotices->forget(recall.thread, msgId);
        if (m_notifiedMsgIds.value(recall.thread) == msgId) {
            m_notifiedMsgIds.remove(recall.thread);
            m_notifications->close(QStringLiteral("thread:") + recall.thread);
        }
        if (isThreadResident(recall.thread) && m_messageModel->contains(recall.thread, msgId)) persistMessage(recall.thread, msgId);
        if (m_offlineStore && cacheUsable()) record();
        else if (m_offlineStore) m_offlineStore->markRecalled(recall.thread, msgId, recall.placeholder);
        m_reactionBoard->dropUnread(msgId);
        if (m_mediaArchive) m_mediaArchive->removeForMessage(recall.thread, msgId);
    }
}

void ZaloClient::settleOwnReplies(const QHash<QString, qulonglong>& newest) {
    QStringList ids;
    for (auto it = newest.cbegin(); it != newest.cend(); ++it) {
        if (m_readState->advancePoint(it.key(), QString::number(it.value()))) ids.append(it.key());
    }
    incomingUnreadAsync(ids, [this](QHash<QString, int> counts) {
        for (auto it = counts.cbegin(); it != counts.cend(); ++it) {
            if (!m_conversationModel->contains(it.key())) continue;
            const int unread = qMax(0, it.value());
            m_conversationModel->setUnreadCount(it.key(), unread);
            if (unread == 0 && m_notifications) m_notifications->close(QStringLiteral("thread:") + it.key());
            if (m_offlineStore) m_offlineStore->saveConversation(m_conversationModel->conversation(it.key()));
        }
    });
}

void ZaloClient::resetHistoryLoading() {
    if (!m_loadingHistory) return;
    m_loadingHistory = false;
    emit historyLoadingChanged();
}

void ZaloClient::openWelcomeScreen() {
    resetHistoryLoading();
    m_currentConvId.clear();
    m_currentConvName.clear();
    m_currentConvAvatar.clear();
    m_messageModel->loadConversation(QString());
    collectCurrentMentions(QString(), 0);
    emit currentConversationChanged();
    emit pinnedMessageChanged();
}

void ZaloClient::rememberLastChat(const QString& id) {
    if (id.isEmpty()) return;
    m_lastChatRestorePending = false;
    if (id == myCloudId() || id == m_lastChatId) return;
    m_lastChatId = id;
    if (m_offlineStore && !m_hiddenChats->contains(id)) {
        m_offlineStore->setMetaValue(QLatin1String(kLastChatMetaKey), id);
    }
}

void ZaloClient::restoreLastChat() {
    if (!m_lastChatRestorePending || !m_windowViewing || (m_appLock && m_appLock->locked())) return;
    if ((!m_isLoggedIn && !m_isOfflineMode) || !m_offlineStore || m_conversationModel->rowCount() == 0) return;
    m_lastChatRestorePending = false;
    if (!m_settings->openLastChat() || !m_currentConvId.isEmpty() || m_links->hasPendingDeepLink()) return;
    const QString id = m_offlineStore->metaValue(QLatin1String(kLastChatMetaKey));
    if (id.isEmpty() || m_hiddenChats->contains(id) || !m_conversationModel->contains(id)) return;
    selectConversation(id, QString(), QString());
}

void ZaloClient::selectConversation(const QString& id, const QString& name, const QString& avatar) {
    if (id != m_currentConvId) resetHistoryLoading();
    m_currentConvId = id;
    m_conversationModel->setCurrentConversationId(id);
    rememberLastChat(id);
    const Models::ConversationItem existing = m_conversationModel->conversation(id);
    const Profile known = isGroupThread(id) ? m_groups.value(id) : m_users.value(id);
    m_currentConvName = !name.isEmpty() ? name : (!existing.name.isEmpty() ? existing.name : known.name);
    m_currentConvAvatar = !avatar.isEmpty() ? avatar : (!existing.avatarUrl.isEmpty() ? existing.avatarUrl : known.avatar);
    touchResidentThread(id);
    evictColdThreads();
    const auto roster = m_groupRosters.constFind(id);
    if (roster != m_groupRosters.cend() && roster->members.isEmpty()) requestGroupRoster(id);
    m_reactionBoard->prune();
    trimMessageCaches();
    m_messageModel->loadConversation(id);
    m_messageModel->setUnreadMarker(id, m_conversationModel->conversation(id).unreadCount);
    const quint64 selection = ++m_selectionSeq;
    const quint64 gen = m_logoutGen;
    QPointer<ZaloClient> guard(this);
    mergeCachedThreadAsync(id, [guard, this, id, selection, gen]() {
        if (!guard || guard->m_selectionSeq != selection || gen != guard->m_logoutGen) return;
        guard->finishSelectConversation(id);
    });
}

void ZaloClient::finishSelectConversation(const QString& id) {
    collectCurrentMentions(id, m_conversationModel->conversation(id).hasUnreadMention
                                   ? m_conversationModel->conversation(id).unreadCount : 0);
    qulonglong newestRead = 0;
    const auto& thread = m_messageModel->threadOf(id);
    for (auto it = thread.crbegin(); it != thread.crend(); ++it) {
        bool ok = false;
        const qulonglong mid = it->id.toULongLong(&ok);
        if (ok && mid > 0) {
            newestRead = mid;
            break;
        }
    }
    if (newestRead > 0) m_readState->advancePoint(id, QString::number(newestRead));
    m_conversationModel->clearUnread(id);
    if (m_offlineStore) m_offlineStore->saveConversation(m_conversationModel->conversation(id));
    m_notifications->close(QStringLiteral("thread:") + id);
    if (m_readState->isMarkedUnread(id)) m_readState->toggleMark(id);
    m_presence->forgetLastOnline();
    emit currentConversationChanged();
    emit conversationStatusChanged();
    emit pinnedMessageChanged();
    emit composerStateChanged();

    if (m_isLoggedIn && !id.isEmpty()) {
        sendSeenForCurrent();
        refreshStrangerRank(id);
        if (!currentConversationIsGroup() && id != myCloudId()) m_presence->fetchLastOnline();
    }

    fetchInitialConversationHistory(id);
}

void ZaloClient::fetchInitialConversationHistory(const QString& id, bool requestOld) {
    if (id.isEmpty() || !m_isLoggedIn || m_historyLoaded.contains(id)) return;
    const bool isGroup = isGroupThread(id) || m_conversationModel->conversation(id).isGroup;
    const bool isMyCloud = (id == myCloudId());
    if (isGroup || isMyCloud) {
        m_historyLoaded.insert(id);
        m_loadingHistory = true;
        emit historyLoadingChanged();
        fetchCloudHistoryPage(id, isGroup, isMyCloud, QString(), false, true, true);
    } else {
        if (!m_isConnected) {
            if (m_messageModel->threadSize(id) < 20) loadOlderFromCache(id);
            return;
        }
        m_historyLoaded.insert(id);
        if (m_messageModel->threadSize(id) < 20) loadOlderMessages();
        if (requestOld) m_apiClient->session()->requestOldMessages(false);
    }
}

void ZaloClient::fetchCloudHistoryPage(const QString& convId, bool isGroup, bool isMyCloud, const QString& cursor,
                                       bool useOld, bool initialOpen, bool allowOldFollowup) {
    ZaloSession* session = m_apiClient->session();
    const quint64 gen = m_logoutGen;
    QPointer<ZaloClient> guard(this);
    session->fetchCloudHistory(convId, isMyCloud, cursor, 50,
        [guard, this, convId, isGroup, isMyCloud, session, cursor, useOld, initialOpen, allowOldFollowup, gen](
            bool ok, const QJsonValue& data, const QString&, int errorCode) {
            if (!guard || gen != guard->m_logoutGen) return;
            const auto finishLoading = [this, &convId]() {
                if (convId != m_currentConvId) return;
                m_loadingHistory = false;
                emit historyLoadingChanged();
            };
            if (!ok) {
                if (errorCode == -69) {
                    m_historyExhausted.insert(convId);
                    finishLoading();
                    return;
                }
                finishLoading();
                if (initialOpen) {
                    m_historyLoaded.remove(convId);
                    return;
                }
                m_cloudPageState[convId].cloudFailed = true;
                if (convId != m_currentConvId || loadOlderFromCache(convId)) return;
                if (session->isRealtimeConnected()) {
                    session->requestOldMessages(isGroup, m_messageModel->oldestMessageId(convId));
                }
                return;
            }

            QJsonArray msgs;
            const QJsonObject obj = unwrapCloudHistoryPayload(data, &msgs);
            const bool hasMorePresent = obj.contains("hasMore");
            const bool hasMore = obj.value("hasMore").toVariant().toInt() != 0;
            const bool isFiltered = obj.value("isFiltered").toVariant().toInt() != 0;
            const bool isOldPresent = obj.contains("isOld");
            const bool isOld = isOldPresent ? (obj.value("isOld").toVariant().toInt() != 0) : useOld;
            const QString nextCursor = idOf(obj.value("lastMsgId"));
            if (hasMorePresent || isOldPresent || !nextCursor.isEmpty()) {
                CloudPageState& st = m_cloudPageState[convId];
                st.initialized = true;
                st.useOld = isOld;
                if (!nextCursor.isEmpty() && nextCursor != QLatin1String("0")) st.lastMsgId = nextCursor;
            }
            const int before = m_messageModel->threadSize(convId);
            handleIncomingMessages(msgs, isGroup, true);
            const int after = m_messageModel->threadSize(convId);

            const bool exhaustedByMore = hasMorePresent && !hasMore && (!initialOpen || !msgs.isEmpty() || !isOld);
            const bool emptyStop = !initialOpen && msgs.isEmpty()
                && (isFiltered || !hasMorePresent || nextCursor.isEmpty() || nextCursor == cursor);
            const bool stalledStop = !initialOpen && !hasMorePresent && after == before;
            if (exhaustedByMore || emptyStop || stalledStop) {
                m_historyExhausted.insert(convId);
            }

            const CloudPageState stAfter = m_cloudPageState.value(convId);
            const bool needInitialOld = initialOpen && msgs.size() < 20 && (stAfter.useOld || msgs.size() <= 1);
            const bool needScrollOld = !initialOpen && !useOld && stAfter.useOld && hasMore && after == before;
            if (allowOldFollowup && !m_historyExhausted.contains(convId) && (needInitialOld || needScrollOld)) {
                const QString nextOldCursor = (!stAfter.lastMsgId.isEmpty() && stAfter.lastMsgId != QLatin1String("0"))
                    ? stAfter.lastMsgId
                    : m_messageModel->oldestMessageId(convId);
                fetchCloudHistoryPage(convId, isGroup, isMyCloud, nextOldCursor, true, false, false);
                return;
            }

            finishLoading();
        },
        useOld);
}

void ZaloClient::loadOlderMessages() {
    if (m_currentConvId.isEmpty() || m_loadingHistory) return;
    const QString convId = m_currentConvId;
    const bool isGroup = currentConversationIsGroup();
    const bool isMyCloud = convId == myCloudId();
    const CloudPageState st = m_cloudPageState.value(convId);
    if (!m_isLoggedIn || (!isGroup && !isMyCloud) || st.initialized || st.cloudFailed) {
        if (loadOlderFromCache(convId)) return;
    }
    if (!m_isLoggedIn) return;
    ZaloSession* session = m_apiClient->session();
    if ((!isGroup && !isMyCloud) || st.cloudFailed) {
        if (session->isRealtimeConnected()) session->requestOldMessages(isGroup, m_messageModel->oldestMessageId(convId));
        return;
    }
    if (m_historyExhausted.contains(convId)) return;
    const QString cursor = (!st.lastMsgId.isEmpty() && st.lastMsgId != QLatin1String("0"))
        ? st.lastMsgId
        : m_messageModel->oldestMessageId(convId);
    const bool useOld = st.initialized ? st.useOld : true;
    m_loadingHistory = true;
    emit historyLoadingChanged();
    fetchCloudHistoryPage(convId, isGroup, isMyCloud, cursor, useOld, false, !useOld);
}

void ZaloClient::sendMessage(const QString& text) {
    sendMessageWithMentions(text, {});
}

void ZaloClient::sendMessageWithMentions(const QString& text, const QVariantList& mentionList) {
    sendToCurrentChat(text, mentionList, {});
}

bool ZaloClient::sendComposedMessage(const QString& text, const QVariantList& mentionList, const QVariantList& styleList) {
    const QString convId = m_currentConvId;
    if (!sendToCurrentChat(text, mentionList, styleList)) return false;
    setDraft(convId, QString());
    return true;
}

bool ZaloClient::sendToCurrentChat(const QString& text, const QVariantList& mentionList, const QVariantList& styleList) {
    const QString cleanText = text.trimmed();
    if (cleanText.isEmpty() || m_currentConvId.isEmpty()) return false;
    if (cleanText.size() > Models::MessageSplitter::kMaxComposerChars) {
        noticeTextTooLong();
        return false;
    }
    const int lead = leadingSpaces(text);
    const QJsonArray mentions = composerMentions(mentionList, lead, cleanText.size());
    const QJsonArray styles = composerStyles(styleList, lead, cleanText.size());
    revalidateReplyTarget();
    const QJsonObject quoted = m_replyTarget.isEmpty() ? QJsonObject()
                                                       : rawMessage(m_replyTarget.value("id").toString());
    return sendTextTo(m_currentConvId, currentConversationIsGroup(), cleanText, mentions, quoted, styles);
}

void ZaloClient::sendCaptionedPhoto(const QString& fileUrlOrPath, const QString& text, const QVariantList& mentionList) {
    if (m_currentConvId.isEmpty()) return;
    const QString caption = text.trimmed();
    sendFileToWithAlbum(m_currentConvId, currentConversationIsGroup(), fileUrlOrPath, caption, QJsonObject(),
                        composerMentions(mentionList, leadingSpaces(text), caption.size()));
    setDraft(m_currentConvId, QString());
}

bool ZaloClient::fitsPhotoCaption(const QString& text, const QVariantList& styles) const {
    const QString caption = text.trimmed();
    return composerStyles(styles, leadingSpaces(text), caption.size()).isEmpty()
           && Models::MessageSplitter::fitsOneMessage(caption, QJsonArray());
}

void ZaloClient::noticeTextTooLong() {
    emit textTooLong();
    if (m_tooLongNotice.isValid() && m_tooLongNotice.elapsed() < 1500) return;
    m_tooLongNotice.start();
    emit notice(L("Bạn đã nhập quá số kí tự cho phép.", "You've entered more characters than allowed."));
}

void ZaloClient::resendFailedText(const QString& localId, const QString& text) {
    if (localId.isEmpty() || m_currentConvId.isEmpty()) return;
    const QString convId = m_currentConvId;
    const Models::MessageItem item = m_messageModel->message(convId, localId);
    const bool known = !item.id.isEmpty();
    const QString cleanText = known ? item.text : text.trimmed();
    if (cleanText.trimmed().isEmpty()) return;
    QJsonArray mentions;
    QJsonArray styles;
    QJsonObject quoted;
    QVariantMap quoteView;
    int urgency = 0;
    if (known) {
        for (const Models::MessageMention& m : item.mentions) {
            mentions.append(QJsonObject{{"uid", m.uid}, {"pos", m.pos}, {"len", m.len}});
        }
        styles = QJsonArray::fromVariantList(item.extra.value(QStringLiteral("styles")).toList());
        urgency = item.extra.value(QStringLiteral("urgency")).toInt();
        if (!item.quoteMsgId.isEmpty()) {
            quoted = rawMessage(item.quoteMsgId);
            if (!quoted.isEmpty()) {
                quoteView = {{QStringLiteral("id"), item.quoteMsgId},
                             {QStringLiteral("senderName"), item.quoteSender},
                             {QStringLiteral("text"), item.quoteText}};
            }
        }
    }
    m_messageModel->removeMessage(convId, localId);
    sendTextTo(convId, isGroupThread(convId), cleanText, mentions, quoted, styles, quoteView, urgency);
}

Models::MessageItem ZaloClient::newLocalOutgoingItem(const QString& convId, qint64 now) {
    Models::MessageItem local;
    local.id = QStringLiteral("local-%1-%2").arg(now).arg(++m_localSeq);
    m_lastClientId = qMax(now, m_lastClientId + 1);
    local.cliMsgId = QString::number(m_lastClientId);
    local.ts = qMax(now, qMax(m_messageModel->latestTimestamp(convId), m_conversationModel->lastTsOf(convId)) + 1);
    local.tsOrigin = Models::TsOrigin::Provisional;
    local.timeStr = QDateTime::fromMSecsSinceEpoch(local.ts).toString("HH:mm");
    local.isMine = true;
    local.senderId = m_myUid;
    local.senderName = m_userName;
    local.status = QStringLiteral("sending");
    return local;
}

bool ZaloClient::sendTextTo(const QString& convId, bool isGroup, const QString& cleanText, const QJsonArray& mentions,
                            const QJsonObject& quoted, const QJsonArray& styles, const QVariantMap& quoteView,
                            int urgency) {
    if (cleanText.size() > Models::MessageSplitter::kMaxComposerChars) {
        noticeTextTooLong();
        return false;
    }
    const QVector<Models::MessagePiece> pieces =
        Models::MessageSplitter::split(cleanText, isGroup ? mentions : QJsonArray(), styles);
    if (pieces.isEmpty()) return false;
    const bool fromComposer = quoteView.isEmpty();
    const QVariantMap quoteInfo = quoted.isEmpty() ? QVariantMap() : (fromComposer ? m_replyTarget : quoteView);
    if (urgency < 0) {
        urgency = m_composerUrgency;
        if (m_composerUrgency > 0) setComposerUrgency(0);
    }
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    QVector<Models::MessageItem> locals;
    QVector<PendingText> queue;
    for (int i = 0; i < pieces.size(); ++i) {
        const Models::MessagePiece& piece = pieces.at(i);
        const bool first = i == 0;
        Models::MessageItem local = newLocalOutgoingItem(convId, now + i);
        local.text = piece.text;
        local.senderAvatar = m_userAvatar;
        if (isGroup) {
            for (const QJsonValue& v : piece.mentions) {
                const QJsonObject o = v.toObject();
                local.mentions.append({o.value("uid").toString(), o.value("pos").toInt(), o.value("len").toInt()});
            }
        }
        if (!piece.styles.isEmpty()) local.extra.insert("styles", piece.styles.toVariantList());
        if (first && urgency > 0) {
            local.extra.insert(QStringLiteral("urgency"), urgency);
            m_pendingUrgency.insert(local.cliMsgId, urgency);
        }
        if (first && !quoted.isEmpty()) {
            local.quoteMsgId = quoteInfo.value("id").toString();
            local.quoteSender = quoteInfo.value("senderName").toString();
            local.quoteText = quoteInfo.value("text").toString();
        }
        queue.append({local.id, local.cliMsgId, piece.text, isGroup ? piece.mentions : QJsonArray(), piece.styles,
                      first ? quoted : QJsonObject()});
        locals.append(std::move(local));
    }
    m_messageModel->mergeMessages(convId, locals);
    m_conversationModel->recordMessage(convId, pieces.constLast().text, L("Bạn: ", "You: "), locals.constLast().ts, false);
    if (m_offlineStore && m_conversationModel->contains(convId)) m_offlineStore->saveConversation(m_conversationModel->conversation(convId));
    if (convId == m_currentConvId) m_messageModel->clearUnreadMarker();
    if (!quoted.isEmpty() && fromComposer) clearReplyTarget();
    emit messageSent(cleanText);

    if (!m_isLoggedIn) {
        for (const PendingText& p : std::as_const(queue)) m_messageModel->setStatus(convId, p.localId, QStringLiteral("failed"));
        if (m_isOfflineMode) {
            emit notice(L("Đang ngoại tuyến nên chưa gửi được tin nhắn. Hãy gửi lại khi đã kết nối.",
                          "You're offline, so the message wasn't sent. Send it again once connected."));
        }
        return true;
    }
    sendTextChain(convId, isGroup, std::move(queue));
    return true;
}

void ZaloClient::sendTextChain(const QString& convId, bool isGroup, QVector<PendingText> queue) {
    if (queue.isEmpty()) return;
    const PendingText head = queue.takeFirst();
    if (!m_isLoggedIn) {
        m_messageModel->setStatus(convId, head.localId, QStringLiteral("failed"));
        sendTextChain(convId, isGroup, std::move(queue));
        return;
    }
    QPointer<ZaloClient> self(this);
    sendTextNow(convId, isGroup, head.text, head.mentions, head.quoted, head.localId, head.cliMsgId, head.styles,
                [self, convId, isGroup, queue]() {
                    if (self) self->sendTextChain(convId, isGroup, queue);
                });
}

void ZaloClient::sendPlainChain(const QString& convId, bool isGroup, QVector<Models::MessagePiece> parts,
                                std::function<void(bool, const QString&, int)> done, int sentParts) {
    if (parts.isEmpty()) {
        if (done) done(true, QString(), sentParts);
        return;
    }
    const Models::MessagePiece head = parts.takeFirst();
    m_lastClientId = qMax(QDateTime::currentMSecsSinceEpoch(), m_lastClientId + 1);
    QPointer<ZaloClient> self(this);
    const auto next = [self, convId, isGroup, parts, done, sentParts](bool ok, const QJsonValue&, const QString& error, int code) {
        if (!self) return;
        if (!ok) {
            if (done) done(false, self->friendlyError(error, code), sentParts);
            return;
        }
        self->sendPlainChain(convId, isGroup, parts, done, sentParts + 1);
    };
    const QString cliMsgId = QString::number(m_lastClientId);
    if (isGroup && !head.mentions.isEmpty()) {
        m_apiClient->session()->sendMention(convId, head.text, head.mentions, next, cliMsgId);
        return;
    }
    m_apiClient->session()->sendText(convId, isGroup, head.text, next, cliMsgId);
}

void ZaloClient::sendTextNow(const QString& convId, bool isGroup, const QString& text, const QJsonArray& mentions,
                             const QJsonObject& quoted, const QString& localId, const QString& cliMsgId,
                             const QJsonArray& styles, std::function<void()> next) {
    auto done = [this, convId, localId, cliMsgId, isGroup, text, mentions, styles, next](
                    bool ok, const QJsonValue& data, const QString& error, int code) {
        if (ok) {
            const QString serverId = idOf(data.toObject().value("msgId"));
            m_messageModel->setStatus(convId, localId, QStringLiteral("sent"));
            if (!serverId.isEmpty()) m_messageModel->confirmMessage(convId, localId, serverId);
            if (!serverId.isEmpty() && !styles.isEmpty() && cacheUsable() && rawMessage(serverId).isEmpty()) {
                const Models::MessageItem confirmed = m_messageModel->message(convId, serverId);
                if (!confirmed.id.isEmpty()) {
                    QJsonObject raw{
                        {QStringLiteral("msgId"), serverId},
                        {QStringLiteral("cliMsgId"), cliMsgId},
                        {QStringLiteral("uidFrom"), QStringLiteral("0")},
                        {QStringLiteral("idTo"), convId},
                        {QStringLiteral("msgType"), QStringLiteral("webchat")},
                        {QStringLiteral("content"), text},
                        {QStringLiteral("ts"), confirmed.ts},
                        {QStringLiteral("textProperties"),
                         QJsonObject{{QStringLiteral("styles"), styles}, {QStringLiteral("ver"), 0}}},
                    };
                    if (isGroup && !mentions.isEmpty()) raw.insert(QStringLiteral("mentions"), mentions);
                    m_rawMessages.insert(serverId, raw);
                    m_offlineStore->saveMessage(convId, confirmed, raw, isGroup);
                    trimMessageCaches();
                }
            }
        } else {
            m_messageModel->setStatus(convId, localId, QStringLiteral("failed"));
            if (code == 164 && isGroupThread(convId)) {
                markThreadReadOnly(convId, QStringLiteral("removed"), QDateTime::currentMSecsSinceEpoch());
            } else {
                emit notice(L("Không gửi được tin nhắn (%1): ", "Message not sent (%1): ").arg(friendlyError(error, code))
                            + leftWhole(text, 40));
            }
        }
        if (next) next();
    };
    ZaloSession* session = m_apiClient->session();
    const qint64 ttl = m_conversationActions->conversationAutoDelete(convId);
    const int urgency = m_pendingUrgency.take(cliMsgId);
    if (!quoted.isEmpty()) {
        session->sendQuote(convId, isGroup, text, quoted, done, cliMsgId, styles, mentions, ttl, urgency);
        return;
    }
    if (!mentions.isEmpty()) {
        session->sendMention(convId, text, mentions, done, cliMsgId, styles, ttl, urgency);
        return;
    }
    static const QRegularExpression urlRe(QStringLiteral(R"(https?://[^\s<>"']+)"));
    const QRegularExpressionMatch url = urlRe.match(text);
    if (!url.hasMatch() || !styles.isEmpty() || urgency > 0) {
        session->sendText(convId, isGroup, text, done, cliMsgId, styles, ttl, urgency);
        return;
    }
    QString link = url.captured(0);
    while (!link.isEmpty() && QStringLiteral(".,;:!?)]}").contains(link.back())) link.chop(1);
    QPointer<ZaloSession> guard(session);
    session->parseLink(link, [guard, convId, isGroup, text, done, cliMsgId, ttl](bool ok, const QJsonValue& data,
                                                                           const QString&, int) {
        if (!guard) return;
        const QJsonObject preview = data.toObject().value("data").toObject();
        if (!ok || preview.value("href").toString().isEmpty()) {
            guard->sendText(convId, isGroup, text, done, cliMsgId, QJsonArray(), ttl);
            return;
        }
        guard->sendLink(convId, isGroup, text, preview,
            [guard, convId, isGroup, text, done, cliMsgId, ttl](bool linkOk, const QJsonValue& linkData,
                                                                 const QString& linkErr, int linkCode) {
                if (linkOk || !guard) {
                    done(linkOk, linkData, linkErr, linkCode);
                    return;
                }
                guard->sendText(convId, isGroup, text, done, cliMsgId, QJsonArray(), ttl);
            },
            cliMsgId, ttl);
    });
}

void ZaloClient::setReplyTarget(const QString& msgId) {
    const QVariantMap msg = m_messageModel->getMessageById(msgId);
    if (msg.isEmpty() || rawMessage(msgId).isEmpty()
        || !(msg.value("actions").toInt() & Models::MessageModel::ActionReply)) {
        clearReplyTarget();
        return;
    }
    QString text = msg.value("text").toString();
    if (text.isEmpty()) {
        const QString type = msg.value("messageType").toString();
        text = type == "image" ? L("[Hình ảnh]", "[Photo]") : type == "sticker" ? L("[Sticker]", "[Sticker]")
             : type == "file" ? L("[Tệp]", "[File]") : L("[Tin nhắn]", "[Message]");
    }
    QString sender = msg.value("isMine").toBool() ? L("Bạn", "You") : msg.value("senderName").toString();
    if (sender.isEmpty()) sender = m_users.value(msg.value("senderId").toString()).name;
    if (sender.isEmpty() && !currentConversationIsGroup()) sender = m_currentConvName;
    m_replyTarget = {{"id", msgId}, {"senderName", sender}, {"text", text}};
    emit replyTargetChanged();
}

void ZaloClient::clearReplyTarget() {
    if (m_replyTarget.isEmpty()) return;
    m_replyTarget.clear();
    emit replyTargetChanged();
}

void ZaloClient::revalidateReplyTarget() {
    if (m_replyTarget.isEmpty()) return;
    const QString id = m_replyTarget.value(QStringLiteral("id")).toString();
    const QVariantMap msg = m_messageModel->getMessageById(id);
    if (msg.isEmpty() || rawMessage(id).isEmpty() || !(msg.value("actions").toInt() & Models::MessageModel::ActionReply))
        clearReplyTarget();
}

void ZaloClient::forgetRecalledContent(const QString& msgId) {
    if (auto raw = m_rawMessages.find(msgId); raw != m_rawMessages.end())
        *raw = Offline::ZaloOfflineStore::recalledRaw(*raw);
    revalidateReplyTarget();
}

QString ZaloClient::stepReplyTarget(int direction) {
    QString from = m_replyTarget.value(QStringLiteral("id")).toString();
    for (QString next = m_messageModel->replyStep(from, direction); !next.isEmpty();
         next = m_messageModel->replyStep(from, direction)) {
        setReplyTarget(next);
        if (m_replyTarget.value(QStringLiteral("id")).toString() == next) return next;
        from = next;
    }
    if (direction > 0) clearReplyTarget();
    return m_replyTarget.value(QStringLiteral("id")).toString();
}

void ZaloClient::sendAttachment(const QString& type, const QString& name, const QString& url) {
    Q_UNUSED(type);
    Q_UNUSED(name);
    if (url.isEmpty()) {
        emit notice(L("Hãy chọn một tệp để gửi.", "Choose a file to send."));
        return;
    }
    sendFile(url);
}


Offline::ZaloOfflineStore::ArchivedFn ZaloClient::archivedUrl() const {
    return [archive = QPointer<Offline::MediaArchive>(m_mediaArchive)](const QString& url) {
        return archive && !archive->localPathForUrl(url).isEmpty();
    };
}

bool ZaloClient::isReparsedOnLoad(const QString& msgType) {
    static const QSet<QString> types{
        QStringLiteral("chat.recommended"), QStringLiteral("chat.voice"), QStringLiteral("group.poll"),
        QStringLiteral("chat.link"), QStringLiteral("chat.webcontent"), QStringLiteral("chat.webcontent.v2"),
        QStringLiteral("chat.ecard"), QStringLiteral("chat.list.action"), QStringLiteral("chat.location.new"),
        QStringLiteral("chat.photo"), QStringLiteral("chat.doodle"), QStringLiteral("chat.gif"),
        QStringLiteral("chat.video.msg"), QStringLiteral("share.file"),
        QStringLiteral("chat.undo"), QStringLiteral("chat.delete.everyone")};
    return types.contains(msgType);
}

bool ZaloClient::isQuietMessageType(const QString& msgType) {
    static const QSet<QString> quiet{QStringLiteral("chat.webcontent"), QStringLiteral("chat.webcontent.v2"),
                                     QStringLiteral("chat.livelocation"), QStringLiteral("chat.video.live.msg"),
                                     QStringLiteral("chat.list.action")};
    return quiet.contains(msgType);
}

QString ZaloClient::displayNameOf(const QString& uid) const {
    if (!uid.isEmpty() && uid == myCloudId()) return L("My Documents", "My Documents");
    const QString alias = m_aliases.value(uid);
    return alias.isEmpty() ? m_users.value(uid).name : alias;
}

QString ZaloClient::seenNamesText(const QStringList& uids) const {
    constexpr int kMaxNames = 3;
    QStringList names;
    QSet<QString> seen;
    int total = 0;
    for (auto it = uids.crbegin(); it != uids.crend(); ++it) {
        const QString uid = it->trimmed();
        if (uid.isEmpty() || seen.contains(uid)) continue;
        seen.insert(uid);
        ++total;
        if (names.size() >= kMaxNames) continue;
        const QString name = displayNameOf(uid).trimmed();
        if (!name.isEmpty()) names.append(name);
    }
    if (total == 0) return {};
    const int others = total - static_cast<int>(names.size());
    if (names.isEmpty()) return others == 1 ? L("1 người", "1 person") : L("%1 người", "%1 people").arg(others);
    QString text = names.join(QStringLiteral(", "));
    if (others == 1) text += L(" và 1 người khác", " and 1 other");
    else if (others > 1) text += L(" và %1 người khác", " and %1 others").arg(others);
    return text;
}

QString ZaloClient::avatarOf(const QString& uid) const {
    if (!m_myUid.isEmpty() && uid == m_myUid) return m_userAvatar;
    return m_users.value(uid).avatar;
}

void ZaloClient::loadAliases(int page, QHash<QString, QString> collected) {
    if (!m_isLoggedIn) return;
    constexpr int kPage = 100;
    m_apiClient->session()->fetchAliasList(page, kPage, [this, page, collected, gen = m_logoutGen](bool ok, const QJsonValue& data,
                                                                               const QString&, int) mutable {
        if (!ok || gen != m_logoutGen) return;
        const QJsonArray items = data.toObject().value("items").toArray();
        for (const QJsonValue& v : items) {
            const QJsonObject o = v.toObject();
            const QString uid = idOf(o.value("userId"));
            const QString alias = o.value("alias").toString().trimmed();
            if (!uid.isEmpty() && !alias.isEmpty()) collected.insert(uid, alias);
        }
        if (items.size() >= kPage && page < 50) {
            loadAliases(page + 1, collected);
            return;
        }
        applyAliases(collected);
    });
}

void ZaloClient::applyAliases(const QHash<QString, QString>& complete) {
    QSet<QString> touched;
    for (auto it = complete.cbegin(); it != complete.cend(); ++it) {
        if (m_aliases.value(it.key()) != it.value()) touched.insert(it.key());
    }
    for (auto it = m_aliases.cbegin(); it != m_aliases.cend(); ++it) {
        if (!complete.contains(it.key())) touched.insert(it.key());
    }
    m_aliases = complete;
    if (touched.isEmpty()) return;
    m_conversationModel->beginBatch();
    for (const QString& uid : touched) applyProfileToConversation(uid);
    refreshGroupSenderPrefixes(touched);
    m_conversationModel->endBatch();
    m_messageModel->refreshSenders();
    rebuildContacts();
}

void ZaloClient::cancelScheduledMessage(const QString& id) {
    m_scheduler->cancel(id);
}

void ZaloClient::retryScheduledMessage(const QString& id) {
    m_scheduler->retry(id);
}

}
