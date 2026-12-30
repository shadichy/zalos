#include "zalo_session.h"
#include "base/json_view.h"
#include "base/url_policy.h"
#include "base/zalo_hosts.h"
#include "realtime_socket.h"
#include "zalo_crypto.h"

#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>

namespace Zalos::Core::Network {

namespace {

constexpr int kLogOutTimeoutMs = 4000;
constexpr int kActiveReportMs = 60000;
constexpr int kMinActiveReportMs = 10000;

}

void ZaloSession::fetchAccountInfo(Callback cb) {
    apiGet("profile", "/api/social/profile/me-v2", {}, cb);
}

void ZaloSession::fetchPinnedConversations(Callback cb) {
    apiGet("conversation", "/api/pinconvers/list", {{"imei", m_imei}}, cb);
}

void ZaloSession::fetchLastMessages(const QStringList& threadIds, const QSet<QString>& groupIds, Callback cb) {
    QJsonObject map;
    if (threadIds.size() <= 25) {
        for (const QString& id : threadIds) map.insert(id + (groupIds.contains(id) ? "_1" : "_0"), QStringLiteral("1"));
    }
    apiGet("conversation", "/api/preloadconvers/get-last-msgs",
           {{"threadIdLocalMsgId", compactJson(map)}, {"imei", m_imei}}, cb);
}

void ZaloSession::fetchLastSeen(const QStringList& groupIds, const QStringList& userIds, Callback cb) {
    const QJsonObject param{{"group", QJsonArray::fromStringList(groupIds)}, {"oneone", QJsonArray::fromStringList(userIds)}};
    apiGet("chat", "/api/preloadconvers/get-last-seen", {{"param", compactJson(param)}}, cb);
}

QJsonArray ZaloSession::readPointsOf(const QJsonObject& data) {
    QJsonArray points;
    auto take = [&points](const QJsonValue& v) {
        for (const QJsonValue& e : v.toArray()) points.append(e);
    };
    take(data.value("clearUnreads"));
    take(data.value("clearUnreadInfo"));
    take(data.value("statusMap").toObject().value("clearUnreads"));
    if (points.isEmpty() && data.value("data").isObject()) return readPointsOf(data.value("data").toObject());
    return points;
}

QJsonArray ZaloSession::officialMessagesOf(const QJsonObject& data) {
    QJsonArray out;
    for (const char* key : {"pageMsgs", "oaMsgs", "znsMsgs", "officialMsgs"}) {
        for (const QJsonValue& v : data.value(key).toArray()) out.append(v);
    }
    return out;
}

std::optional<ZaloSession::PresenceUpdate> ZaloSession::presenceOfAction(const QJsonObject& action) {
    if (!jsonStringIs(action.value("act_type"), QLatin1StringView("online_status"))) return std::nullopt;
    const QJsonObject d = jsonObjectOf(action.value("data"));
    PresenceUpdate out;
    out.userId = jsonIdText(d.contains("uid") ? d.value("uid") : d.value("userId")).trimmed();
    if (out.userId.isEmpty() || out.userId == QLatin1String("0")) return std::nullopt;
    const QJsonValue last = d.contains("lastOnline") ? d.value("lastOnline") : d.value("lastActionTime");
    out.lastOnline = last.isString() ? last.toString().trimmed().toLongLong() : last.toVariant().toLongLong();
    const QJsonValue flag = d.contains("online") ? d.value("online") : d.value("isOnline");
    if (flag.isBool()) out.online = flag.toBool() ? 1 : 0;
    else if (flag.isDouble()) out.online = flag.toInt() != 0 ? 1 : 0;
    return out;
}

QList<ZaloSession::MsgStatusEntry> ZaloSession::msgStatusEntriesOf(const QJsonValue& data, const QString& myUid) {
    const QJsonValue root = parseMaybeJsonString(data);
    auto idOf = [](const QJsonObject& o, std::initializer_list<const char*> keys) {
        for (const char* key : keys) {
            const QString id = jsonIdText(o.value(key)).trimmed();
            if (!id.isEmpty() && id != QLatin1String("0")) return id;
        }
        return QString();
    };
    QList<MsgStatusEntry> out;
    auto pushItem = [&out, &myUid, &idOf](const QJsonObject& item) {
        const QString seen = idOf(item, {"seen", "seenMsgId", "lastSeenMsgId", "seen_msg_id"});
        const QString delivered = idOf(item, {"deliver", "deliverMsgId", "delivered", "lastDeliverMsgId", "deliver_msg_id"});
        if (seen.isEmpty() && delivered.isEmpty()) return;
        QString uid;
        for (const char* key : {"id", "uid", "userId", "idTo", "tId"}) {
            const QString candidate = jsonIdText(item.value(key)).trimmed();
            if (!candidate.isEmpty() && candidate != QLatin1String("0") && candidate != myUid) {
                uid = candidate;
                break;
            }
        }
        if (uid.isEmpty()) return;
        out.append(MsgStatusEntry{uid, seen, delivered});
    };
    QJsonArray infos = root.isArray() ? root.toArray() : root.toObject().value("statusInfos").toArray();
    if (infos.isEmpty() && root.isObject()) infos.append(root.toObject());
    for (const QJsonValue& info : std::as_const(infos)) {
        const QJsonObject o = info.toObject();
        if (o.value("ids").isArray()) {
            for (const QJsonValue& item : o.value("ids").toArray()) pushItem(item.toObject());
        } else {
            pushItem(o);
        }
    }
    return out;
}

void ZaloSession::setUnreadMark(const QString& threadId, bool isGroup, bool unread, Callback cb) {
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    const QString mine = isGroup ? "convsGroup" : "convsUser";
    const QString other = isGroup ? "convsUser" : "convsGroup";
    QJsonObject inner;
    if (unread) {
        inner[mine] = QJsonArray{QJsonObject{{"id", threadId}, {"cliMsgId", QString::number(now)}, {"fromUid", "0"},
                                             {"ts", now}}};
        inner[other] = QJsonArray();
        inner["imei"] = m_imei;
    } else {
        inner[mine] = QJsonArray{threadId};
        inner[other] = QJsonArray();
        inner[mine + "Data"] = QJsonArray{QJsonObject{{"id", threadId}, {"ts", now}}};
        inner[other + "Data"] = QJsonArray();
    }
    apiPost("conversation", unread ? "/api/conv/addUnreadMark" : "/api/conv/removeUnreadMark",
            {{"param", compactJson(inner)}}, cb);
}

void ZaloSession::deleteConversation(const QString& threadId, bool isGroup, const QJsonObject& lastMsg, Callback cb) {
    QJsonObject params{
        {"cliMsgId", QString::number(QDateTime::currentMSecsSinceEpoch())},
        {"conver", QJsonObject{{"ownerId", lastMsg.value("uidFrom")},
                               {"cliMsgId", lastMsg.value("cliMsgId")},
                               {"globalMsgId", lastMsg.value("msgId")}}},
        {"onlyMe", 1},
        {"imei", m_imei},
    };
    params[isGroup ? "grid" : "toid"] = threadId;
    apiPost(isGroup ? "group" : "chat", isGroup ? "/api/group/deleteconver" : "/api/message/deleteconver", params, cb,
            {{"nretry", "0"}});
}

void ZaloSession::setMute(const QString& threadId, bool isGroup, qint64 seconds, Callback cb) {
    apiPost("profile", "/api/social/profile/setmute",
            {{"toid", threadId}, {"duration", seconds == 0 ? -1 : seconds}, {"action", seconds == 0 ? 3 : 1},
             {"startTime", QDateTime::currentSecsSinceEpoch()}, {"muteType", isGroup ? 2 : 1}, {"imei", m_imei}},
            cb);
}

void ZaloSession::pullMobileMessages(const QString& pcName, const QString& publicKey, qint64 fromSeqId,
                                     qint64 minSeqId, bool isRetry, Callback cb, const QString& tempKey) {
    const qint64 seqId = fromSeqId > 0 ? (fromSeqId + 1) : 0;
    apiGet("file", "/api/message/pull_mobile_msg",
           {{"pc_name", pcName}, {"public_key", publicKey}, {"from_seq_id", seqId}, {"is_retry", isRetry ? 1 : 0},
            {"min_seq_id", minSeqId}, {"temp_key", tempKey}, {"imei", m_imei}},
           cb);
}

void ZaloSession::cancelPullMobileMessages(const QString& pcName, const QString& publicKey, Callback cb) {
    apiGet("file", "/api/message/cancel_pull_mobile_msg",
           {{"pc_name", pcName}, {"public_key", publicKey}, {"imei", m_imei}}, cb);
}

void ZaloSession::cleanMobileSync(const QString& publicKey, Callback cb) {
    apiGet("file", "/api/message/delete_snapshot_mobile_msg",
           {{"public_key", publicKey}, {"imei", m_imei}}, cb);
}

bool ZaloSession::syncV2AckOf(const QJsonObject& frame, QString* reqId, int* err) {
    const QJsonObject data = frame.contains("reqId") ? frame : frame.value("data").toObject();
    const QString id = data.value("reqId").toString();
    if (id.isEmpty()) return false;
    if (reqId) *reqId = id;
    if (err) *err = data.value("err").toInt(0);
    return true;
}

bool ZaloSession::sendSyncV2Request(const QString& syncId, const QJsonObject& syncData) {
    Q_UNUSED(syncId)
    // The WS lives on the realtime worker thread; readiness is an atomic.
    const bool wsReady = m_realtimeReady.load();
    if (wsReady) {
        sendWs(590, 0, {{"data", syncData}}, QStringLiteral("reqId"));
    }
    return wsReady;
}

void ZaloSession::sendSyncV2Release(const QString& syncId, int reason) {
    m_syncV2ReleaseReqId.clear();
    if (syncId.isEmpty()) return;
    sendWs(591, 0,
           {{"data", QJsonObject{{"syncId", syncId}, {"toDevice", 0}, {"reason", reason}}}},
           QStringLiteral("reqId"));
}

void ZaloSession::sendSyncV2WakeUp(const QString& syncId) {
    if (syncId.isEmpty()) return;
    sendWs(592, 0,
           {{"data", QJsonObject{{"syncId", syncId}, {"toDevice", 0}}}},
           QStringLiteral("reqId"));
}

void ZaloSession::logOutServer(Callback cb) {
    if (m_secretKey.isEmpty()) {
        cb(false, {}, QStringLiteral("not_logged_in"), -1);
        return;
    }
    const QStringList hosts = serviceUrls(QStringLiteral("settings"));
    const QString base = hosts.isEmpty() ? QStringLiteral("https://wpa.chat.zalo.me") : hosts.constFirst();
    const QJsonObject params{
        {"time", QDateTime::currentSecsSinceEpoch()},
        {"imei", m_imei},
        {"computer_name", QStringLiteral("Web")},
        {"language", m_language},
    };
    const QString encrypted = ZaloCrypto::encodeAES(QByteArrayView(m_secretKeyBytes), compactJson(params).toUtf8());
    const QByteArray body = "params=" + QUrl::toPercentEncoding(encrypted);
    QNetworkRequest req(makeUrl(base + QStringLiteral("/api/v2/login/logOut"), {}));
    applyHeaders(req, true);
    req.setTransferTimeout(kLogOutTimeoutMs);
    QNetworkReply* reply = m_nam->post(req, body);
    connect(reply, &QNetworkReply::finished, this, [reply, cb]() {
        const bool ok = reply->error() == QNetworkReply::NoError;
        const QString error = ok ? QString() : reply->errorString();
        reply->deleteLater();
        cb(ok, {}, error, ok ? 0 : -1);
    });
}

void ZaloSession::fetchUnreadMarks(Callback cb) {
    apiGet("conversation", "/api/conv/getUnreadMark", {}, cb, true);
}

void ZaloSession::fetchNoisedIds(const QStringList& userIds, const QStringList& groupIds, Callback cb) {
    apiGet("profile", "/api/znoise",
           {{"fids", QJsonArray::fromStringList(userIds)}, {"gids", QJsonArray::fromStringList(groupIds)}}, cb);
}

QJsonObject ZaloSession::globalIdDecryptParams(const QStringList& globalIds) {
    const QByteArray ids = QJsonDocument(QJsonArray::fromStringList(globalIds)).toJson(QJsonDocument::Compact);
    return {{"globalUids", QString::fromUtf8(ids)}};
}

QHash<QString, QString> ZaloSession::globalIdMapOf(const QJsonValue& data) {
    QHash<QString, QString> out;
    const QJsonObject obj = data.toObject();
    const QJsonObject map = obj.value("data").isObject() ? obj.value("data").toObject() : obj;
    for (auto it = map.constBegin(); it != map.constEnd(); ++it) {
        const QString id = it.value().toVariant().toString();
        if (!id.isEmpty() && id != QLatin1String("0")) out.insert(it.key(), id);
    }
    return out;
}

void ZaloSession::decryptGlobalIds(const QStringList& globalIds, Callback cb) {
    apiGet("profile", "/api/gid/decrypt", globalIdDecryptParams(globalIds), cb);
}

void ZaloSession::encryptToGlobalIds(const QStringList& ids, Callback cb) {
    apiGet("profile", "/api/gid/encrypt", {{"noiseUids", QJsonArray::fromStringList(ids)}}, cb);
}

static bool isZaloHost(const QString& host) {
    return isZaloMediaHost(host) || isHostWithin(host.toLower(), QLatin1String("zalo.vn"));
}

static bool isSessionCookieHost(const QString& rawHost) {
    const QString host = rawHost.toLower();
    return isHostWithin(host, QLatin1String("zalo.me")) || isHostWithin(host, QLatin1String("zaloapp.com"));
}

bool ZaloSession::sendsSessionCookies(const QUrl& url) {
    return url.scheme() == QLatin1String("https") && isSessionCookieHost(url.host());
}

QNetworkReply* ZaloSession::getWithCookies(const QUrl& requested, bool manualRedirects) {
    const QUrl url = isZaloHost(requested.host()) ? UrlPolicy::upgradeToHttps(requested) : requested;
    QNetworkRequest req(url);
    req.setHeader(QNetworkRequest::UserAgentHeader, m_userAgent.isEmpty() ? defaultUserAgent() : m_userAgent);
    req.setRawHeader("Accept", "*/*");
    req.setRawHeader("Accept-Language", "vi-VN,vi;q=0.9,en-US;q=0.8,en;q=0.7");

    const bool isZaloDomain = sendsSessionCookies(url);

    if (isZaloDomain) {
        QStringList parts;
        bool hasUin = false;
        bool hasSek = false;
        for (const QNetworkCookie& c : m_jar->cookiesForUrl(QUrl(QStringLiteral("https://chat.zalo.me/")))) {
            const QByteArray name = c.name();
            const QByteArray val = c.value();
            if (name == "zpw_uin") {
                if (val.isEmpty()) continue;
                hasUin = true;
            } else if (name == "zpw_sek") {
                if (val.isEmpty()) continue;
                hasSek = true;
            }
            parts << QString::fromUtf8(name) + "=" + QString::fromUtf8(val);
        }
        const QString uin = m_uid.isEmpty() ? m_loginInfo.value(QStringLiteral("uid")).toVariant().toString() : m_uid;
        if (!hasUin && !uin.isEmpty()) {
            parts << QStringLiteral("zpw_uin=") + uin;
        }
        const QString sek = m_loginInfo.value(QStringLiteral("zpw_sek")).toString();
        if (!hasSek && !sek.isEmpty()) {
            parts << QStringLiteral("zpw_sek=") + sek;
        }
        if (!parts.isEmpty()) req.setRawHeader("Cookie", parts.join("; ").toUtf8());
        req.setRawHeader("Referer", "https://chat.zalo.me/");
        req.setRawHeader("Origin", "https://chat.zalo.me");
    }
    req.setAttribute(QNetworkRequest::CookieLoadControlAttribute, QNetworkRequest::Manual);
    req.setAttribute(QNetworkRequest::CookieSaveControlAttribute, QNetworkRequest::Manual);
    req.setAttribute(QNetworkRequest::Http2AllowedAttribute, false);
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                     manualRedirects ? QNetworkRequest::ManualRedirectPolicy
                     : isZaloDomain  ? QNetworkRequest::UserVerifiedRedirectPolicy
                                     : QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setTransferTimeout(150000);
    QNetworkReply* reply = m_nam->get(req);
    if (isZaloDomain && reply) {
        connect(reply, &QNetworkReply::redirected, reply, [reply](const QUrl& target) {
            if (sendsSessionCookies(target)) {
                reply->redirectAllowed();
            } else {
                reply->abort();
            }
        });
    }
    return reply;
}

void ZaloSession::convertVoiceToText(const QString& url, Callback cb) {
    apiPost("ai_features", "/api/aifeatures/voice2text", {{"url", url}}, std::move(cb));
}

void ZaloSession::fetchQuickMessages(Callback cb) {
    apiGet("quick_message", "/api/quickmessage/list", {{"version", 0}, {"lang", 0}, {"imei", m_imei}}, cb);
}

void ZaloSession::createQuickMessage(const QString& keyword, const QString& title, Callback cb) {
    apiGet("quick_message", "/api/quickmessage/create",
           {{"keyword", keyword}, {"message", QJsonObject{{"title", title}, {"params", ""}}},
            {"type", 0}, {"imei", m_imei}}, cb);
}

void ZaloSession::updateQuickMessage(qint64 itemId, const QString& keyword, const QString& title, Callback cb) {
    apiGet("quick_message", "/api/quickmessage/update",
           {{"itemId", itemId}, {"keyword", keyword}, {"message", QJsonObject{{"title", title}, {"params", ""}}},
            {"type", 0}, {"imei", m_imei}}, cb);
}

void ZaloSession::deleteQuickMessage(qint64 itemId, Callback cb) {
    apiGet("quick_message", "/api/quickmessage/delete", {{"itemIds", QJsonArray{itemId}}}, cb);
}

void ZaloSession::fetchAutoReplyList(const QString& lang, Callback cb) {
    apiGet("auto_reply", "/api/autoreply/list", {{"version", 0}, {"cliLang", lang}}, std::move(cb));
}

void ZaloSession::createAutoReply(const QString& lang, const QString& content, bool enable, qint64 startTime,
                                    qint64 endTime, int scope, const QStringList& uids, Callback cb) {
    apiPost("auto_reply", "/api/autoreply/create",
            {{"cliLang", lang}, {"enable", enable}, {"content", content},
             {"startTime", startTime}, {"endTime", endTime},
             {"recurrence", QJsonArray{QStringLiteral("RRULE:FREQ=DAILY;")}}, {"scope", scope},
             {"uids", (scope == 2 || scope == 3) ? QJsonArray::fromStringList(uids) : QJsonArray{}}},
            std::move(cb));
}

void ZaloSession::updateAutoReply(const QString& lang, qint64 id, const QString& content, bool enable,
                                    qint64 startTime, qint64 endTime, int scope, const QStringList& uids,
                                    Callback cb) {
    apiPost("auto_reply", "/api/autoreply/update",
            {{"cliLang", lang}, {"id", id}, {"enable", enable}, {"content", content},
             {"startTime", startTime}, {"endTime", endTime},
             {"recurrence", QJsonArray{QStringLiteral("RRULE:FREQ=DAILY;")}}, {"scope", scope},
             {"uids", (scope == 2 || scope == 3) ? QJsonArray::fromStringList(uids) : QJsonArray{}}},
            std::move(cb));
}

void ZaloSession::deleteAutoReply(const QString& lang, qint64 id, Callback cb) {
    apiPost("auto_reply", "/api/autoreply/delete", {{"cliLang", lang}, {"id", id}}, std::move(cb));
}

void ZaloSession::reportActive(int status, Callback cb) {
    apiGet("profile", "/api/social/profile/ping", {{"status", status}, {"imei", m_imei}}, cb);
}

void ZaloSession::reportInactive(Callback cb) {
    apiGet("profile", "/api/social/profile/deactive", {{"status", 0}, {"imei", m_imei}}, cb);
}

int ZaloSession::activeReportIntervalMs() const {
    const int configured = jsonInt32(m_serverSettings.value(QStringLiteral("features")).toObject()
                                         .value(QStringLiteral("online_configs")).toObject()
                                         .value(QStringLiteral("update_action_interval")));
    return configured > 0 ? qMax(kMinActiveReportMs, configured) : kActiveReportMs;
}

void ZaloSession::getSettings(Callback cb) {
    apiGet("settings", "/api/setting/me", {}, cb, true);
}

void ZaloSession::updateSetting(const QString& type, int value, Callback cb) {
    apiGet("settings", "/api/setting/update", {{type, value}}, cb);
}

void ZaloSession::fetchHiddenConversations(Callback cb) {
    apiGet("conversation", "/api/hiddenconvers/get-all", {{"imei", m_imei}}, cb);
}

void ZaloSession::setHiddenConversation(const QString& threadId, bool isGroup, bool hide, Callback cb) {
    const QJsonArray arr{QJsonObject{{"thread_id", threadId}, {"is_group", isGroup ? 1 : 0}}};
    const QString threads = QString::fromUtf8(QJsonDocument(arr).toJson(QJsonDocument::Compact));
    apiPost("conversation", "/api/hiddenconvers/add-remove",
            {{hide ? "add_threads" : "del_threads", threads},
             {hide ? "del_threads" : "add_threads", QStringLiteral("[]")},
             {"imei", m_imei}}, cb);
}

void ZaloSession::updateHiddenConversPin(const QString& pinMd5, Callback cb) {
    apiGet("conversation", "/api/hiddenconvers/update-pin", {{"new_pin", pinMd5}, {"imei", m_imei}}, cb);
}

void ZaloSession::resetHiddenConversPin(Callback cb) {
    apiGet("conversation", "/api/hiddenconvers/reset", {}, cb, true);
}

void ZaloSession::fetchArchivedChats(Callback cb) {
    apiGet("label", "/api/archivedchat/list", {{"version", 1}, {"imei", m_imei}}, cb);
}

void ZaloSession::setArchivedChat(const QString& threadId, bool isGroup, bool archive, Callback cb) {
    const QJsonArray ids{QJsonObject{{"id", threadId}, {"type", isGroup ? 1 : 0}}};
    apiPost("label", "/api/archivedchat/update",
            {{"actionType", archive ? 0 : 1}, {"ids", ids}, {"imei", m_imei},
             {"version", QDateTime::currentMSecsSinceEpoch()}}, cb);
}

void ZaloSession::fetchAutoDeleteChats(Callback cb) {
    apiGet("conversation", "/api/conv/autodelete/getConvers", {}, cb, true);
}

void ZaloSession::setAutoDeleteChat(const QString& threadId, bool isGroup, qint64 ttl, Callback cb) {
    apiPost("conversation", "/api/conv/autodelete/updateConvers",
            {{"threadId", threadId}, {"isGroup", isGroup ? 1 : 0}, {"ttl", ttl}, {"clientLang", m_language}}, cb);
}

void ZaloSession::fetchLinkedDevices(Callback cb) {
    apiGet("aext", "/api/devices/linked", QJsonObject{{"imei", m_imei}}, cb);
}

}
