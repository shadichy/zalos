#include "zalo_session.h"
#include "json_view.h"
#include "url_policy.h"

#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QWebSocket>

namespace Zalos::Core::Network {

namespace {

}

void ZaloSession::fetchAccountInfo(Callback cb) {
    apiGet("profile", "/api/social/profile/me-v2", {}, cb);
}

void ZaloSession::fetchFriends(Callback cb) {
    apiGet("profile", "/api/social/friend/getfriends",
           {{"incInvalid", 1}, {"page", 1}, {"count", 20000}, {"avatar_size", 120}, {"actiontime", 0}, {"imei", m_imei}},
           cb);
}

void ZaloSession::fetchGroupIds(Callback cb) {
    apiGet("group_poll", "/api/group/getlg/v4", {}, cb);
}

void ZaloSession::fetchGroupInfo(const QStringList& groupIds, Callback cb) {
    QJsonObject verMap;
    for (const QString& id : groupIds) verMap.insert(id, 0);
    apiPost("group", "/api/group/getmg-v2", {{"gridVerMap", compactJson(verMap)}}, cb);
}

void ZaloSession::fetchPinnedConversations(Callback cb) {
    apiGet("conversation", "/api/pinconvers/list", {{"imei", m_imei}}, cb);
}

void ZaloSession::fetchUserInfo(const QStringList& userIds, Callback cb) {
    QJsonArray ids;
    for (const QString& id : userIds) ids.append(id.contains('_') ? id : id + "_0");
    apiPost("profile", "/api/social/friend/getprofiles/v2",
            {{"phonebook_version", m_extraVer.value("phonebook").toVariant().toLongLong()},
             {"friend_pversion_map", ids},
             {"avatar_size", 120},
             {"language", m_language},
             {"show_online_status", 1},
             {"imei", m_imei}},
            cb);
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

void ZaloSession::fetchCloudHistory(const QString& threadId, bool isMyCloud, const QString& beforeMsgId, int count,
                                    Callback cb, bool useOldStorage) {
    const bool hasCursor = !beforeMsgId.isEmpty() && beforeMsgId != QLatin1String("0");
    const QString globalMsgId = useOldStorage
        ? (hasCursor ? beforeMsgId : QStringLiteral("9223372036854775808"))
        : (hasCursor ? beforeMsgId : QStringLiteral("0"));
    QJsonObject params{
        {"groupId", threadId},
        {"globalMsgId", globalMsgId},
        {"count", count},
        {"msgIds", QJsonArray()},
        {"imei", m_imei},
        {"src", (!useOldStorage && !hasCursor) ? 1 : 3},
    };
    if (isMyCloud) params["isOA"] = 1;
    sendApi("group_cloud_message", useOldStorage ? "/api/cm/getoldv2" : "/api/cm/getrecentv2", false, params, cb,
            {{"nretry", "0"}}, -1);
}

void ZaloSession::sendQuote(const QString& threadId, bool isGroup, const QString& text, const QJsonObject& quoted,
                            Callback cb, const QString& cliMsgId, const QJsonArray& styles,
                            const QJsonArray& mentions, qint64 ttl) {
    const QJsonValue content = quoted.value("content");
    QString qmsgOwner = quoted.value("uidFrom").toVariant().toString();
    if (qmsgOwner.isEmpty() || qmsgOwner == QLatin1String("0")) {
        qmsgOwner = !m_uid.isEmpty() ? m_uid : (!isGroup ? threadId : QStringLiteral("0"));
    }
    const QJsonValue qmsgId = quoted.value("msgId");
    QJsonValue qmsgCliId = quoted.value("cliMsgId");
    const QString qmsgCliIdStr = qmsgCliId.toVariant().toString();
    if (qmsgCliIdStr.isEmpty() || qmsgCliIdStr == QLatin1String("0")) {
        qmsgCliId = qmsgId;
    }
    QJsonObject params{
        {"message", text},
        {"clientId", cliMsgId.isEmpty() ? QDateTime::currentMSecsSinceEpoch() : cliMsgId.toLongLong()},
        {"qmsgOwner", qmsgOwner},
        {"qmsgId", qmsgId},
        {"qmsgCliId", qmsgCliId},
        {"qmsgType", clientMessageType(quoted.value("msgType").toString())},
        {"qmsgTs", quoted.value("ts")},
        {"qmsg", content.isString() ? content.toString() : QString()},
        {"qmsgTTL", quoted.value("ttl").toInt(0)},
        {"ttl", ttl},
    };
    if (isGroup) {
        QJsonObject attach;
        if (content.isObject()) {
            attach = content.toObject();
            attach["thumbUrl"] = attach.value("thumb");
            attach["oriUrl"] = attach.value("href");
            attach["normalUrl"] = attach.value("href");
        } else if (quoted.value("propertyExt").isObject()) {
            attach = quoted.value("propertyExt").toObject();
        }
        params["grid"] = threadId;
        params["visibility"] = 0;
        params["qmsgAttach"] = compactJson(attach);
        if (!mentions.isEmpty()) {
            params["mentionInfo"] = QString::fromUtf8(QJsonDocument(mentions).toJson(QJsonDocument::Compact));
        }
        if (const QString props = textPropertiesJson(styles); !props.isEmpty()) params["textProperties"] = props;
        applyUrgency(params);
        apiPost("group", "/api/group/quote", params, cb);
    } else {
        params["toid"] = threadId;
        params["imei"] = m_imei;
        if (const QString props = textPropertiesJson(styles); !props.isEmpty()) params["textProperties"] = props;
        applyUrgency(params);
        apiPost("chat", "/api/message/quote", params, cb);
    }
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

QString ZaloSession::textPropertiesJson(const QJsonArray& styles) {
    QJsonArray valid;
    for (const QJsonValue& v : styles) {
        const QJsonObject o = v.toObject();
        const int start = o.value("start").toInt(-1);
        const int len = o.value("len").toInt();
        const QString st = o.value("st").toString();
        if (start < 0 || len <= 0 || st.isEmpty()) continue;
        valid.append(QJsonObject{{"start", start}, {"len", len}, {"st", st}});
    }
    if (valid.isEmpty()) return {};
    return QString::fromUtf8(QJsonDocument(QJsonObject{{"styles", valid}, {"ver", 0}}).toJson(QJsonDocument::Compact));
}

void ZaloSession::sendText(const QString& threadId, bool isGroup, const QString& text, Callback cb,
                           const QString& cliMsgId, const QJsonArray& styles, qint64 ttl) {
    const qint64 clientId = cliMsgId.isEmpty() ? QDateTime::currentMSecsSinceEpoch() : cliMsgId.toLongLong();
    QJsonObject params{{"message", text}, {"clientId", clientId}, {"ttl", ttl}};
    const QString props = textPropertiesJson(styles);
    if (!props.isEmpty()) params.insert("textProperties", props);
    applyUrgency(params);
    if (isGroup) {
        params.insert("visibility", 0);
        params.insert("grid", threadId);
        apiPost("group", "/api/group/sendmsg", params, cb, {{"nretry", "0"}});
    } else {
        params.insert("imei", m_imei);
        params.insert("toid", threadId);
        apiPost("chat", "/api/message/sms", params, cb, {{"nretry", "0"}});
    }
}

QString ZaloSession::normalizePhoneForSearch(const QString& phone) {
    const QString trimmed = phone.trimmed();
    const bool hadPlus = trimmed.startsWith(QLatin1Char('+'));
    bool hadInternationalPrefix = false;
    QString digits;
    digits.reserve(trimmed.size());
    for (const QChar ch : trimmed) {
        if (ch >= QLatin1Char('0') && ch <= QLatin1Char('9')) digits.append(ch);
    }
    if (!hadPlus && digits.startsWith(QLatin1String("00")) && digits.size() > 11) {
        digits.remove(0, 2);
        hadInternationalPrefix = true;
    }
    if (digits.startsWith(QLatin1String("840")) && digits.size() == 12) {
        return QStringLiteral("84") + digits.mid(3);
    }
    if (!hadPlus && !hadInternationalPrefix && digits.startsWith(QLatin1Char('0')) && digits.size() >= 9 && digits.size() <= 11) {
        return QStringLiteral("84") + digits.mid(1);
    }
    if (!hadPlus && !hadInternationalPrefix && !digits.startsWith(QLatin1Char('0')) && digits.size() == 9) {
        return QStringLiteral("84") + digits;
    }
    return digits;
}

void ZaloSession::findUserByPhone(const QString& phone, Callback cb) {
    const QString normalized = normalizePhoneForSearch(phone);
    apiGet("friend", "/api/friend/profile/get",
           {{"phone", normalized}, {"avatar_size", 240}, {"language", m_language}, {"imei", m_imei}, {"reqSrc", 40}},
           cb);
}

void ZaloSession::sendFriendRequest(const QString& userId, const QString& message, Callback cb) {
    apiPost("friend", "/api/friend/sendreq",
            {{"toid", userId},
             {"msg", message},
             {"reqsrc", 30},
             {"imei", m_imei},
             {"language", m_language},
             {"srcParams", compactJson({{"uidTo", userId}})}},
            cb);
}

void ZaloSession::createGroup(const QString& name, const QStringList& members, Callback cb) {
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    QJsonArray memberArr;
    QJsonArray memberTypes;
    for (const QString& m : members) {
        memberArr.append(m);
        memberTypes.append(-1);
    }
    QJsonObject params{
        {"clientId", now},
        {"gname", name.isEmpty() ? QString::number(now) : name},
        {"gdesc", QJsonValue::Null},
        {"members", memberArr},
        {"membersTypes", memberTypes},
        {"nameChanged", name.isEmpty() ? 0 : 1},
        {"createLink", 1},
        {"clientLang", m_language},
        {"imei", m_imei},
        {"zsource", 601},
    };
    apiPost("group", "/api/group/create/v2", params, cb, {{"__params_in_query", "1"}});
}

void ZaloSession::sendReactSeen(const QString& threadId, bool isGroup, const QStringList& reactionIds, Callback cb) {
    if (threadId.isEmpty() || reactionIds.isEmpty()) return;
    QJsonArray infos;
    for (const QString& id : reactionIds) {
        QJsonObject info{{"msgIds", QJsonArray{id}}};
        info.insert(isGroup ? QStringLiteral("groupId") : QStringLiteral("uid"), threadId);
        infos.append(info);
    }
    apiPost("reaction", isGroup ? "/api/group/react_seen" : "/api/message/react_seen",
            QJsonObject{{"seenInfos", infos}, {"imei", m_imei}}, cb);
}

void ZaloSession::addReaction(const QString& threadId, bool isGroup, const QJsonObject& msg, const QString& rIcon,
                              int rType, Callback cb) {
    const QString mType = msg.value("msgType").toString();
    const int reactMsgType = (mType == "chat.sticker" || msg.contains("stickerId")) ? 5 : 1;
    const QJsonObject message{
        {"rMsg", QJsonArray{QJsonObject{{"gMsgID", msg.value("msgId").toVariant().toLongLong()},
                                        {"cMsgID", msg.value("cliMsgId").toVariant().toLongLong()},
                                        {"msgType", reactMsgType}}}},
        {"rIcon", rIcon},
        {"rType", rType},
        {"source", 6},
    };
    QJsonObject params{
        {"react_list", QJsonArray{QJsonObject{{"message", compactJson(message)},
                                              {"clientId", QDateTime::currentMSecsSinceEpoch()}}}},
    };
    if (isGroup) {
        params["grid"] = threadId;
        params["imei"] = m_imei;
    } else {
        params["toid"] = threadId;
    }
    apiPost("reaction", isGroup ? "/api/group/reaction" : "/api/message/reaction", params, cb);
}

void ZaloSession::undoMessage(const QString& threadId, bool isGroup, const QJsonObject& msg, Callback cb) {
    QJsonObject params{
        {"msgId", msg.value("msgId")},
        {"clientId", QDateTime::currentMSecsSinceEpoch()},
        {"cliMsgIdUndo", msg.value("cliMsgId")},
    };
    if (isGroup) {
        params["grid"] = threadId;
        params["visibility"] = 0;
        params["imei"] = m_imei;
    } else {
        params["toid"] = threadId;
    }
    if (isGroup) apiPost("group", "/api/group/undomsg", params, cb);
    else apiPost("chat", "/api/message/undo", params, cb);
}

void ZaloSession::deleteMessage(const QString& threadId, bool isGroup, const QJsonObject& msg, bool onlyMe,
                                Callback cb) {
    QString owner = msg.value("uidFrom").toVariant().toString();
    if (owner == "0") owner = m_uid;
    QJsonObject params{
        {isGroup ? "grid" : "toid", threadId},
        {"cliMsgId", QDateTime::currentMSecsSinceEpoch()},
        {"msgs", QJsonArray{QJsonObject{{"cliMsgId", msg.value("cliMsgId").toVariant().toString()},
                                        {"globalMsgId", msg.value("msgId").toVariant().toString()},
                                        {"ownerId", owner},
                                        {"destId", threadId}}}},
        {"onlyMe", onlyMe ? 1 : 0},
    };
    if (!isGroup) params["imei"] = m_imei;
    if (isGroup) apiPost("group", "/api/group/deletemsg", params, cb);
    else apiPost("chat", "/api/message/delete", params, cb);
}

void ZaloSession::sendSeen(const QString& threadId, bool isGroup, const QJsonArray& msgs, Callback cb) {
    if (msgs.isEmpty() || threadId.isEmpty()) return;
    auto flag = [](const QJsonValue& v) { return v.isUndefined() || v.isNull() ? -1 : 0; };
    QJsonArray data;
    QJsonArray msgIds;
    for (const QJsonValue& v : msgs) {
        const QJsonObject m = v.toObject();
        const QString idTo = m.value("idTo").toVariant().toString();
        const QString msgId = m.value("msgId").toVariant().toString();
        bool ok = false;
        qint64 numId = msgId.toLongLong(&ok);
        if (ok && numId > 0) {
            msgIds.append(numId);
        }
        qint64 ts = m.value("ts").toVariant().toLongLong();
        if (ts <= 0) ts = m.value("sendDttm").toVariant().toLongLong();
        if (ts <= 0) ts = -1;
        data.append(QJsonObject{
            {"cmi", m.value("cliMsgId").toVariant().toString()},
            {"gmi", msgId},
            {"si", m.value("uidFrom").toVariant().toString()},
            {"di", isGroup || idTo != m_uid ? idTo : QStringLiteral("0")},
            {"mt", m.value("msgType").toString()},
            {"st", flag(m.value("st"))},
            {"at", flag(m.value("at"))},
            {"cmd", flag(m.value("cmd"))},
            {"ts", ts},
        });
    }
    QJsonObject infos{{"data", data}, {isGroup ? "grid" : "senderId", threadId}};
    QJsonObject params{{"msgInfos", compactJson(infos)}};
    if (isGroup) params["imei"] = m_imei;
    if (isGroup) apiPost("group", "/api/group/seenv2", params, cb, {{"nretry", "0"}});
    else apiPost("chat", "/api/message/seenv2", params, cb, {{"nretry", "0"}});

    if (!msgIds.isEmpty()) {
        QJsonObject v1Params;
        v1Params.insert("msg_ids", msgIds);
        auto noop = [](bool, const QJsonValue&, const QString&, int) {};
        if (isGroup) {
            v1Params.insert("grid", threadId.toLongLong());
            apiPost("group", "/api/group/seen", v1Params, noop, {{"nretry", "0"}});
        } else {
            v1Params.insert("senderId", threadId.toLongLong());
            apiPost("chat", "/api/message/seen", v1Params, noop, {{"nretry", "0"}});
        }
    }
}


void ZaloSession::fetchGifs(const QString& keyword, int offset, Callback cb) {
    if (keyword.trimmed().isEmpty()) {
        apiGet("sticker", "/api/message/giphy/trending", {{"offset", offset}, {"limit", 24}}, cb);
    } else {
        apiGet("sticker", "/api/message/giphy/search", {{"keyword", keyword.trimmed()}, {"offset", offset}, {"limit", 24}}, cb);
    }
}

void ZaloSession::sendTyping(const QString& threadId, bool isGroup, Callback cb) {
    QJsonObject params{{isGroup ? "grid" : "toid", threadId}, {"imei", m_imei}};
    if (!isGroup) params["destType"] = 3;
    if (isGroup) apiPost("group", "/api/group/typing", params, cb);
    else apiPost("chat", "/api/message/typing", params, cb);
}

void ZaloSession::sendSticker(const QString& threadId, bool isGroup, qint64 stickerId, qint64 cateId, int type,
                              Callback cb, const QString& cliMsgId, qint64 ttl) {
    const qint64 clientId = cliMsgId.isEmpty() ? QDateTime::currentMSecsSinceEpoch() : cliMsgId.toLongLong();
    QJsonObject params{
        {"stickerId", stickerId},
        {"cateId", cateId},
        {"type", type},
        {"clientId", clientId},
        {"imei", m_imei},
        {"zsource", 101},
        {"ttl", ttl},
    };
    params[isGroup ? "grid" : "toid"] = threadId;
    if (isGroup) apiPost("group", "/api/group/sticker", params, cb, {{"nretry", "0"}});
    else apiPost("chat", "/api/message/sticker", params, cb, {{"nretry", "0"}});
}

void ZaloSession::searchStickers(const QString& keyword, Callback cb) {
    apiGet("sticker", "/api/message/sticker/suggest/stickers",
           {{"keyword", keyword}, {"gif", 1}, {"guggy", 0}, {"imei", m_imei}}, cb);
}

void ZaloSession::fetchStickerDetail(qint64 stickerId, Callback cb) {
    apiGet("sticker", "/api/message/sticker/sticker_detail", {{"sid", stickerId}}, cb);
}

void ZaloSession::fetchStickerCategories(Callback cb) {
    sendApi("sticker", "/api/message/sticker/category/list/v2", false, {}, cb, {{"__raw_params", QString()}}, -1);
}

void ZaloSession::fetchPersonalStickerList(Callback cb) {
    apiGet("sticker", "/api/message/sticker/personalized/list", {{"imei", m_imei}}, cb);
}

void ZaloSession::fetchCategoryStickers(qint64 cateId, Callback cb) {
    sendApi("sticker", "/api/message/sticker/category/sticker_detail", false, {}, cb,
            {{"__raw_params", QStringLiteral("{\"cid\":\"%1\"}").arg(cateId)}}, -1);
}

void ZaloSession::searchStickerIds(const QString& keyword, int limit, Callback cb) {
    apiGet("sticker", "/api/message/sticker/search",
           {{"keyword", keyword}, {"limit", limit}, {"srcType", 0}, {"imei", m_imei}}, cb);
}

void ZaloSession::fetchFriendOnlines(Callback cb) {
    apiGet("profile", "/api/social/friend/onlines", {{"imei", m_imei}}, cb);
}

void ZaloSession::fetchLastOnline(const QString& userId, Callback cb) {
    apiGet("profile", "/api/social/profile/lastOnline", {{"uid", userId}, {"conv_type", 1}, {"imei", m_imei}}, cb);
}

void ZaloSession::fetchProfileRank(const QString& userId, Callback cb) {
    apiGet("profile", "/api/social/profile/getrank", {{"profile_id", userId}, {"imei", m_imei}}, cb);
}

void ZaloSession::fetchLabels(Callback cb) {
    apiGet("label", "/api/convlabel/get", {{"imei", m_imei}}, cb);
}

void ZaloSession::fetchFriendRecommendations(Callback cb) {
    apiGet("friend", "/api/friend/recommendsv2/list", {{"imei", m_imei}}, cb);
}

void ZaloSession::acceptFriendRequest(const QString& userId, Callback cb) {
    apiPost("friend", "/api/friend/accept", {{"fid", userId}, {"language", m_language}}, cb);
}

void ZaloSession::rejectFriendRequest(const QString& userId, Callback cb) {
    apiPost("friend", "/api/friend/reject", {{"fid", userId}}, cb);
}

void ZaloSession::fetchSentFriendRequests(Callback cb) {
    apiGet("friend", "/api/friend/requested/list", {{"imei", m_imei}}, cb, true);
}

void ZaloSession::undoFriendRequest(const QString& userId, Callback cb) {
    apiPost("friend", "/api/friend/undo", {{"fid", userId}}, cb);
}

void ZaloSession::findUserByUsername(const QString& username, Callback cb) {
    apiGet("friend", "/api/friend/search/by-user-name", {{"user_name", username}, {"avatar_size", 240}}, cb);
}

void ZaloSession::fetchAvatarList(Callback cb) {
    apiGet("profile", "/api/social/avatar-list",
           {{"page", 1}, {"albumId", "0"}, {"count", 50}, {"imei", m_imei}}, cb);
}

void ZaloSession::reuseAvatar(const QString& photoId, Callback cb) {
    apiGet("profile", "/api/social/reuse-avatar",
           {{"photoId", photoId}, {"isPostSocial", 0}, {"imei", m_imei}}, cb);
}

void ZaloSession::deleteAvatarPhotos(const QStringList& photoIds, Callback cb) {
    QJsonArray delPhotos;
    for (const QString& id : photoIds) delPhotos.append(QJsonObject{{"photoId", id}});
    const QString delJson = QString::fromUtf8(QJsonDocument(delPhotos).toJson(QJsonDocument::Compact));
    apiGet("profile", "/api/social/del-avatars", {{"delPhotos", delJson}, {"imei", m_imei}}, cb);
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
    const bool wsReady = m_realtimeReady;
    if (wsReady) {
        sendWs(590, 0, {{"data", syncData}}, QStringLiteral("reqId"));
    }
    return wsReady;
}

void ZaloSession::sendSyncV2Release(const QString& syncId, int reason) {
    QMetaObject::invokeMethod(m_wsHost, [this, syncId, reason]() { m_syncV2ReleaseReqId.clear(); Q_UNUSED(syncId); Q_UNUSED(reason); },
                              Qt::QueuedConnection);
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

void ZaloSession::fetchAliasList(int page, int count, Callback cb) {
    apiGet("alias", "/api/alias/list", {{"page", page}, {"count", count}, {"imei", m_imei}}, cb);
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

static bool hostWithin(const QString& host, QLatin1String domain) {
    return host == domain || (host.endsWith(domain) && host.size() > domain.size()
                              && host.at(host.size() - domain.size() - 1) == QLatin1Char('.'));
}

static bool isZaloHost(const QString& rawHost) {
    const QString host = rawHost.toLower();
    return hostWithin(host, QLatin1String("zalo.me")) || hostWithin(host, QLatin1String("zaloapp.com"))
        || hostWithin(host, QLatin1String("zdn.vn")) || hostWithin(host, QLatin1String("zadn.vn"))
        || hostWithin(host, QLatin1String("zalo.vn")) || hostWithin(host, QLatin1String("dlmd.me"));
}

static bool isSessionCookieHost(const QString& rawHost) {
    const QString host = rawHost.toLower();
    return hostWithin(host, QLatin1String("zalo.me")) || hostWithin(host, QLatin1String("zaloapp.com"));
}

bool ZaloSession::sendsSessionCookies(const QUrl& url) {
    return url.scheme() == QLatin1String("https") && isSessionCookieHost(url.host());
}

QNetworkReply* ZaloSession::getWithCookies(const QUrl& requested, bool manualRedirects) {
    const QUrl url = isZaloHost(requested.host()) ? UrlPolicy::upgradeToHttps(requested) : requested;
    QNetworkRequest req(url);
    req.setHeader(QNetworkRequest::UserAgentHeader, m_userAgent.isEmpty() ? kDefaultUserAgent : m_userAgent);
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

void ZaloSession::fetchGroupMembersInfo(const QStringList& memberIds, Callback cb) {
    QJsonArray ids;
    for (const QString& id : memberIds) ids.append(id.endsWith("_0") ? id : id + "_0");
    apiGet("profile", "/api/social/group/members", {{"friend_pversion_map", ids}}, cb);
}

void ZaloSession::fetchPollDetail(qint64 pollId, Callback cb) {
    apiPost("group", "/api/poll/detail", {{"poll_id", pollId}, {"imei", m_imei}}, cb);
}

void ZaloSession::parseLink(const QString& link, Callback cb) {
    apiGet("file", "/api/message/parselink", {{"link", link}, {"version", 1}, {"imei", m_imei}}, cb);
}

void ZaloSession::sendLink(const QString& threadId, bool isGroup, const QString& text, const QJsonObject& preview,
                           Callback cb, const QString& cliMsgId, qint64 ttl) {
    const qint64 clientId = cliMsgId.isEmpty() ? QDateTime::currentMSecsSinceEpoch() : cliMsgId.toLongLong();
    QJsonObject params{
        {"msg", text},
        {"href", preview.value("href")},
        {"src", preview.value("src")},
        {"title", preview.value("title")},
        {"desc", preview.value("desc")},
        {"thumb", preview.value("thumb")},
        {"type", 2},
        {"media", compactJson(preview.value("media").toObject())},
        {"ttl", ttl},
        {"clientId", clientId},
    };
    if (isGroup) {
        params["grid"] = threadId;
        params["imei"] = m_imei;
        apiPost("group", "/api/group/sendlink", params, cb, {{"nretry", "0"}});
    } else {
        params["toId"] = threadId;
        params["mentionInfo"] = "";
        apiPost("chat", "/api/message/link", params, cb, {{"nretry", "0"}});
    }
}

void ZaloSession::sendMention(const QString& groupId, const QString& text, const QJsonArray& mentions, Callback cb,
                              const QString& cliMsgId, const QJsonArray& styles, qint64 ttl) {
    QJsonArray valid;
    for (const QJsonValue& v : mentions) {
        const QJsonObject m = v.toObject();
        const QString uid = m.value("uid").toVariant().toString();
        const int pos = m.value("pos").toInt(-1);
        const int len = m.value("len").toInt();
        if (uid.isEmpty() || pos < 0 || len <= 0 || pos + len > text.size()) continue;
        valid.append(QJsonObject{{"pos", pos}, {"uid", uid}, {"len", len}, {"type", uid == "-1" ? 1 : 0}});
    }
    if (valid.isEmpty()) {
        sendText(groupId, true, text, cb, cliMsgId, styles, ttl);
        return;
    }
    const qint64 clientId = cliMsgId.isEmpty() ? QDateTime::currentMSecsSinceEpoch() : cliMsgId.toLongLong();
    QJsonObject params{{"message", text}, {"clientId", clientId},
                       {"mentionInfo", QString::fromUtf8(QJsonDocument(valid).toJson(QJsonDocument::Compact))},
                       {"visibility", 0}, {"ttl", ttl}, {"grid", groupId}};
    if (const QString props = textPropertiesJson(styles); !props.isEmpty()) params.insert("textProperties", props);
    applyUrgency(params);
    apiPost("group", "/api/group/mention", params, cb, {{"nretry", "0"}});
}

void ZaloSession::sendDelivered(const QString& threadId, bool isGroup, const QJsonArray& msgs, Callback cb) {
    if (msgs.isEmpty()) return;
    auto flag = [](const QJsonValue& v) { return v.isUndefined() || v.isNull() ? -1 : 0; };
    QJsonArray data;
    for (const QJsonValue& v : msgs) {
        const QJsonObject m = v.toObject();
        const QString idTo = m.value("idTo").toVariant().toString();
        data.append(QJsonObject{
            {"cmi", m.value("cliMsgId").toVariant().toString()},
            {"gmi", m.value("msgId").toVariant().toString()},
            {"si", m.value("uidFrom").toVariant().toString()},
            {"di", idTo == m_uid ? QStringLiteral("0") : idTo},
            {"mt", m.value("msgType").toString()},
            {"st", flag(m.value("st"))},
            {"at", flag(m.value("at"))},
            {"cmd", flag(m.value("cmd"))},
            {"ts", m.value("ts").isUndefined() || m.value("ts").isNull() ? -1 : 0},
        });
        if (data.size() >= 50) break;
    }
    QJsonObject infos{{"seen", 0}, {"data", data}};
    if (isGroup) infos["grid"] = threadId;
    QJsonObject params{{"msgInfos", compactJson(infos)}};
    if (isGroup) params["imei"] = m_imei;
    if (isGroup) apiPost("group", "/api/group/deliveredv2", params, cb);
    else apiPost("chat", "/api/message/deliveredv2", params, cb);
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

void ZaloSession::fetchBizAccount(const QString& fid, Callback cb) {
    apiPost("profile", "/api/social/friend/get-bizacc", {{"fid", fid}}, std::move(cb));
}

void ZaloSession::fetchCatalogList(int page, int limit, Callback cb) {
    apiPost("catalog", "/api/prodcatalog/catalog/list",
            {{"version_list_catalog", 0}, {"limit", limit}, {"last_product_id", -1}, {"page", page}},
            std::move(cb));
}

void ZaloSession::createCatalog(const QString& name, Callback cb) {
    apiPost("catalog", "/api/prodcatalog/catalog/create",
            {{"catalog_name", name}, {"catalog_photo", QString()}}, std::move(cb));
}

void ZaloSession::updateCatalog(const QString& catalogId, const QString& name, Callback cb) {
    apiPost("catalog", "/api/prodcatalog/catalog/update",
            {{"catalog_id", catalogId}, {"catalog_name", name}, {"catalog_photo", QString()}},
            std::move(cb));
}

void ZaloSession::deleteCatalog(const QString& catalogId, Callback cb) {
    apiPost("catalog", "/api/prodcatalog/catalog/delete", {{"catalog_id", catalogId}}, std::move(cb));
}

void ZaloSession::fetchProductCatalogList(const QString& catalogId, int page, int limit, Callback cb) {
    apiPost("catalog", "/api/prodcatalog/product/list",
            {{"catalog_id", catalogId}, {"limit", limit}, {"version_catalog", 0},
             {"last_product_id", -1}, {"page", page}},
            std::move(cb));
}

void ZaloSession::createProductCatalog(const QString& catalogId, const QString& name, const QString& price,
                                         const QString& description, const QStringList& photos, Callback cb) {
    apiPost("catalog", "/api/prodcatalog/product/create",
            {{"product_name", name}, {"price", price}, {"description", description},
             {"product_photos", QJsonArray::fromStringList(photos)}, {"catalog_id", catalogId},
             {"currency_unit", QStringLiteral("₫")}, {"create_time", QDateTime::currentMSecsSinceEpoch()}},
            std::move(cb));
}

void ZaloSession::updateProductCatalog(const QString& catalogId, const QString& productId, const QString& name,
                                         const QString& price, const QString& description, const QStringList& photos,
                                         qint64 createTime, Callback cb) {
    apiPost("catalog", "/api/prodcatalog/product/update",
            {{"product_id", productId}, {"product_name", name}, {"price", price}, {"description", description},
             {"product_photos", QJsonArray::fromStringList(photos)}, {"catalog_id", catalogId},
             {"currency_unit", QStringLiteral("₫")},
             {"create_time", createTime > 0 ? createTime : QDateTime::currentMSecsSinceEpoch()}},
            std::move(cb));
}

void ZaloSession::deleteProductCatalog(const QString& catalogId, const QStringList& productIds, Callback cb) {
    apiPost("catalog", "/api/prodcatalog/product/mdelete",
            {{"product_ids", QJsonArray::fromStringList(productIds)}, {"catalog_id", catalogId}},
            std::move(cb));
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

void ZaloSession::setGroupDeputy(const QString& groupId, const QString& memberId, bool add, Callback cb) {
    QJsonObject params{{"grid", groupId}, {"imei", m_imei}};
    params.insert("members", QJsonArray{memberId});
    apiGet("group", add ? "/api/group/admins/add" : "/api/group/admins/remove", params, cb);
}

void ZaloSession::changeGroupOwner(const QString& groupId, const QString& memberId, Callback cb) {
    apiGet("group", "/api/group/change-owner",
           {{"grid", groupId}, {"newAdminId", memberId}, {"imei", m_imei}, {"language", m_language}}, cb);
}

void ZaloSession::disperseGroup(const QString& groupId, Callback cb) {
    apiPost("group", "/api/group/disperse", {{"grid", groupId}, {"imei", m_imei}}, cb);
}

void ZaloSession::fetchGroupLink(const QString& groupId, Callback cb) {
    apiGet("group", "/api/group/link/detail", {{"grid", groupId}, {"imei", m_imei}}, cb);
}

void ZaloSession::newGroupLink(const QString& groupId, Callback cb) {
    apiGet("group", "/api/group/link/new", {{"grid", groupId}, {"imei", m_imei}}, cb);
}

void ZaloSession::disableGroupLink(const QString& groupId, Callback cb) {
    apiGet("group", "/api/group/link/disable", {{"grid", groupId}}, cb);
}

void ZaloSession::fetchGroupLinkInfo(const QString& link, int memberPage, Callback cb) {
    apiGet("group", "/api/group/link/ginfo",
           {{"link", link}, {"avatar_size", 120}, {"member_avatar_size", 120}, {"mpage", qMax(1, memberPage)}}, cb);
}

void ZaloSession::joinGroupLink(const QString& link, Callback cb) {
    apiGet("group", "/api/group/link/join", {{"link", link}, {"clientLang", m_language}}, cb);
}

void ZaloSession::fetchPendingMembers(const QString& groupId, Callback cb) {
    apiGet("group", "/api/group/pending-mems/list", {{"grid", groupId}, {"imei", m_imei}}, cb);
}

void ZaloSession::reviewPendingMembers(const QString& groupId, const QStringList& memberIds, bool approve,
                                       Callback cb) {
    apiGet("group", "/api/group/pending-mems/review",
           {{"grid", groupId}, {"members", QJsonArray::fromStringList(memberIds)}, {"isApprove", approve ? 1 : 0}},
           cb);
}

void ZaloSession::updateGroupSettings(const QString& groupId, const QJsonObject& setting, Callback cb) {
    static const char* const kKeys[] = {"blockName", "signAdminMsg", "setTopicOnly", "enableMsgHistory",
                                        "joinAppr", "lockCreatePost", "lockCreatePoll", "lockSendMsg",
                                        "lockViewMember", "bannFeature", "dirtyMedia", "banDuration"};
    QJsonObject params;
    for (const char* key : kKeys) params.insert(key, setting.value(key).toInt());
    params.insert("blocked_members", QJsonArray{});
    params.insert("grid", groupId);
    params.insert("imei", m_imei);
    apiGet("group", "/api/group/setting/update", params, cb);
}

void ZaloSession::fetchBlockedMembers(const QString& groupId, int page, int count, Callback cb) {
    apiGet("group", "/api/group/blockedmems/list",
           {{"grid", groupId}, {"page", qMax(1, page)}, {"count", qBound(1, count, 200)}, {"imei", m_imei}}, cb);
}

void ZaloSession::setMembersBlocked(const QString& groupId, const QStringList& memberIds, bool blocked, Callback cb) {
    apiGet("group", blocked ? "/api/group/blockedmems/add" : "/api/group/blockedmems/remove",
           {{"grid", groupId}, {"members", QJsonArray::fromStringList(memberIds)}}, cb);
}

void ZaloSession::inviteToGroups(const QString& userId, const QStringList& groupIds, Callback cb) {
    apiGet("group", "/api/group/invite/multi",
           {{"grids", QJsonArray::fromStringList(groupIds)}, {"member", userId}, {"memberType", -1},
            {"srcInteraction", 2}, {"clientLang", m_language}}, cb);
}

void ZaloSession::removeFriendAlias(const QString& friendId, Callback cb) {
    apiGet("alias", "/api/alias/remove", {{"friendId", friendId}}, cb);
}

void ZaloSession::createPoll(const QString& groupId, const QString& question, const QStringList& options,
                             const QVariantMap& settings, Callback cb) {
    QJsonArray optArr;
    for (const QString& opt : options) {
        const QString trimmed = opt.trimmed();
        if (!trimmed.isEmpty()) {
            optArr.append(trimmed);
        }
    }
    const QJsonObject params{
        {"group_id", groupId},
        {"question", question},
        {"options", optArr},
        {"expired_time", settings.value("expiredTime").toLongLong()},
        {"pinAct", settings.value("pinAct").toBool()},
        {"allow_multi_choices", settings.value("allowMultiChoices").toBool()},
        {"allow_add_new_option", settings.value("allowAddNewOption").toBool()},
        {"is_hide_vote_preview", settings.value("hideVotePreview").toBool()},
        {"is_anonymous", settings.value("isAnonymous").toBool()},
        {"poll_type", 0},
        {"src", 1},
        {"imei", m_imei}
    };
    apiPost("group", "/api/poll/create", params, cb);
}

void ZaloSession::votePoll(qint64 pollId, const QList<int>& optionIds, Callback cb) {
    QJsonArray optArr;
    for (int id : optionIds) {
        optArr.append(id);
    }
    const QJsonObject params{
        {"poll_id", pollId},
        {"option_ids", optArr},
        {"imei", m_imei}
    };
    apiGet("group", "/api/poll/vote", params, cb);
}

void ZaloSession::addPollOptions(qint64 pollId, const QJsonArray& newOptions, const QList<int>& votedOptionIds, Callback cb) {
    QJsonArray votedArr;
    for (int id : votedOptionIds) votedArr.append(id);
    const QJsonObject params{
        {"poll_id", pollId},
        {"new_options", compactJsonArray(newOptions)},
        {"voted_option_ids", votedArr},
    };
    apiGet("group", "/api/poll/option/add", params, cb);
}

void ZaloSession::sharePoll(qint64 pollId, Callback cb) {
    apiPost("group", "/api/poll/share", {{"poll_id", pollId}, {"imei", m_imei}}, cb);
}

void ZaloSession::lockPoll(qint64 pollId, Callback cb) {
    const QJsonObject params{
        {"poll_id", pollId},
        {"imei", m_imei}
    };
    apiPost("group", "/api/poll/end", params, cb);
}

void ZaloSession::changeGroupName(const QString& groupId, const QString& newName, Callback cb) {
    const QJsonObject params{
        {"grid", groupId},
        {"gname", newName.isEmpty() ? QString::number(QDateTime::currentMSecsSinceEpoch()) : newName},
        {"imei", m_imei}
    };
    apiPost("group", "/api/group/updateinfo", params, cb);
}

void ZaloSession::addUserToGroup(const QString& groupId, const QStringList& memberIds, Callback cb) {
    QJsonArray memberArr;
    QJsonArray memberTypes;
    for (const QString& m : memberIds) {
        memberArr.append(m);
        memberTypes.append(-1);
    }
    const QJsonObject params{
        {"grid", groupId},
        {"members", memberArr},
        {"memberTypes", memberTypes},
        {"imei", m_imei},
        {"clientLang", m_language}
    };
    apiPost("group", "/api/group/invite/v2", params, cb);
}

void ZaloSession::removeUserFromGroup(const QString& groupId, const QString& memberId, Callback cb) {
    const QJsonObject params{
        {"grid", groupId},
        {"members", QJsonArray{memberId}},
        {"imei", m_imei}
    };
    apiPost("group", "/api/group/kickout", params, cb);
}

void ZaloSession::leaveGroup(const QString& groupId, bool silent, Callback cb) {
    const QJsonObject params{
        {"grids", QJsonArray{groupId}},
        {"imei", m_imei},
        {"silent", silent ? 1 : 0},
        {"language", m_language}
    };
    apiPost("group", "/api/group/leave", params, cb);
}

void ZaloSession::changeFriendAlias(const QString& friendId, const QString& alias, Callback cb) {
    const QJsonObject params{
        {"friendId", friendId},
        {"alias", alias},
        {"imei", m_imei}
    };
    apiGet("alias", "/api/alias/update", params, cb);
}

void ZaloSession::sendContactCard(const QString& threadId, bool isGroup, const QString& contactId,
                                 const QString& qrCodeUrl, const QString& phone, const QString& cliMsgId, Callback cb) {
    QJsonObject msgInfo{{"contactUid", contactId}, {"qrCodeUrl", qrCodeUrl}};
    if (!phone.isEmpty()) msgInfo.insert("phone", phone);
    QJsonObject params{{"ttl", 0},
                       {"msgType", 6},
                       {"clientId", cliMsgId.isEmpty() ? QString::number(QDateTime::currentMSecsSinceEpoch()) : cliMsgId},
                       {"msgInfo", compactJson(msgInfo)}};
    if (isGroup) {
        params["grid"] = threadId;
        params["visibility"] = 0;
        apiPost("file", "/api/group/forward", params, cb);
    } else {
        params["toId"] = threadId;
        params["imei"] = m_imei;
        apiPost("file", "/api/message/forward", params, cb);
    }
}

void ZaloSession::fetchUserQr(const QStringList& userIds, Callback cb) {
    apiPost("friend", "/api/friend/mget-qr", {{"fids", QJsonArray::fromStringList(userIds)}}, cb);
}

void ZaloSession::updateLabels(const QJsonArray& labelData, qint64 version, Callback cb) {
    apiPost("label", "/api/convlabel/update",
            {{"labelData", QString::fromUtf8(QJsonDocument(labelData).toJson(QJsonDocument::Compact))},
             {"version", version},
             {"imei", m_imei}},
            cb);
}

int ZaloSession::clientMessageType(const QString& msgType) {
    static const QHash<QString, int> kClientTypes{
        {"webchat", 1}, {"chat.voice", 31}, {"chat.photo", 32}, {"chat.sticker", 36}, {"chat.doodle", 37},
        {"chat.recommended", 38}, {"chat.link", 38}, {"chat.video.msg", 44}, {"share.file", 46},
        {"chat.gif", 49}, {"chat.location.new", 43},
    };
    return kClientTypes.value(msgType, 1);
}

void ZaloSession::fetchGroupPins(const QString& groupId, qint64 boardVersion, Callback cb) {
    apiGet("group_board", "/api/board/pin/list", {{"groupId", groupId}, {"boardVersion", boardVersion}, {"imei", m_imei}}, cb);
}

void ZaloSession::createGroupPin(const QString& groupId, const QJsonObject& topic, Callback cb) {
    QJsonObject params{{"grid", groupId},
                       {"type", topic.value("type").toInt(2)},
                       {"color", topic.value("color").toInt(-16777216)},
                       {"emoji", topic.value("emoji").toString()},
                       {"startTime", -1},
                       {"duration", -1},
                       {"params", compactJson(topic.value("params").toObject())},
                       {"pinAct", 1},
                       {"repeat", 0},
                       {"src", -1},
                       {"imei", m_imei}};
    apiPost("group_board", "/api/board/topic/createv2", params, cb);
}

void ZaloSession::createReminder(const QString& threadId, bool isGroup, const QString& title, const QString& emoji,
                                 qint64 startTime, int repeat, Callback cb) {
    const QString glyph = emoji.isEmpty() ? QStringLiteral("⏰") : emoji;
    const qint64 when = startTime > 0 ? startTime : QDateTime::currentMSecsSinceEpoch();
    if (isGroup) {
        QJsonObject params{{"grid", threadId}, {"type", 0}, {"color", -16245706}, {"emoji", glyph},
                           {"startTime", when}, {"duration", -1},
                           {"params", compactJson(QJsonObject{{"title", title}})},
                           {"repeat", repeat}, {"src", 1}, {"imei", m_imei}, {"pinAct", 0}};
        apiPost("group_board", "/api/board/topic/createv2", params, cb);
        return;
    }
    const QJsonObject objectData{{"toUid", threadId}, {"type", 0}, {"color", -16245706}, {"emoji", glyph},
                                 {"startTime", when}, {"duration", -1},
                                 {"params", QJsonObject{{"title", title}}}, {"needPin", false},
                                 {"repeat", repeat}, {"creatorUid", m_uid}, {"src", 1}};
    apiPost("group_board", "/api/board/oneone/create",
            {{"objectData", compactJson(objectData)}, {"imei", m_imei}}, cb);
}

void ZaloSession::listReminders(const QString& threadId, bool isGroup, Callback cb) {
    const QJsonObject objectData = isGroup
        ? QJsonObject{{"group_id", threadId}, {"board_type", 1}, {"page", 1}, {"count", 20}, {"last_id", 0}, {"last_type", 0}}
        : QJsonObject{{"uid", threadId}, {"board_type", 1}, {"page", 1}, {"count", 20}, {"last_id", 0}, {"last_type", 0}};
    QJsonObject params{{"objectData", compactJson(objectData)}};
    if (isGroup) params.insert("imei", m_imei);
    apiGet("group_board", isGroup ? "/api/board/listReminder" : "/api/board/oneone/list", params, cb, true);
}

void ZaloSession::removeReminder(const QString& threadId, bool isGroup, const QString& reminderId, Callback cb) {
    if (isGroup) {
        apiPost("group_board", "/api/board/topic/remove",
                {{"grid", threadId}, {"topicId", reminderId}, {"imei", m_imei}}, cb);
        return;
    }
    apiPost("group_board", "/api/board/oneone/remove", {{"uid", threadId}, {"reminderId", reminderId}}, cb);
}

void ZaloSession::createNote(const QString& groupId, const QString& title, bool pin, Callback cb) {
    QJsonObject params{{"grid", groupId}, {"type", 0}, {"color", -16777216}, {"emoji", QString()},
                       {"startTime", -1}, {"duration", -1},
                       {"params", compactJson(QJsonObject{{"title", title}})},
                       {"repeat", 0}, {"src", 1}, {"imei", m_imei}, {"pinAct", pin ? 1 : 0}};
    apiPost("group_board", "/api/board/topic/createv2", params, cb);
}

void ZaloSession::unpinGroupPins(const QString& groupId, const QJsonArray& topics, qint64 boardVersion, Callback cb) {
    if (topics.size() == 1) {
        apiGet("group_board", "/api/board/unpinv2",
               {{"grid", groupId}, {"imei", m_imei}, {"topic", topics.first()}, {"boardVersion", boardVersion}}, cb);
    } else {
        apiGet("group_board", "/api/board/multi_unpin", {{"grid", groupId}, {"topics", topics}, {"boardVersion", boardVersion}}, cb);
    }
}

void ZaloSession::reorderGroupPins(const QString& groupId, const QJsonArray& topics, qint64 boardVersion, Callback cb) {
    apiPost("group_board", "/api/board/pin/update", {{"groupId", groupId}, {"topics", topics}, {"boardVersion", boardVersion}}, cb);
}

void ZaloSession::fetchFriendPins(const QString& userId, qint64 version, Callback cb) {
    apiGet("friend_board", "/api/friendboard/list", {{"conversationId", userId}, {"version", version}, {"imei", m_imei}}, cb);
}

void ZaloSession::createFriendPin(const QString& userId, const QJsonObject& topic, qint64 version, Callback cb) {
    QJsonObject t = topic;
    t.insert("params", compactJson(topic.value("params").toObject()));
    t.insert("src", -1);
    t.insert("pinAct", 1);
    apiGet("friend_board", "/api/friendboard/create",
           {{"conversationId", userId}, {"topic", t}, {"version", version}, {"lang", m_language}}, cb);
}

void ZaloSession::unpinFriendPins(const QString& userId, const QJsonArray& topics, qint64 version, Callback cb) {
    apiGet("friend_board", "/api/friendboard/multi_unpin",
           {{"conversationId", userId}, {"topics", topics}, {"version", version}, {"lang", m_language}}, cb);
}

void ZaloSession::reorderFriendPins(const QString& userId, const QJsonArray& topics, qint64 version, Callback cb) {
    apiGet("friend_board", "/api/friendboard/reorder",
           {{"conversationId", userId}, {"topics", topics}, {"version", version}, {"lang", m_language}}, cb);
}

void ZaloSession::updateProfile(const QString& name, int gender, const QString& dob, Callback cb) {
    const QJsonObject profileObj{
        {"name", name},
        {"gender", gender},
        {"dob", dob}
    };
    const QJsonObject params{
        {"profile", QString::fromUtf8(QJsonDocument(profileObj).toJson(QJsonDocument::Compact))},
        {"biz", QStringLiteral("{}")},
        {"language", m_language}
    };
    apiPost("profile", "/api/social/profile/update", params, cb);
}

void ZaloSession::updateProfileBio(const QString& status, Callback cb) {
    const QJsonObject params{
        {"status", status}
    };
    apiPost("profile", "/api/social/profile/status", params, cb);
}

void ZaloSession::blockUser(const QString& userId, Callback cb) {
    const QJsonObject params{
        {"fid", userId},
        {"imei", m_imei}
    };
    apiPost("friend", "/api/friend/block", params, cb);
}

void ZaloSession::unblockUser(const QString& userId, Callback cb) {
    const QJsonObject params{
        {"fid", userId},
        {"imei", m_imei}
    };
    apiPost("friend", "/api/friend/unblock", params, cb);
}

void ZaloSession::fetchBlockedUsers(int page, int count, Callback cb) {
    apiGet("friend", "/api/friend/blocklistv2",
           {{"page", qMax(1, page)}, {"count", qBound(1, count, 100)}, {"avatar", 75}}, cb);
}

void ZaloSession::removeFriend(const QString& userId, Callback cb) {
    const QJsonObject params{
        {"fid", userId},
        {"imei", m_imei}
    };
    apiPost("friend", "/api/friend/remove", params, cb);
}

void ZaloSession::fetchGroupInviteBoxList(int page, int invPerPage, Callback cb) {
    QJsonObject params{
        {"mpage", 1},
        {"page", page},
        {"invPerPage", invPerPage},
        {"mcount", 10},
        {"lastGroupId", QJsonValue()},
        {"avatar_size", 120},
        {"member_avatar_size", 120},
    };
    apiGet("group", "/api/group/inv-box/list", params, cb);
}

void ZaloSession::joinGroupInviteBox(const QString& groupId, Callback cb) {
    apiGet("group", "/api/group/inv-box/join", QJsonObject{
        {"grid", groupId},
        {"lang", "vi"},
    }, cb);
}

void ZaloSession::deleteGroupInviteBox(const QStringList& groupIds, bool blockFuture, Callback cb) {
    QJsonArray inv;
    for (const QString& gid : groupIds) {
        inv.append(QJsonObject{{"grid", gid}});
    }
    apiGet("group", "/api/group/inv-box/mdel-inv", QJsonObject{
        {"invitations", QString::fromUtf8(QJsonDocument(inv).toJson(QJsonDocument::Compact))},
        {"block", blockFuture ? 1 : 0},
    }, cb);
}

void ZaloSession::fetchRelatedFriendGroups(const QStringList& friendIds, Callback cb) {
    QJsonArray ids;
    for (const QString& fid : friendIds) ids.append(fid);
    apiPost("friend", "/api/friend/group/related", QJsonObject{
        {"friend_ids", QString::fromUtf8(QJsonDocument(ids).toJson(QJsonDocument::Compact))},
        {"imei", m_imei},
    }, cb);
}

void ZaloSession::fetchLinkedDevices(Callback cb) {
    apiGet("aext", "/api/devices/linked", QJsonObject{{"imei", m_imei}}, cb);
}

void ZaloSession::scanUrl(const QString& url, Callback cb) {
    apiPost("file", "/api/message/scanurl", QJsonObject{{"url", url}}, cb);
}

void ZaloSession::sendReport(const QString& threadId, bool isGroup, int reason, const QString& content, Callback cb) {
    if (isGroup) {
        QJsonObject params{
            {"uidTo", threadId},
            {"type", 14},
            {"reason", reason},
            {"content", reason == 0 ? content : QString()},
            {"imei", m_imei},
        };
        apiPost("profile", "/api/social/profile/reportabuse", params, cb);
    } else {
        QJsonObject params{
            {"idTo", threadId},
            {"objId", QStringLiteral("person.profile")},
            {"reason", QString::number(reason)},
            {"imei", m_imei},
        };
        if (reason == 0 && !content.isEmpty()) params["content"] = content;
        apiPost("profile", "/api/report/abuse-v2", params, cb);
    }
}

void ZaloSession::fetchCloseFriends(Callback cb) {
    apiGet("profile", "/api/social/friend/getclosedfriends", QJsonObject{}, cb);
}

void ZaloSession::upgradeGroupToCommunity(const QString& groupId, Callback cb) {
    apiGet("group", "/api/group/upgrade/community", QJsonObject{
        {"grId", groupId},
        {"language", "vi"},
    }, cb);
}

void ZaloSession::fetchBankList(Callback cb) {
    apiGet("zimsg", "/api/transfer/conf", QJsonObject{}, cb);
}

void ZaloSession::fetchBankAccounts(int page, int limit, Callback cb) {
    apiGet("zimsg", "/api/transfer/list", QJsonObject{
        {"page", page},
        {"limit", limit},
    }, cb);
}

void ZaloSession::createBankAccount(int binBank, const QString& numAccBank, const QString& nameAccBank, Callback cb) {
    apiPost("zimsg", "/api/transfer/create", QJsonObject{
        {"bin", binBank},
        {"bank_number", numAccBank},
        {"holder_name", nameAccBank.trimmed().toUpper()},
        {"language", "vi"},
    }, cb);
}

void ZaloSession::updateBankAccount(int accountId, int binBank, const QString& numAccBank, const QString& nameAccBank, Callback cb) {
    apiPost("zimsg", "/api/transfer/update", QJsonObject{
        {"account_id", accountId},
        {"bin", binBank},
        {"bank_number", numAccBank},
        {"holder_name", nameAccBank.trimmed().toUpper()},
        {"language", "vi"},
    }, cb);
}

void ZaloSession::deleteBankAccount(int accountId, bool isDefault, Callback cb) {
    apiPost("zimsg", "/api/transfer/delete", QJsonObject{
        {"account_id", accountId},
        {"is_default", isDefault},
        {"language", "vi"},
    }, cb);
}

void ZaloSession::sendBankCard(const QString& threadId, bool isGroup, int binBank, const QString& numAccBank,
                               const QString& nameAccBank, Callback cb, const QString& cliMsgId) {
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    apiPost("zimsg", "/api/transfer/card", QJsonObject{
        {"binBank", binBank},
        {"numAccBank", numAccBank},
        {"nameAccBank", nameAccBank.trimmed().isEmpty() ? QStringLiteral("---") : nameAccBank.trimmed().toUpper()},
        {"cliMsgId", cliMsgId.isEmpty() ? QString::number(now) : cliMsgId},
        {"tsMsg", now},
        {"destUid", threadId},
        {"destType", isGroup ? 1 : 0},
    }, cb);
}

void ZaloSession::fetchMediaStorePreview(const QString& threadId, bool isSendToMe, int limit, Callback cb) {
    QJsonObject params{{"limit", qBound(1, limit, 100)}};
    if (!isSendToMe) {
        params["group_id"] = threadId;
        params["imei"] = m_imei;
    }
    apiPost(isSendToMe ? QStringLiteral("media_store_send2me") : QStringLiteral("media_store"),
            isSendToMe ? QStringLiteral("/api/media/oneone/preview?") : QStringLiteral("/api/mediastore/preview?"),
            params, cb, {{"__params_in_query", "1"}});
}

}
