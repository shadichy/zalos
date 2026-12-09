#include "epoch_time.h"
#include "zalo_client_internal.h"
#include "bank_catalog.h"
#include "platform/app_settings.h"
#ifdef ZALOS_PLATFORM_ANDROID
#include "platform/android/android_bridge.h"
#endif
#include "json_view.h"
#include "guarded_network_access_manager.h"

#include <QCoreApplication>
#include <QFile>
#include <QPointer>
#include <QImage>
#include <QImageReader>
#include <QThreadPool>
#include <QUuid>

#include <functional>

namespace Zalos::Core::Network {

using namespace Detail;

namespace {

constexpr qint64 kReadPointMaxWaitMs = 15000;

}


QString ZaloClient::quotePreviewText(const QJsonObject& quote) const {
    const QString type = quoteTypeOf(quote);
    const QJsonValue msgVal = quote.value(QLatin1String("msg"));
    const QString msgRaw = msgVal.isString() ? msgVal.toString().trimmed() : QString();
    QJsonObject meta = parseNestedJsonObject(quote.value(QLatin1String("attach")));
    if (meta.isEmpty()) meta = msgVal.isObject() ? msgVal.toObject() : parseNestedJsonObject(msgVal);
    const QJsonObject params = parseNestedJsonObject(meta.value(QLatin1String("params")));
    const QString msgText = cleanQuoteText(msgRaw);
    const QString action = meta.value(QLatin1String("action")).toString().toLower();
    const QString href = pickString(meta, {"href", "hdUrl", "oriUrl", "normalUrl", "url"});
    const QString title = pickString(meta, {"fileName", "name", "title"});
    const QString desc = pickString(meta, {"description", "caption", "desc"});
    auto withDetail = [](const QString& label, const QString& detail) {
        return detail.isEmpty() ? label : label + QLatin1Char(' ') + detail;
    };

    if ((type == QLatin1String("chat.text") || type == QLatin1String("webchat")) && !msgText.isEmpty()) return msgText;
    if (type == QLatin1String("chat.undo") || type == QLatin1String("undo")) return L("[Tin nhắn đã thu hồi]", "[Recalled message]");
    if (type == QLatin1String("chat.sticker") || type == QLatin1String("sticker") || action == QLatin1String("recommened.stickerset")
        || (meta.contains(QLatin1String("catId")) && meta.contains(QLatin1String("id")) && !meta.contains(QLatin1String("href"))))
        return L("[Nhãn dán]", "[Sticker]");
    if (type == QLatin1String("chat.voice") || type == QLatin1String("voice") || params.contains(QLatin1String("m4a"))
        || params.contains(QLatin1String("waveform")))
        return L("[Tin nhắn thoại]", "[Voice message]");
    if (type == QLatin1String("chat.video") || type == QLatin1String("chat.video.msg") || type == QLatin1String("video")
        || params.contains(QLatin1String("video_width")) || meta.contains(QLatin1String("videoUrl"))
        || isVideoUrl(href) || isVideoUrl(msgRaw))
        return withDetail(L("[Video]", "[Video]"), firstNonEmpty({quoteCaption(msgRaw), quoteCaption(desc)}));
    if (type == QLatin1String("chat.contact") || type == QLatin1String("contact")) {
        if (action == QLatin1String("recommened.misscall")) return L("[Cuộc gọi nhỡ]", "[Missed call]");
        if (action.startsWith(QLatin1String("recommened.calling")) || action.startsWith(QLatin1String("recommened.receivecall"))
            || action.startsWith(QLatin1String("recommened.calltime")))
            return L("[Cuộc gọi]", "[Call]");
        if (action == QLatin1String("recommened.link"))
            return firstNonEmpty({msgText, cleanQuoteText(title), cleanQuoteText(desc)}).isEmpty()
                       ? L("[Liên kết]", "[Link]") : firstNonEmpty({msgText, cleanQuoteText(title), cleanQuoteText(desc)});
        return withDetail(L("[Danh thiếp]", "[Contact card]"), firstNonEmpty({quoteCaption(msgRaw), quoteCaption(title)}));
    }
    if (type.startsWith(QLatin1String("chat.location")) || type == QLatin1String("location"))
        return withDetail(L("[Vị trí]", "[Location]"), firstNonEmpty({quoteCaption(msgRaw), quoteCaption(title), quoteCaption(desc)}));
    const bool photoType = type == QLatin1String("chat.photo") || type == QLatin1String("photo") || type == QLatin1String("chat.doodle")
                           || type == QLatin1String("chat.gif") || type == QLatin1String("gif");
    const bool fileMeta = meta.contains(QLatin1String("fileName")) || meta.contains(QLatin1String("fileExt"))
                          || meta.contains(QLatin1String("fileSize")) || params.contains(QLatin1String("fileName"))
                          || params.contains(QLatin1String("fileExt")) || params.contains(QLatin1String("fileSize"));
    if (type == QLatin1String("chat.file") || type == QLatin1String("file") || type == QLatin1String("share.file") || (!photoType && fileMeta)) {
        if (msgText.startsWith(L("[Tập tin]", "[File]"))) return msgText;
        const QString name = firstNonEmpty({meta.value(QLatin1String("fileName")).toString(), params.value(QLatin1String("fileName")).toString(),
                                            meta.value(QLatin1String("title")).toString(), params.value(QLatin1String("mediaTitle")).toString()});
        return withDetail(L("[Tập tin]", "[File]"), isWebUrl(name) ? QString() : name);
    }
    if (photoType || isImageUrlOrName(msgRaw) || (msgText.isEmpty() && isImageUrlOrName(href)))
        return withDetail(L("[Hình ảnh]", "[Photo]"), firstNonEmpty({quoteCaption(msgRaw), quoteCaption(desc)}));
    if (type == QLatin1String("chat.link") || type == QLatin1String("chat.recommended")) {
        const QString text = firstNonEmpty({msgText, cleanQuoteText(title), cleanQuoteText(href)});
        return text.isEmpty() ? L("[Liên kết]", "[Link]") : text;
    }
    if (!msgText.isEmpty()) return msgText;
    if (!cleanQuoteText(title).isEmpty()) return cleanQuoteText(title);
    return meta.isEmpty() && quote.value(QLatin1String("attach")).toString().isEmpty() ? L("[Tin nhắn]", "[Message]")
                                                                                     : L("[Tệp đính kèm]", "[Attachment]");
}

void ZaloClient::callLogItem(const QJsonObject& obj, bool missed, Models::MessageItem* item, QString* label) const {
    const QJsonObject params = parseNestedJsonObject(obj.value(QLatin1String("params")));
    const int ct = params.contains("calltype") ? params.value("calltype").toInt() : params.value("callType").toInt();
    const bool video = (ct == 1 || ct == 3 || ct == 6 || params.value("video").toBool() || params.value("isVideo").toBool());
    const bool hasCallerFlag = params.contains("isCaller") || params.contains("is_caller");
    const bool outgoing = hasCallerFlag
        ? (params.value("isCaller").toInt() == 1 || params.value("is_caller").toBool())
        : (jsonStringIs(obj.value("action"), QLatin1StringView("recommened.calling")));
    const int seconds = params.contains("duration") ? params.value("duration").toInt()
                                                    : obj.value("duration").toInt();
    item->messageType = QStringLiteral("call");
    if (missed) {
        if (outgoing) {
            item->text = seconds == 0
                ? (video ? L("Cuộc gọi video đi đã hủy", "Canceled outgoing video call")
                         : L("Cuộc gọi thoại đi đã hủy", "Canceled outgoing voice call"))
                : (video ? L("Cuộc gọi video đi không được trả lời", "Unanswered outgoing video call")
                         : L("Cuộc gọi thoại đi không được trả lời", "Unanswered outgoing voice call"));
        } else {
            item->text = video ? L("Cuộc gọi video nhỡ", "Missed video call")
                               : L("Cuộc gọi thoại nhỡ", "Missed voice call");
        }
    } else {
        item->text = outgoing ? (video ? L("Cuộc gọi video đi", "Outgoing video call") : L("Cuộc gọi thoại đi", "Outgoing voice call"))
                              : (video ? L("Cuộc gọi video đến", "Incoming video call") : L("Cuộc gọi thoại đến", "Incoming voice call"));
    }
    QString duration;
    if (!missed && seconds > 0) {
        duration = seconds >= 60 ? L("%1 phút %2 giây", "%1 min %2 s").arg(seconds / 60).arg(seconds % 60)
                                 : L("%1 giây", "%1 s").arg(seconds);
    }
    item->extra = {{"video", video}, {"missed", missed}, {"outgoing", outgoing}, {"seconds", seconds},
                   {"duration", duration}};
    *label = "[" + item->text + "]";
}

Models::MessageItem ZaloClient::toMessageItem(const QJsonObject& msg, bool isGroup, QString* threadId, QString* preview) const {
    Models::MessageItem item;
    const QString uidFrom = idOf(msg.value("uidFrom"));
    const QString idTo = idOf(msg.value("idTo"));
    const bool isSelf = uidFrom == "0" || (!m_myUid.isEmpty() && uidFrom == m_myUid);
    *threadId = isGroup ? idTo : (isSelf ? idTo : uidFrom);

    item.id = idOf(msg.value("msgId"));
    item.cliMsgId = idOf(msg.value("cliMsgId"));
    if (item.id.isEmpty()) item.id = item.cliMsgId;
    const QJsonObject quote = msg.value("quote").toObject();
    if (!quote.isEmpty()) {
        item.quoteMsgId = idOf(quote.value("globalMsgId"));
        if (item.quoteMsgId.isEmpty() || item.quoteMsgId == QLatin1String("0")) {
            item.quoteMsgId = idOf(quote.value("msgId"));
        }
        if (item.quoteMsgId.isEmpty() || item.quoteMsgId == QLatin1String("0")) {
            item.quoteMsgId = idOf(quote.value("cliMsgId"));
        }
        const QString owner = idOf(quote.value("ownerId"));
        QString qSender;
        if (!m_myUid.isEmpty() && owner == m_myUid) {
            qSender = L("Bạn", "You");
        } else {
            qSender = displayNameOf(owner);
            if (qSender.isEmpty()) qSender = quote.value("fromD").toString();
        }
        item.quoteSender = qSender;
        item.quoteText = quotePreviewText(quote);
        if ((item.quoteText == L("[Tin nhắn]", "[Message]") || item.quoteText == L("[Tệp đính kèm]", "[Attachment]"))
            && !item.quoteMsgId.isEmpty()) {
            const Models::MessageItem original = m_messageModel->message(*threadId, item.quoteMsgId);
            if (!original.id.isEmpty() && !original.isRecalled) {
                if (original.messageType == QLatin1String("image")) item.quoteText = L("[Hình ảnh]", "[Photo]");
                else if (original.messageType == QLatin1String("video")) item.quoteText = L("[Video]", "[Video]");
                else if (original.messageType == QLatin1String("voice")) item.quoteText = L("[Tin nhắn thoại]", "[Voice message]");
                else if (original.messageType == QLatin1String("sticker")) item.quoteText = L("[Nhãn dán]", "[Sticker]");
                else if (original.messageType == QLatin1String("file")) item.quoteText = L("[Tập tin] ", "[File] ") + original.text;
                else if (!original.text.trimmed().isEmpty()) item.quoteText = original.text.trimmed();
            }
        }
    }
    {
        int urgency = msg.value("urgency").toVariant().toInt();
        if (urgency == 0) urgency = parseNestedJsonObject(msg.value("metaData")).value("urgency").toVariant().toInt();
        if (urgency == 0) urgency = parseNestedJsonObject(msg.value("propertyExt")).value("urgency").toVariant().toInt();
        if (urgency == 1 || urgency == 2) item.extra.insert(QStringLiteral("urgency"), urgency);
    }
    item.ts = msg.value("ts").toVariant().toLongLong();
    item.timeStr = item.ts >= kMinPlausibleEpochMs ? QDateTime::fromMSecsSinceEpoch(item.ts).toString("HH:mm") : QString();
    item.isMine = isSelf;
    item.status = isSelf ? QStringLiteral("sent") : QString();
    item.senderId = isSelf ? m_myUid : uidFrom;
    const Profile sender = m_users.value(item.senderId);
    if (!isSelf) {
        const QString alias = m_aliases.value(item.senderId);
        const QString dName = msg.value("dName").toString();
        if (!alias.isEmpty()) item.senderName = alias;
        else if (!m_users.contains(item.senderId) || (!dName.isEmpty() && dName != sender.name)) item.senderName = dName.isEmpty() ? sender.name : dName;
        if (!m_users.contains(item.senderId)) item.senderAvatar = sender.avatar;
    }

    const QString type = msg.value("msgType").toString();
    QJsonValue content = msg.value("content");
    if (content.isString() && !type.isEmpty()) {
        const QString trimmed = content.toString().trimmed();
        if (trimmed.startsWith(QLatin1Char('{')) || trimmed.startsWith(QLatin1Char('['))) {
            const QJsonDocument doc = QJsonDocument::fromJson(trimmed.toUtf8());
            if (type != QLatin1String("webchat")) {
                if (doc.isObject()) content = doc.object();
                else if (doc.isArray()) content = doc.array();
            } else if (doc.isObject() && jsonStringIs(doc.object().value(QLatin1String("action")), QLatin1StringView("msginfo.actionlist"))) {
                content = doc.object();
            }
        }
    }
    const QJsonObject obj = content.toObject();
    const QJsonObject objParams = obj.isEmpty() ? QJsonObject() : parseNestedJsonObject(obj.value(QLatin1String("params")));
    QString label;

    if (content.isString()) {
        item.text = content.toString();
        label = item.text;
        if (!msg.contains(QLatin1String("quote")) && isFriendSystemNoticeText(item.text)) {
            item.messageType = QStringLiteral("system");
        }
        for (const char* key : {"textProperties", "params", "propertyExt"}) {
            const QJsonObject props = parseNestedJsonObject(msg.value(QLatin1String(key)));
            QVariantList styles;
            for (const QJsonValue& v : props.value("styles").toArray()) {
                const QJsonObject o = v.toObject();
                const int start = o.value("start").toInt(-1);
                const int len = o.value("len").toInt();
                if (start < 0 || len <= 0 || start + len > item.text.size()) continue;
                styles.append(QVariantMap{{"start", start}, {"len", len}, {"st", o.value("st").toString()}});
            }
            if (!styles.isEmpty()) {
                item.extra.insert("styles", styles);
                break;
            }
        }
    } else if (!obj.isEmpty() && jsonStringIs(obj.value("action"), QLatin1StringView("msginfo.actionlist"))) {
        item.messageType = QStringLiteral("system");
        const QJsonObject msgMap = objParams.value(QLatin1String("msg")).toObject().isEmpty()
            ? objParams.value(QLatin1String("customMsg")).toObject().value(QLatin1String("msg")).toObject()
            : objParams.value(QLatin1String("msg")).toObject();
        const QString langKey = m_appLanguage == QLatin1String("en") ? QStringLiteral("en") : QStringLiteral("vi");
        QString localized = msgMap.value(langKey).toString();
        if (localized.isEmpty()) localized = msgMap.value(QStringLiteral("vi")).toString(msgMap.value(QStringLiteral("en")).toString());
        if (!localized.isEmpty()) {
            const QJsonArray hl = !objParams.value(QLatin1String("highLightsV2")).toArray().isEmpty()
                ? objParams.value(QLatin1String("highLightsV2")).toArray()
                : (!objParams.value(QLatin1String("highLights")).toArray().isEmpty()
                       ? objParams.value(QLatin1String("highLights")).toArray()
                       : objParams.value(QLatin1String("customMsg")).toObject().value(QLatin1String("highLightsV2")).toArray());
            localized = fillHighlights(localized, hl);
        }
        QString text = localized.trimmed();
        if (text.isEmpty()) text = obj.value(QLatin1String("title")).toString().trimmed();
        if (text.isEmpty()) text = obj.value(QLatin1String("description")).toString().trimmed();
        item.text = displayServerText(localizedServerNotice(text, m_appLanguage == QLatin1String("en")));
        if (item.text.isEmpty()) item.text = L("Thông báo hệ thống", "System notice");
        label = item.text;
    } else if (type == "chat.photo" || type == "chat.gif" || type == "chat.doodle") {
        item.messageType = QStringLiteral("image");
        item.mediaUrl = pickString(obj, {"thumb", "thumbUrl", "hd"});
        item.href = pickString(obj, {"href", "hdUrl", "oriUrl", "normalUrl", "url"});
        if (item.mediaUrl.isEmpty()) item.mediaUrl = item.href;
        if (item.href.isEmpty()) item.href = item.mediaUrl;
        item.text = captionOf(obj);
        storeDeclaredMediaSize(&item, objParams, "width", "height");
        if (const QString layout = objParams.value("group_layout_id").toVariant().toString(); !layout.isEmpty() && layout != QLatin1String("0"))
            item.extra.insert(QStringLiteral("groupLayoutId"), layout);
        if (Offline::ZaloOfflineStore::isAnimatedImageHref(type, item.href))
            item.extra.insert("animatedUrl", item.href);
        label = L("[Hình ảnh]", "[Photo]");
    } else if (type == "share.file") {
        item.messageType = QStringLiteral("file");
        item.mediaUrl = obj.value("href").toString();
        item.href = item.mediaUrl;
        const QJsonObject& params = objParams;
        QString title = obj.value("title").toString().trimmed();
        QString ext = params.value("fileExt").toString().trimmed();
        while (ext.startsWith('.')) ext.remove(0, 1);
        if (title.isEmpty() || title.compare(QLatin1String("renewMedia"), Qt::CaseInsensitive) == 0) {
            const QString urlFile = QUrl(item.href).fileName();
            if (!urlFile.isEmpty() && urlFile.compare(QLatin1String("renewMedia"), Qt::CaseInsensitive) != 0) {
                title = urlFile;
            } else {
                title = QStringLiteral("attachment-%1").arg(item.id.isEmpty() ? QString::number(item.ts) : item.id);
            }
        }
        if (!ext.isEmpty() && !title.endsWith(QLatin1Char('.') + ext, Qt::CaseInsensitive)) {
            title += QLatin1Char('.') + ext;
        }
        item.text = title;
        item.fileSize = params.value("fileSize").toVariant().toLongLong();
        label = L("[Tệp] ", "[File] ") + item.text;
    } else if (type == "chat.sticker") {
        item.messageType = QStringLiteral("sticker");
        const QVariantMap info = m_stickerStore->info(idOf(obj.value("id")));
        if (!info.isEmpty()) {
            item.mediaUrl = info.value("url").toString();
            item.extra.insert("sticker", info);
        }
        label = L("[Sticker]", "[Sticker]");
    } else if (type == "chat.voice") {
        const QJsonObject& params = objParams;
        item.messageType = QStringLiteral("voice");
        item.href = obj.value("href").toString();
        if (item.href.isEmpty()) item.href = params.value("m4a").toString();
        item.fileSize = params.value("fileSize").toVariant().toLongLong();
        item.extra = {{"durationMs", params.value("duration").toVariant().toLongLong()}};
        item.text = L("Tin nhắn thoại", "Voice message");
        label = L("[Tin nhắn thoại]", "[Voice message]");
    } else if (type == "chat.video.msg") {
        item.messageType = QStringLiteral("video");
        item.mediaUrl = obj.value("thumb").toString();
        item.href = obj.value("href").toString();
        item.text = captionOf(obj);
        item.fileSize = objParams.value("fileSize").toVariant().toLongLong();
        storeDeclaredMediaSize(&item, objParams, "video_width", "video_height");
        label = L("[Video]", "[Video]");
    } else if (type == "chat.location.new") {
        const QJsonObject& params = objParams;
        auto field = [&](const char* key) {
            const QString v = params.value(QLatin1String(key)).toVariant().toString();
            return v.isEmpty() ? obj.value(QLatin1String(key)).toVariant().toString() : v;
        };
        bool latOk = false, lngOk = false;
        const double lat = field("latitude").toDouble(&latOk);
        const double lng = field("longitude").toDouble(&lngOk);
        const bool hasCoords = latOk && lngOk && qAbs(lat) <= 90 && qAbs(lng) <= 180 && !(lat == 0 && lng == 0);
        const QString coords = hasCoords ? QStringLiteral("%1, %2").arg(lat, 0, 'f', 6).arg(lng, 0, 'f', 6) : QString();
        const QString title = field("title");
        const QString thumb = field("thumb");
        item.messageType = QStringLiteral("location");
        item.text = !title.isEmpty() ? title : L("Vị trí được chia sẻ", "Shared location");
        if (!thumb.isEmpty()) item.mediaUrl = thumb;
        if (hasCoords) {
            item.href = QStringLiteral("https://www.google.com/maps?q=%1,%2").arg(lat, 0, 'f', 6).arg(lng, 0, 'f', 6);
        } else {
            const QString rawHref = field("href");
            if (!rawHref.isEmpty()) item.href = rawHref;
        }
        item.extra = {{"desc", field("description")},
                      {"coords", coords},
                      {"lat", hasCoords ? lat : 0.0},
                      {"lng", hasCoords ? lng : 0.0},
                      {"hasCoords", hasCoords}};
        label = L("[Vị trí] ", "[Location] ") + item.text;
    } else if (type == "chat.ecard") {
        item.messageType = QStringLiteral("ecard");
        const QJsonObject& params = objParams;
        const QString ecardType = obj.value("type").toVariant().toString();
        QVariantList stickers;
        const QJsonArray actions = params.value("actions").toArray();
        if (!actions.isEmpty()) {
            const QJsonObject data = parseNestedJsonObject(actions.first().toObject().value(QLatin1String("data")));
            for (const QJsonValue& v : data.value("stickerList").toArray()) {
                const QJsonObject s = v.toObject();
                const QString sid = idOf(s.value("id"));
                if (sid.isEmpty()) continue;
                stickers.append(QVariantMap{{"id", sid},
                                            {"cateId", s.value("catId").toVariant().toLongLong()},
                                            {"type", s.value("type").toInt(7)}});
            }
        }
        const QString title = obj.value("title").toString();
        const QString who = resolvedSenderName(item);
        if (ecardType == QLatin1String("1") && !who.isEmpty()) {
            item.text = L("Hôm nay là sinh nhật của %1", "Today is %1's birthday").arg(who);
        } else {
            item.text = title.isEmpty() ? L("Thiệp", "Card") : title;
        }
        const QString desc = obj.value("description").toString();
        item.extra = {{"ecardType", ecardType},
                      {"desc", ecardType == QLatin1String("1") && !stickers.isEmpty()
                                   ? L("Gửi ngay sticker dưới đây thay lời chúc mừng",
                                       "Send one of these stickers as your wishes")
                                   : (desc == title ? QString() : desc)},
                      {"thumb", obj.value("thumb").toString()},
                      {"stickers", stickers}};
        label = L("[Thiệp] ", "[Card] ") + item.text;
    } else if (type == "chat.list.action" && (content.isArray() ? content.toArray().at(0).toObject() : obj)
                                                    .value("href").toString().isEmpty()) {
        const QJsonObject first = content.isArray() ? content.toArray().at(0).toObject() : obj;
        const QString title = first.value("title").toString();
        const QString desc = first.value("description").toString();
        if (isGroup) {
            item.messageType = QStringLiteral("system");
            item.text = !title.isEmpty() ? title : desc;
        } else {
            item.messageType = QStringLiteral("link");
            item.text = !title.isEmpty() ? title : desc;
            item.mediaUrl = first.value("thumb").toString();
            item.extra = {{"desc", desc == item.text ? QString() : desc}, {"domain", QString()}, {"template", true}};
        }
        if (item.text.isEmpty())
            item.text = L("Tin nhắn chưa hỗ trợ hiển thị trên phiên bản hiện tại", "This message isn't supported in the current version");
        label = item.text;
    } else if (type == "chat.list.action") {
        const QJsonArray cards = content.toArray();
        const QJsonObject first = cards.isEmpty() ? obj : cards.first().toObject();
        const QString title = first.value("title").toString();
        const QString href = first.value("href").toString();
        item.messageType = QStringLiteral("link");
        item.href = href;
        item.mediaUrl = first.value("thumb").toString();
        item.text = title.isEmpty() ? href : title;
        const QString desc = first.value("description").toString();
        item.extra = {{"desc", desc == title ? QString() : desc}, {"domain", QUrl(href).host()}, {"template", true}};
        label = L("[Liên kết] ", "[Link] ") + item.text;
    } else if (type == "chat.webcontent" || type == "chat.webcontent.v2") {
        const bool english = m_appLanguage == QLatin1String("en");
        const QString title = displayServerText(localizedServerNotice(obj.value("title").toString(), english));
        const QString href = obj.value("href").toString();
        const QJsonObject& params = objParams;
        const QJsonObject custom = params.value("customMsg").toObject().value("msg").toObject();
        QString localized = custom.value(english ? "en" : "vi").toString();
        if (localized.isEmpty()) localized = custom.value("en").toString();
        if (localized.isEmpty()) localized = custom.value("vi").toString();
        localized = localizedServerNotice(fillHighlights(localized, params.value("customMsg").toObject().value("highLightsV2").toArray()), english);
        const QString templateId = params.value("item").toObject().value("zinstantdata_id").toString();
        const int webType = params.value("type").toVariant().toInt();
        const bool birthday = webType == 11 || templateId == QLatin1String("templateId=14030");
        const bool bankCard = templateId == QLatin1String("templateId=11845")
                              || jsonStringIs(obj.value("action"), QLatin1StringView("zinstant.bankcard"))
                              || jsonStringIs(params.value("action"), QLatin1StringView("zinstant.bankcard"));
        if (bankCard) {
            item.messageType = QStringLiteral("bankcard");
            item.text = !localized.isEmpty() ? localized : (!title.isEmpty() ? title : L("Thông tin chuyển khoản", "Bank transfer details"));
            const QJsonObject rootObj{{"obj", obj}, {"params", params}};
            BankCardFields card = extractBankCardFields(rootObj, item.text);
            if (card.binBank <= 0) {
                const BankCatalog::BankHint named = BankCatalog::bankInText(
                    QString::fromUtf8(QJsonDocument(rootObj).toJson(QJsonDocument::Compact)), m_bankDirectory->banks());
                card.binBank = named.bin;
                if (card.bankName.isEmpty()) card.bankName = named.bankName;
            }
            const QString dataUrl = params.value("item").toObject().value("data_url").toString(obj.value("data_url").toString());
            QString desc = L("Mở Zalo trên điện thoại để xem chi tiết và chuyển khoản",
                             "Open Zalo on your phone to see the details and transfer");
            if (!card.accountNumber.isEmpty() && !card.accountHolder.isEmpty()) {
                desc = card.accountHolder;
            }
            item.extra = {{"desc", desc},
                          {"binBank", card.binBank},
                          {"bankName", card.bankName},
                          {"accountNumber", card.accountNumber},
                          {"accountHolder", card.accountHolder},
                          {"dataUrl", dataUrl}};
            label = card.accountNumber.isEmpty() ? item.text
                    : (card.bankName.isEmpty() ? card.accountNumber : card.bankName + QStringLiteral(" · ") + card.accountNumber);
        } else if (birthday) {
            item.messageType = QStringLiteral("ecard");
            const QString who = resolvedSenderName(item);
            item.text = !localized.isEmpty() ? localized
                      : (!who.isEmpty() ? L("Hôm nay là sinh nhật của %1", "Today is %1's birthday").arg(who)
                                        : (title.isEmpty() ? L("Sinh nhật", "Birthday") : title));
            item.extra = {{"ecardType", QStringLiteral("1")},
                          {"desc", L("Gửi ngay sticker dưới đây thay lời chúc mừng", "Send one of these stickers as your wishes")},
                          {"thumb", QString()},
                          {"stickers", QVariantList{}},
                          {"suggestStickers", true}};
            label = L("[Sinh nhật] ", "[Birthday] ") + item.text;
        } else if (!localized.isEmpty() && !isGroup && webType != 9
                   && !isFriendSystemNoticeText(localized)
                   && params.value("customMsg").toObject().value("highLightsV2").toArray().isEmpty()
                   && templateId != QLatin1String("templateId=11366") && templateId != QLatin1String("templateId=10709")
                   && templateId != QLatin1String("templateId=10667")) {
            const QString body = localized.trimmed();
            const qsizetype cut = body.indexOf(QLatin1Char('\n'));
            item.messageType = QStringLiteral("link");
            item.text = cut > 0 ? body.left(cut).trimmed() : body;
            item.mediaUrl = obj.value("thumb").toString();
            QString buttonLabel = params.value("actionTitle").toString();
            QString buttonUrl = href;
            for (const QJsonValue& a : params.value("actions").toArray()) {
                const QJsonObject act = a.toObject();
                const QString at = act.value("actionTitle").toString(act.value("title").toString());
                const QString au = act.value("actionUrl").toString(act.value("href").toString());
                if (!at.isEmpty()) { buttonLabel = at; if (!au.isEmpty()) buttonUrl = au; break; }
            }
            if (buttonUrl.isEmpty() && !href.isEmpty()) buttonUrl = href;
            item.href = buttonUrl;
            item.extra = {{"desc", cut > 0 ? body.mid(cut + 1).trimmed() : QString()},
                          {"domain", buttonUrl.isEmpty() ? QString() : QUrl(buttonUrl).host()},
                          {"actionLabel", buttonLabel},
                          {"template", true}};
            label = item.text;
        } else if (!localized.isEmpty()) {
            item.messageType = QStringLiteral("system");
            item.text = localized;
            for (const QJsonValue& a : params.value("actions").toArray()) {
                const QJsonObject act = a.toObject();
                if (!jsonStringIs(act.value("actionType"), QLatin1StringView("action.open.calendar.event"))) continue;
                const QJsonObject data = parseNestedJsonObject(act.value(QLatin1String("actionData")));
                const QString eventId = idOf(data.value("eventId"));
                if (!eventId.isEmpty()) item.extra.insert("reminderEventId", eventId);
            }
            label = item.text;
        } else if (!href.isEmpty()) {
            item.messageType = QStringLiteral("link");
            item.href = href;
            item.mediaUrl = obj.value("thumb").toString();
            item.text = title.isEmpty() ? L("Nội dung web của Zalo", "Zalo web content") : title;
            const QString desc = obj.value("description").toString();
            item.extra = {{"desc", desc == title ? QString() : desc}, {"domain", QUrl(href).host()}, {"template", true}};
            label = L("[Liên kết] ", "[Link] ") + item.text;
        } else if (!isGroup && webType != 6 && webType != 16 && webType != 19 && !isFriendSystemNoticeText(title)) {
            item.messageType = QStringLiteral("link");
            item.mediaUrl = obj.value("thumb").toString();
            const QString desc = webType == 34 && !title.isEmpty() ? title : obj.value("description").toString();
            item.text = webType == 34 ? L("Zalo gửi thông báo về an toàn tài khoản của bạn", "Zalo sent an account safety notice")
                      : !title.isEmpty() ? title
                      : (!desc.isEmpty() ? desc
                                         : L("Tin nhắn chưa hỗ trợ hiển thị trên phiên bản hiện tại",
                                             "This message isn't supported in the current version"));
            item.extra = {{"desc", desc == item.text ? QString() : desc}, {"domain", QString()}, {"template", true}};
            label = item.text;
        } else {
            item.messageType = QStringLiteral("system");
            if (webType == 6) {
                item.text = title.contains(QLatin1String("created"), Qt::CaseInsensitive)
                                ? L("Bạn vừa tạo nhóm", "You just created the group")
                                : L("Bạn đã trở thành thành viên của nhóm", "You became a member of the group");
            } else if (webType == 19) {
                item.text = L("Bạn được bổ nhiệm làm trưởng nhóm", "You were appointed as the group owner");
            } else if (webType == 34) {
                item.text = L("Zalo gửi thông báo về an toàn tài khoản của bạn", "Zalo sent an account safety notice");
            } else if (!title.isEmpty()) {
                item.text = title;
            } else {
                item.text = L("Tin nhắn chưa hỗ trợ hiển thị trên phiên bản hiện tại",
                              "This message isn't supported in the current version");
            }
            label = item.text;
        }
    } else if (type == QLatin1String("chat.todo")) {
        const QJsonValue rawMessage = obj.value("message");
        QString msg = rawMessage.isString() ? rawMessage.toString() : rawMessage.toObject().value("message").toString();
        if (msg.isEmpty()) msg = obj.value("title").toString();
        if (msg.isEmpty()) msg = obj.value("description").toString();
        item.messageType = QStringLiteral("system");
        item.text = msg.isEmpty() ? L("Nhắc nhở", "Reminder") : msg;
        const QJsonObject& params = objParams;
        const QString topicId = idOf(params.value("topicId").isUndefined() ? params.value("id") : params.value("topicId"));
        if (!topicId.isEmpty()) item.extra.insert("reminderEventId", topicId);
        label = item.text;
    } else if ((type == "chat.recommended" || type == "chat.link")
               && jsonStringIs(obj.value("action"), QLatin1StringView("recommened.misscall"))) {
        callLogItem(obj, true, &item, &label);
    } else if ((type == "chat.recommended" || type == "chat.link")
               && (jsonStringIs(obj.value("action"), QLatin1StringView("recommened.calltime"))
                   || jsonStringIs(obj.value("action"), QLatin1StringView("recommened.calling"))
                   || jsonStringIs(obj.value("action"), QLatin1StringView("recommened.receivecall")))) {
        callLogItem(obj, false, &item, &label);
    } else if ((type == "chat.recommended" || type == "chat.link")
               && (jsonStringIs(obj.value("action"), QLatin1StringView("recommened.user"))
                   || jsonStringIs(obj.value("action"), QLatin1StringView("recommened.vip")))) {
        item.messageType = QStringLiteral("card");
        item.text = obj.value("title").toString();
        item.mediaUrl = obj.value("thumb").toString();
        const QJsonObject desc = parseNestedJsonObject(obj.value(QLatin1String("description")));
        const QJsonValue params = obj.value("params");
        QString uid = params.isString() ? params.toString() : idOf(params);
        if (uid.startsWith('{')) uid = idOf(objParams.value("uid"));
        item.href = obj.value("href").toString();
        item.extra = {{"uid", uid}, {"phone", desc.value("phone").toVariant().toString()},
                      {"qrCodeUrl", desc.value("qrCodeUrl").toString()},
                      {"official", jsonStringIs(obj.value("action"), QLatin1StringView("recommened.vip"))}};
        if (item.text.isEmpty()) item.text = L("Danh thiếp", "Contact card");
        label = L("[Danh thiếp] ", "[Contact card] ") + item.text;
    } else if ((type == "chat.recommended" || type == "chat.link") && isGroupCallStartTitle(obj.value("title").toString())) {
        applyGroupCallCard(item, label, false, m_appLanguage == QLatin1String("en"));
    } else if (type == "chat.recommended" || type == "chat.link") {
        const QString title = displayServerText(localizedServerNotice(obj.value("title").toString(), m_appLanguage == QLatin1String("en")));
        const QString href = linkHrefOf(obj, objParams);
        item.messageType = QStringLiteral("link");
        item.href = href;
        item.mediaUrl = obj.value("thumb").toString();
        item.text = title.isEmpty() ? href : title;
        const QString desc = obj.value("description").toString();
        item.extra = {{"desc", desc == title ? QString() : desc}, {"domain", QUrl(href).host()}};
        label = L("[Liên kết] ", "[Link] ") + item.text;
    } else if (type == "group.poll" || type == "chat.poll" || obj.contains("poll_id")) {
        const QJsonObject& params = objParams;
        const QString action = obj.value("action").toString();
        item.messageType = QStringLiteral("poll");
        const QString q = obj.value("question").toString(params.value("question").toString());
        item.text = q.isEmpty() ? L("Cuộc bình chọn", "Poll") : q;
        label = L("[Bình chọn] ", "[Poll] ") + item.text;
        qint64 pollId = obj.value("poll_id").toVariant().toLongLong();
        if (pollId <= 0) pollId = params.value("pollId").toVariant().toLongLong();
        if (pollId <= 0) pollId = params.value("poll_id").toVariant().toLongLong();
        item.pollData = QVariantMap{{"poll_id", pollId}, {"question", item.text}, {"loaded", false}};
        if (pollId > 0 && m_pollDetails.contains(pollId)) item.pollData = pollView(pollId);
        const bool created = action.isEmpty() || action == QLatin1String("create");
        const QJsonObject templates = params.value("msg").toObject();
        QString vi = templates.value("vi").toString();
        QString en = templates.value("en").toString();
        if (vi.isEmpty()) vi = en;
        if (en.isEmpty()) en = vi;
        const bool anonymousActor = params.value("isAnonymous").toBool() && !vi.contains(QStringLiteral("%1$s"))
                                    && !en.contains(QStringLiteral("%1$s"));
        QString viText = pollTemplateText(vi);
        QString enText = pollTemplateText(en);
        viText.remove(QStringLiteral("Có thành viên"));
        enText.remove(QStringLiteral("A member"));
        if (viText.trimmed().isEmpty()) viText = created ? QStringLiteral("tạo cuộc bình chọn mới") : QStringLiteral("cập nhật cuộc bình chọn");
        if (enText.trimmed().isEmpty()) enText = created ? QStringLiteral("created a new poll") : QStringLiteral("updated the poll");
        item.extra.insert(QStringLiteral("pollTextVi"), viText.simplified());
        item.extra.insert(QStringLiteral("pollTextEn"), enText.simplified());
        item.extra.insert(QStringLiteral("pollAnonActor"), anonymousActor);
        if (!created) item.extra.insert(QStringLiteral("pollEvent"), action);
    } else if (type == "chat.contact" || msg.value("msgType").toInt() == 6 || obj.contains("contactUid")) {
        item.messageType = QStringLiteral("card");
        const QString uid = idOf(obj.value("contactUid"));
        QString cName = obj.value("contactName").toString();
        if (cName.isEmpty()) cName = displayNameOf(uid);
        item.text = cName.isEmpty() ? L("Danh thiếp", "Contact card") : cName;
        item.mediaUrl = m_users.value(uid).avatar;
        item.extra = {{"uid", uid}, {"phone", obj.value("phone").toVariant().toString()},
                      {"qrCodeUrl", obj.value("qrCodeUrl").toString()}};
        label = L("[Danh thiếp] ", "[Contact Card] ") + item.text;
    } else {
        const bool english = m_appLanguage == QLatin1String("en");
        item.text = displayServerText(localizedServerNotice(obj.value("title").toString(), english));
        if (item.text.isEmpty()) item.text = displayServerText(localizedServerNotice(obj.value("description").toString(), english));
        if (item.text.isEmpty())
            item.text = L("[Tin nhắn chưa hỗ trợ ở phiên bản hiện tại]", "[Message not supported in this version]");
        label = item.text;
    }
    if (type == QLatin1String("chat.undo") || type == QLatin1String("chat.delete.everyone")) {
        item.isRecalled = true;
        item.messageType = QStringLiteral("text");
        item.mediaUrl.clear();
        item.href.clear();
        item.extra.clear();
        item.extra.insert(QStringLiteral("recall"), type == QLatin1String("chat.undo") ? QStringLiteral("undo") : QStringLiteral("delete"));
        item.text = type == QLatin1String("chat.undo") ? L("Tin nhắn đã thu hồi", "Message recalled")
                                                       : L("Tin nhắn đã bị xóa", "Message deleted");
        label = item.text;
    }
    if (item.messageType == QLatin1String("text") && isGroupCallEndedText(item.text)) {
        applyGroupCallCard(item, label, true, m_appLanguage == QLatin1String("en"));
    }

    for (const QJsonValue& v : msg.value("mentions").toArray()) {
        const QJsonObject m = v.toObject();
        Models::MessageMention mention;
        mention.uid = idOf(m.value("uid"));
        mention.pos = m.value("pos").toInt(-1);
        mention.len = m.value("len").toInt();
        if (mention.pos >= 0 && mention.len > 0 && mention.pos + mention.len <= item.text.size()) {
            item.mentions.append(mention);
        }
    }

    if (preview) {
        constexpr qsizetype kPreviewChars = 200;
        QString compact = label.simplified();
        if (compact.size() > kPreviewChars) {
            qsizetype keep = kPreviewChars;
            if (compact.at(keep - 1).isHighSurrogate()) --keep;
            compact.truncate(keep);
        }
        *preview = compact;
    }
    if (const qint64 expireOn = Offline::ZaloOfflineStore::expiryOf(msg, item.ts); expireOn > 0) {
        item.extra.insert(QStringLiteral("expireOn"), expireOn);
        item.expireOn = expireOn;
    } else if (item.extra.contains(QStringLiteral("expireOn"))) {
        item.expireOn = item.extra.value(QStringLiteral("expireOn")).toLongLong();
    }

    const QJsonObject decorLog = parseNestedJsonObject(msg.value(QLatin1String("decorLog")));
    const QJsonObject ref = parseNestedJsonObject(msg.value(QLatin1String("reference")));
    item.isForwarded = decorLog.contains(QLatin1String("fw")) || ref.contains(QLatin1String("fw"))
        || msg.contains(QLatin1String("forwardRefLog")) || msg.value(QLatin1String("isForward")).toBool();

    item.isE2EE = msg.value(QLatin1String("e2eeStatus")).toInt() > 0 || msg.value(QLatin1String("e2ee")).toBool()
        || msg.contains(QLatin1String("e2eeExt")) || msg.value(QLatin1String("msgType")).toString() == QLatin1String("chat.e2ee.replace")
        || (msg.contains(QLatin1String("params")) && msg.value(QLatin1String("params")).toString().contains(QLatin1String("e2ee")));

    const QString snapshotReaction = parseReactionSnapshot(msg);
    if (!snapshotReaction.isEmpty()) item.reaction = snapshotReaction;

    const QJsonArray seenUids = msg.value(QLatin1String("seenUids")).toArray();
    QSet<QString> seenHave(item.seenUids.cbegin(), item.seenUids.cend());
    for (const QJsonValue& v : seenUids) {
        const QString u = idOf(v);
        if (!u.isEmpty() && u != QLatin1String("0") && !seenHave.contains(u)) {
            seenHave.insert(u);
            item.seenUids.append(u);
        }
    }
    if (!item.seenUids.isEmpty() && item.isMine && item.status.isEmpty()) item.status = QStringLiteral("seen");

    if (!item.isMine) UrlPolicy::sanitizeRemoteReferences(&item.mediaUrl, &item.href, &item.extra);
    return item;
}

void ZaloClient::handleIncomingMessages(const QJsonArray& messages, bool isGroup, bool isOld) {
    qWarning("[zalos] incoming msgs: n=%d group=%d old=%d cur=%s", messages.size(), int(isGroup), int(isOld),
             qPrintable(m_currentConvId));
    if (isOld) setSyncing(false);
    if (!isOld && m_readPointSyncTimer && m_readPointSyncTimer->isActive()) {
        const qint64 untilDeadline = kReadPointMaxWaitMs - m_readPointSyncFirstAsk.elapsed();
        if (untilDeadline > 0)
            m_readPointSyncTimer->start(static_cast<int>(qMin<qint64>(m_readPointSyncTimer->interval(), untilDeadline)));
    }
    m_conversationModel->beginBatch();
    struct BatchGuard {
        Models::ConversationModel* model;
        ~BatchGuard() { model->endBatch(); }
    } batchGuard{m_conversationModel};
    QHash<QString, QVector<Models::MessageItem>> byThread;
    QHash<QString, QJsonObject> batchRaws;
    QHash<QString, QVector<QPair<Models::MessageItem, QJsonObject>>> coldThreads;
    QJsonArray receiptCandidates;
    QHash<QString, QPair<QString, QString>> recalls;
    QHash<QString, QString> recallKinds;
    QHash<QString, QString> recallers;
    const auto senderKey = [this](const QString& uid) { return uid == QLatin1String("0") ? m_myUid : uid; };
    struct PendingNotice {
        QString title;
        QString body;
        QString msgId;
    };
    QHash<QString, PendingNotice> pendingNotices;
    bool pendingSound = false;
    if (m_offlineStore) m_offlineStore->beginBatch();
    if (m_mediaArchive) m_mediaArchive->beginBatch();
    for (const QJsonValue& v : messages) {
        const QJsonObject msg = v.toObject();
        const QString target = undoTargetOf(msg);
        if (target.isEmpty()) continue;
        const QString uidFrom = idOf(msg.value("uidFrom"));
        const QString thread = isGroup ? idOf(msg.value("idTo"))
                                       : ((uidFrom == "0" || uidFrom == m_myUid) ? idOf(msg.value("idTo")) : uidFrom);
        const bool deleted = jsonStringIs(msg.value("msgType"), QLatin1StringView("chat.delete.everyone"));
        recalls.insert(target, qMakePair(thread, deleted ? L("Tin nhắn đã bị xóa", "Message deleted")
                                                         : L("Tin nhắn đã được thu hồi", "Message recalled")));
        recallKinds.insert(target, deleted ? QStringLiteral("delete") : QStringLiteral("undo"));
        recallers.insert(target, senderKey(uidFrom));
    }

    for (const QJsonValue& v : messages) {
        const QJsonObject msg = v.toObject();
        const QJsonValue content = msg.value("content");

        if (jsonStringIs(msg.value("msgType"), QLatin1StringView("chat.delete"))) {
            handleRemoteDeletes(content.isArray() ? content.toArray() : QJsonArray{content}, idOf(msg.value("uidFrom")), isGroup);
            ++m_ingestDrops[QStringLiteral("remote_delete")];
            continue;
        }

        if (!undoTargetOf(msg).isEmpty()) {
            ++m_ingestDrops[QStringLiteral("undo_target")];
            continue;
        }

        QString threadId;
        QString preview;
        Models::MessageItem item = toMessageItem(msg, isGroup, &threadId, &preview);
        if (threadId.isEmpty() || item.id.isEmpty()) {
            ++m_ingestDrops[QStringLiteral("no_thread_or_id")];
            continue;
        }
        if (const auto recall = recalls.constFind(item.id);
            recall != recalls.cend() && !senderKey(item.senderId).isEmpty() && recallers.value(item.id) == senderKey(item.senderId)) {
            item.isRecalled = true;
            item.text = recall->second;
            item.extra.insert(QStringLiteral("recall"), recallKinds.value(item.id, QStringLiteral("undo")));
            item.messageType = "text";
            item.mediaUrl.clear();
            item.href.clear();
            preview = recall->second;
            recalls.erase(recall);
        }
        if (const qint64 expireOn = item.extra.value(QStringLiteral("expireOn")).toLongLong();
            expireOn > 0 && expireOn <= QDateTime::currentMSecsSinceEpoch()) {
            if (m_offlineStore) m_offlineStore->deleteMessage(item.id);
            if (m_mediaArchive) m_mediaArchive->removeForMessage(threadId, item.id, item.cliMsgId);
            ++m_ingestDrops[QStringLiteral("expired_ttl")];
            continue;
        }
        if (item.messageType == QLatin1String("poll")) {
            const qint64 pollId = item.pollData.value(QStringLiteral("poll_id")).toLongLong();
            if (pollId > 0) {
                m_pollGroups.insert(pollId, threadId);
                if (m_pollDetails.contains(pollId)) item.pollData = pollView(pollId);
                if (item.extra.contains(QStringLiteral("pollEvent")) && !isOld) refreshPoll(pollId, true);
            }
        }
        const bool alreadySeen = m_messageThread.contains(item.id) || m_recentIds.contains(item.id);
        rememberMessageId(item.id);
        if (storeOnlyIngest(isThreadResident(threadId), cacheUsable(), m_phoneImporting)) {
            coldThreads[threadId].append(qMakePair(item, msg));
        } else {
            byThread[threadId].append(item);
            batchRaws.insert(item.id, msg);
            if (!cacheUsable()) m_rawMessages.insert(item.id, msg);
            m_messageThread.insert(item.id, threadId);
            if (item.messageType == "sticker" && !item.extra.contains("sticker")) {
                resolveSticker(threadId, item.id, content.toObject().value("id").toVariant().toLongLong());
            } else if (item.messageType == "bankcard" && item.extra.value("accountNumber").toString().isEmpty()) {
                const QString dataUrl = item.extra.value("dataUrl").toString();
                if (!dataUrl.isEmpty()) resolveZInstantBankCard(threadId, item.id, dataUrl);
            }
        }
        if (!isOld && !item.isMine) {
            const bool wasTyping = m_typingUntil.remove(threadId) > 0;
            m_typingUser.remove(threadId);
            m_conversationModel->setTyping(threadId, false);
            if (wasTyping && threadId == m_currentConvId) emit conversationStatusChanged();
        }

        ensureConversation(threadId, isGroup);
        if (!item.isMine && !item.senderId.isEmpty() && !m_users.contains(item.senderId)) {
            m_pendingUserLookups.insert(item.senderId);
            m_userLookupTimer->start();
        }

        const QString senderDisplay = resolvedSenderName(item);
        const QString prefix = previewPrefixFor(item, isGroup);
        const qint64 prevLastTs = m_conversationModel->conversation(threadId).lastTs;
        if (isGroup && item.ts >= prevLastTs) {
            if (!item.isMine && item.messageType != QLatin1String("system") && !item.senderId.isEmpty()) {
                m_lastGroupSender.insert(threadId, {item.senderId, item.ts});
            } else {
                m_lastGroupSender.remove(threadId);
            }
        }
        const bool fresh = !isOld && !item.isMine && !alreadySeen;
        if (fresh) receiptCandidates.append(msg);
        const bool quiet = isQuietMessageType(msg.value("msgType").toString())
                           || item.extra.contains(QStringLiteral("pollEvent"));
        bool numericId = false;
        const qulonglong numericMsgId = item.id.toULongLong(&numericId);
        const bool alreadyRead = numericId && numericMsgId > 0 && numericMsgId <= readPointOf(threadId);
        const bool unread = fresh && !quiet
            && (threadId != m_currentConvId || !windowEffectivelyVisible()) && !alreadyRead;
        if (fresh && !unread && numericId && numericMsgId > 0 && threadId == m_currentConvId
            && windowEffectivelyVisible()) {
            advanceReadPoint(threadId, item.id);
        }
        bool hasMention = false;
        if (unread && !m_myUid.isEmpty()) {
            for (const auto& men : item.mentions) {
                if (men.uid == m_myUid || men.uid == QLatin1String("-1")) {
                    hasMention = true;
                    break;
                }
            }
        }
        m_conversationModel->recordMessage(threadId, preview, prefix, item.ts, unread, hasMention);
        if (fresh && quiet) {
        } else if (fresh && m_hiddenChats->contains(threadId)) {
            if (threadId != m_currentConvId && !isThreadMuted(threadId)) m_hiddenChats->markUnread(item.ts);
        } else if (fresh && !isThreadMuted(threadId)) {
            const auto* app = qobject_cast<QGuiApplication*>(QCoreApplication::instance());
            bool focused = app && app->focusWindow();
#ifdef ZALOS_PLATFORM_ANDROID
            // The Qt window stays "focused" even when the activity is in the
            // background; use the real activity state instead.
            focused = !Platform::Android::appBackgrounded();
#endif
            const bool callRinging = m_calls
                && (m_calls->phase() == QLatin1String("incoming") || m_calls->phase() == QLatin1String("outgoing"));
            if (threadId != m_currentConvId || !focused) {
#ifdef ZALOS_PLATFORM_ANDROID
                qWarning("[zalos] notify gate: conv=%s bg=%d focused=%d sound=%d newmsg=%d",
                         qPrintable(threadId), int(Platform::Android::appBackgrounded()), int(focused),
                         int(m_notifySound), int(m_notifyNewMessage));
#endif
                if (m_notifySound && !callRinging) pendingSound = true;
#ifdef ZALOS_PLATFORM_ANDROID
                // On mobile a message for another conversation should notify even
                // while the app is foreground — the user is reading another chat.
                if (m_notifyNewMessage && (!focused || threadId != m_currentConvId)) {
#else
                if (m_notifyNewMessage && !focused) {
#endif
                    const QString title = isGroup ? m_groups.value(threadId).name : senderDisplay;
                    const QString body = (isGroup && item.messageType != QLatin1String("system") && !senderDisplay.isEmpty())
                                             ? (senderDisplay + QStringLiteral(": ") + preview)
                                             : preview;
                    pendingNotices.insert(threadId, PendingNotice{title, body, item.id});
                }
            }
        }
    }
    if (pendingSound) m_sound->play("notification", m_selectedNotiSound);
    for (auto it = pendingNotices.cbegin(); it != pendingNotices.cend(); ++it) {
        showMessageNotification(it.key(), it->title, it->body);
        m_notifiedMsgIds.insert(it.key(), it->msgId);
    }

    for (auto it = coldThreads.cbegin(); it != coldThreads.cend(); ++it) {
        if (m_phoneImporting && isThreadResident(it.key())) m_phoneImportedResident.insert(it.key());
        for (const auto& [item, raw] : it.value()) {
            m_offlineStore->saveMessage(it.key(), item, raw, isGroup);
            if (m_mediaArchive) m_mediaArchive->enqueueMessage(it.key(), item);
        }
        m_offlineStore->saveConversation(m_conversationModel->conversation(it.key()));
    }
    for (auto it = byThread.begin(); it != byThread.end(); ++it) {
        mergeCachedThread(it.key());
        touchResidentThread(it.key());
        m_messageModel->mergeMessages(it.key(), it.value());
        for (const auto& item : it.value()) {
            if (m_offlineStore) m_offlineStore->saveMessage(it.key(), item, batchRaws.value(item.id), isGroup);
            if (m_mediaArchive) m_mediaArchive->enqueueMessage(it.key(), item);
            if (hasReactions(item.id)) refreshReactionSummary(it.key(), item.id);
        }
        if (m_offlineStore) {
            m_offlineStore->saveConversation(m_conversationModel->conversation(it.key()));
        }
    }
    QHash<QString, QString> offlineSenders;
    if (m_offlineStore) {
        QStringList missing;
        for (auto it = recalls.cbegin(); it != recalls.cend(); ++it) {
            if (m_messageModel->message(it.value().first, it.key()).senderId.isEmpty()) missing.append(it.key());
        }
        if (!missing.isEmpty()) offlineSenders = m_offlineStore->savedMessageSenders(missing);
    }
    for (auto it = recalls.cbegin(); it != recalls.cend(); ++it) {
        const QString& thread = it.value().first;
        QString storedSender = m_messageModel->message(thread, it.key()).senderId;
        if (storedSender.isEmpty()) storedSender = offlineSenders.value(it.key());
        if (senderKey(storedSender).isEmpty() || senderKey(storedSender) != recallers.value(it.key())) continue;
        m_messageModel->markRecalled(thread, it.key(), it.value().second, recallKinds.value(it.key(), QStringLiteral("undo")));
        forgetRecalledContent(it.key());
        if (m_notifiedMsgIds.value(thread) == it.key()) {
            m_notifiedMsgIds.remove(thread);
            m_notifications->close(QStringLiteral("thread:") + thread);
        }
        if (isThreadResident(thread) && !m_messageModel->message(thread, it.key()).id.isEmpty()) persistMessage(thread, it.key());
        else if (m_offlineStore) m_offlineStore->markRecalled(thread, it.key(), it.value().second);
        if (m_offlineStore) m_offlineStore->removeUnreadReactions(it.key());
        if (m_mediaArchive) m_mediaArchive->removeForMessage(thread, it.key());
    }
    if (m_mediaArchive) m_mediaArchive->endBatch();
    if (m_offlineStore) m_offlineStore->endBatch();
    refreshUnreadReactions();
    scheduleExpiry();
    if (!byThread.isEmpty()) evictColdThreads();
    trimMessageCaches();
    sendDeliveredReceipts(receiptCandidates, isGroup);
    if (windowEffectivelyVisible() && byThread.contains(m_currentConvId)) {
        sendSeenForCurrent();
        emit conversationStatusChanged();
    }
}

void ZaloClient::openWelcomeScreen() {
    m_currentConvId.clear();
    m_currentConvName.clear();
    m_currentConvAvatar.clear();
    m_messageModel->loadConversation(QString());
    collectCurrentMentions(QString(), 0);
    emit currentConversationChanged();
    emit pinnedMessageChanged();
}

void ZaloClient::selectConversation(const QString& id, const QString& name, const QString& avatar) {
    m_currentConvId = id;
    if (!id.isEmpty() && id != myCloudId()) m_lastChatId = id;
    const Models::ConversationItem existing = m_conversationModel->conversation(id);
    const Profile known = isGroupThread(id) ? m_groups.value(id) : m_users.value(id);
    m_currentConvName = !name.isEmpty() ? name : (!existing.name.isEmpty() ? existing.name : known.name);
    m_currentConvAvatar = !avatar.isEmpty() ? avatar : (!existing.avatarUrl.isEmpty() ? existing.avatarUrl : known.avatar);
    mergeCachedThread(id);
    touchResidentThread(id);
    evictColdThreads();
    trimMessageCaches();
    m_messageModel->loadConversation(id);
    m_messageModel->setUnreadMarker(id, m_conversationModel->conversation(id).unreadCount);
    collectCurrentMentions(id, m_conversationModel->conversation(id).hasUnreadMention
                                   ? m_conversationModel->conversation(id).unreadCount : 0);
    qulonglong newestRead = 0;
    for (const auto& m : m_messageModel->threadOf(id)) {
        bool ok = false;
        const qulonglong mid = m.id.toULongLong(&ok);
        if (ok && mid > newestRead) newestRead = mid;
    }
    if (newestRead > 0) advanceReadPoint(id, QString::number(newestRead));
    m_conversationModel->clearUnread(id);
    if (m_offlineStore) m_offlineStore->saveConversation(m_conversationModel->conversation(id));
    m_notifications->close(QStringLiteral("thread:") + id);
    if (m_markedUnread.contains(id)) toggleUnreadMark(id);
    m_currentLastOnline = 0;
    emit currentConversationChanged();
    emit conversationStatusChanged();
    emit pinnedMessageChanged();
    emit composerStateChanged();

    if (m_isLoggedIn && !id.isEmpty()) {
        sendSeenForCurrent();
        refreshStrangerRank(id);
        if (!currentConversationIsGroup() && id != myCloudId()) {
            m_apiClient->session()->fetchLastOnline(id, [this, id](bool ok, const QJsonValue& data, const QString&, int) {
                if (!ok || id != m_currentConvId) return;
                const QJsonObject obj = data.toObject();
                if (!obj.value("settings").toObject().value("show_online_status").toBool(true)) return;
                qint64 ts = obj.value("lastOnline").toVariant().toLongLong();
                ts = epochMs(ts);
                m_currentLastOnline = ts > 0 && ts < kMinPlausibleEpochMs ? -1 : ts;
                emit conversationStatusChanged();
            });
        }
    }

    fetchInitialConversationHistory(id);
}

void ZaloClient::fetchInitialConversationHistory(const QString& id) {
    if (id.isEmpty() || !m_isLoggedIn || m_historyLoaded.contains(id)) return;
    m_historyLoaded.insert(id);
    const bool isGroup = isGroupThread(id) || m_conversationModel->conversation(id).isGroup;
    const bool isMyCloud = (id == myCloudId());
    if (isGroup || isMyCloud) {
        m_loadingHistory = true;
        emit historyLoadingChanged();
        fetchCloudHistoryPage(id, isGroup, isMyCloud, QString(), false, true, true);
    } else {
        if (m_messageModel->threadSize(id) < 20) loadOlderMessages();
        if (m_apiClient->session()->isRealtimeConnected()) m_apiClient->session()->requestOldMessages(false);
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
            if (!guard) return;
            if (gen != guard->m_logoutGen) {
                guard->m_loadingHistory = false;
                emit guard->historyLoadingChanged();
                return;
            }
            const bool current = convId == m_currentConvId;
            if (!ok) {
                if (errorCode == -69) {
                    m_historyExhausted.insert(convId);
                    if (current) { m_loadingHistory = false; emit historyLoadingChanged(); }
                    return;
                }
                if (current) { m_loadingHistory = false; emit historyLoadingChanged(); }
                if (initialOpen) return;
                m_cloudPageState[convId].cloudFailed = true;
                if (!current || loadOlderFromCache(convId)) return;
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

            if (current) { m_loadingHistory = false; emit historyLoadingChanged(); }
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
    sendComposedMessage(text, mentionList, {});
}

void ZaloClient::sendComposedMessage(const QString& text, const QVariantList& mentionList, const QVariantList& styleList) {
    const QString cleanText = text.trimmed();
    if (cleanText.isEmpty() || m_currentConvId.isEmpty()) return;
    int lead = 0;
    while (lead < text.size() && text.at(lead).isSpace()) ++lead;
    QJsonArray mentions;
    QVector<Models::MessageMention> localMentions;
    for (const QVariant& v : mentionList) {
        const QVariantMap m = v.toMap();
        Models::MessageMention mention;
        mention.uid = m.value("uid").toString();
        mention.pos = m.value("pos").toInt() - lead;
        mention.len = m.value("len").toInt();
        if (mention.uid.isEmpty() || mention.pos < 0 || mention.len <= 0 || mention.pos + mention.len > cleanText.size()) continue;
        localMentions.append(mention);
        mentions.append(QJsonObject{{"uid", mention.uid}, {"pos", mention.pos}, {"len", mention.len}});
    }

    QJsonArray styles;
    for (const QVariant& v : styleList) {
        const QVariantMap m = v.toMap();
        const QString st = m.value("st").toString();
        int start = m.value("start").toInt() - lead;
        int end = start + m.value("len").toInt();
        start = qMax(0, start);
        end = qMin(end, int(cleanText.size()));
        if (!Models::RichComposer::isKnownStyle(st) || end <= start) continue;
        styles.append(QJsonObject{{"start", start}, {"len", end - start}, {"st", st}});
    }
    revalidateReplyTarget();
    const QJsonObject quoted = m_replyTarget.isEmpty() ? QJsonObject()
                                                       : rawMessage(m_replyTarget.value("id").toString());
    sendTextTo(m_currentConvId, currentConversationIsGroup(), cleanText, localMentions, mentions, quoted, styles);
}

void ZaloClient::resendFailedText(const QString& localId, const QString& text) {
    const QString cleanText = text.trimmed();
    if (cleanText.isEmpty() || localId.isEmpty() || m_currentConvId.isEmpty()) return;
    const QString convId = m_currentConvId;
    m_messageModel->removeMessage(convId, localId);
    sendTextTo(convId, currentConversationIsGroup(), cleanText, {}, {}, {}, {});
}

void ZaloClient::sendTextTo(const QString& convId, bool isGroup, const QString& cleanText,
                            const QVector<Models::MessageMention>& localMentions, const QJsonArray& mentions,
                            const QJsonObject& quoted, const QJsonArray& styles) {
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    Models::MessageItem local;
    local.id = QStringLiteral("local-%1-%2").arg(now).arg(++m_localSeq);
    m_lastClientId = qMax(now, m_lastClientId + 1);
    local.cliMsgId = QString::number(m_lastClientId);
    local.text = cleanText;
    local.ts = now;
    local.timeStr = QDateTime::fromMSecsSinceEpoch(now).toString("HH:mm");
    local.isMine = true;
    local.senderId = m_myUid;
    local.senderName = m_userName;
    local.senderAvatar = m_userAvatar;
    local.status = QStringLiteral("sending");
    if (isGroup) local.mentions = localMentions;
    if (!styles.isEmpty()) local.extra.insert("styles", styles.toVariantList());
    if (m_composerUrgency > 0) {
        local.extra.insert(QStringLiteral("urgency"), m_composerUrgency);
        m_pendingUrgency.insert(local.cliMsgId, m_composerUrgency);
        setComposerUrgency(0);
    }
    if (!quoted.isEmpty()) {
        local.quoteMsgId = m_replyTarget.value("id").toString();
        local.quoteSender = m_replyTarget.value("senderName").toString();
        local.quoteText = m_replyTarget.value("text").toString();
    }
    m_messageModel->mergeMessages(convId, {local});
    m_conversationModel->recordMessage(convId, cleanText, L("Bạn: ", "You: "), now, false);
    if (m_offlineStore && m_conversationModel->contains(convId)) m_offlineStore->saveConversation(m_conversationModel->conversation(convId));
    setDraft(convId, QString());
    if (convId == m_currentConvId) m_messageModel->clearUnreadMarker();
    if (!quoted.isEmpty()) clearReplyTarget();
    emit messageSent(cleanText);

    if (!m_isLoggedIn) {
        m_messageModel->setStatus(convId, local.id, QStringLiteral("failed"));
        if (m_isOfflineMode) {
            emit notice(L("Đang ngoại tuyến nên chưa gửi được tin nhắn. Hãy gửi lại khi đã kết nối.",
                          "You're offline, so the message wasn't sent. Send it again once connected."));
        }
        return;
    }
    sendTextNow(convId, isGroup, cleanText, isGroup ? mentions : QJsonArray(), quoted, local.id, local.cliMsgId, styles);
}

void ZaloClient::sendTextNow(const QString& convId, bool isGroup, const QString& text, const QJsonArray& mentions,
                             const QJsonObject& quoted, const QString& localId, const QString& cliMsgId,
                             const QJsonArray& styles) {
    auto done = [this, convId, localId, text](bool ok, const QJsonValue& data, const QString& error, int code) {
        if (ok) {
            const QString serverId = idOf(data.toObject().value("msgId"));
            m_messageModel->setStatus(convId, localId, QStringLiteral("sent"));
            if (!serverId.isEmpty()) m_messageModel->confirmMessage(convId, localId, serverId);
        } else {
            m_messageModel->setStatus(convId, localId, QStringLiteral("failed"));
            if (code == 164 && isGroupThread(convId)) {
                markThreadReadOnly(convId, QStringLiteral("removed"), QDateTime::currentMSecsSinceEpoch());
                return;
            }
            emit notice(L("Không gửi được tin nhắn (%1): ", "Message not sent (%1): ").arg(friendlyError(error, code))
                        + text.left(40));
        }
    };
    ZaloSession* session = m_apiClient->session();
    const qint64 ttl = m_autoDeleteTtl.value(convId, 0);
    const int urgency = m_pendingUrgency.take(cliMsgId);
    if (!quoted.isEmpty()) {
        session->setNextUrgency(urgency);
        session->sendQuote(convId, isGroup, text, quoted, done, cliMsgId, styles, mentions, ttl);
        return;
    }
    if (!mentions.isEmpty()) {
        session->setNextUrgency(urgency);
        session->sendMention(convId, text, mentions, done, cliMsgId, styles, ttl);
        return;
    }
    static const QRegularExpression urlRe(QStringLiteral(R"(https?://[^\s<>"']+)"));
    const QRegularExpressionMatch url = urlRe.match(text);
    if (!url.hasMatch() || !styles.isEmpty() || urgency > 0) {
        session->setNextUrgency(urgency);
        session->sendText(convId, isGroup, text, done, cliMsgId, styles, ttl);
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


QString ZaloClient::undoTargetOf(const QJsonObject& msg) {
    const QJsonValue raw = msg.value("content");
    if (!raw.isObject()) return {};
    const QJsonObject content = raw.toObject();
    if (!content.contains(QLatin1String("deleteMsg"))) return {};
    const QString id = idOf(content.value(QLatin1String("globalMsgId")));
    if (id.isEmpty() || id == "0" || id == idOf(msg.value("msgId"))) return {};
    return id;
}

QString ZaloClient::linkHrefOf(const QJsonObject& obj, const QJsonObject& params) {
    static const QRegularExpression url(QStringLiteral(R"((?:https?://|www\.)[^\s<>"']+)"),
                                        QRegularExpression::CaseInsensitiveOption);
    QString href = pickString(obj, {"href", "url", "link"});
    if (href.isEmpty()) href = pickString(params, {"href", "url", "link", "src", "mediaUrl"});
    if (href.isEmpty()) {
        for (const QString& text : {obj.value(QLatin1String("title")).toString(),
                                    obj.value(QLatin1String("description")).toString(),
                                    params.value(QLatin1String("mediaTitle")).toString()}) {
            const QRegularExpressionMatch m = url.match(text);
            if (m.hasMatch()) {
                href = m.captured(0);
                break;
            }
        }
    }
    while (!href.isEmpty() && QStringLiteral(".,;:!?)]}").contains(href.back())) href.chop(1);
    if (href.startsWith(QLatin1String("www."), Qt::CaseInsensitive)) href.prepend(QStringLiteral("https://"));
    return href;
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

QString ZaloClient::fillHighlights(const QString& text, const QJsonArray& highlights) const {
    static const QRegularExpression placeholder(QStringLiteral("%(\\d+)\\$s"));
    if (!text.contains(QLatin1Char('%'))) return text;
    QString out;
    qsizetype last = 0;
    auto it = placeholder.globalMatch(text);
    while (it.hasNext()) {
        const QRegularExpressionMatch m = it.next();
        out += text.mid(last, m.capturedStart() - last);
        last = m.capturedEnd();
        const int index = m.captured(1).toInt() - 1;
        if (index < 0 || index >= highlights.size()) continue;
        const QJsonObject h = highlights.at(index).toObject();
        const QString uid = idOf(h.value("uid"));
        QString name;
        if (!uid.isEmpty() && uid == m_myUid) name = L("Bạn", "You");
        if (name.isEmpty() && !uid.isEmpty()) name = displayNameOf(uid);
        if (name.isEmpty()) name = h.value("dpn").toString();
        out += name;
    }
    out += text.mid(last);
    return out.simplified();
}

QString ZaloClient::displayNameOf(const QString& uid) const {
    if (!uid.isEmpty() && uid == myCloudId()) return L("My Documents", "My Documents");
    const QString alias = m_aliases.value(uid);
    return alias.isEmpty() ? m_users.value(uid).name : alias;
}

QString ZaloClient::avatarOf(const QString& uid) const {
    if (!m_myUid.isEmpty() && uid == m_myUid) return m_userAvatar;
    return m_users.value(uid).avatar;
}

void ZaloClient::loadAliases(int page, QHash<QString, QString> collected) {
    if (!m_isLoggedIn) return;
    constexpr int kPage = 100;
    m_apiClient->session()->fetchAliasList(page, kPage, [this, page, collected](bool ok, const QJsonValue& data,
                                                                               const QString&, int) mutable {
        if (!ok) return;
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

void ZaloClient::loadUnreadMarks() {
    if (!m_isLoggedIn) return;
    m_apiClient->session()->fetchUnreadMarks([this](bool ok, const QJsonValue& data, const QString&, int) {
        if (!ok) return;
        QJsonObject obj = data.toObject();
        if (obj.value("data").isObject()) obj = obj.value("data").toObject();
        QSet<QString> marked;
        for (const char* key : {"convsUser", "convsGroup"}) {
            for (const QJsonValue& v : obj.value(key).toArray()) {
                const QString id = idOf(v.isObject() ? v.toObject().value("id") : v);
                if (!id.isEmpty()) marked.insert(id);
            }
        }
        for (const QString& id : std::as_const(m_markedUnread)) {
            if (marked.contains(id)) continue;
            m_conversationModel->clearUnread(id);
            if (m_offlineStore && m_conversationModel->contains(id)) m_offlineStore->saveConversation(m_conversationModel->conversation(id));
        }
        m_markedUnread = marked;
        for (const QString& id : marked) {
            if (m_conversationModel->contains(id) && m_conversationModel->conversation(id).unreadCount == 0) {
                m_conversationModel->setUnreadCount(id, 1);
                if (m_offlineStore) m_offlineStore->saveConversation(m_conversationModel->conversation(id));
            }
        }
    });
}

void ZaloClient::cancelScheduledMessage(const QString& id) {
    m_scheduler->cancel(id);
}

bool ZaloClient::testE2EEDecryption() {
    bool ok = Crypto::DbCross::verifyCryptoSelfTest();
    if (ok) {
        emit e2eeVerified(true, L("Mô-đun mã hóa hoạt động bình thường.", "The encryption module works correctly."));
    } else {
        emit e2eeVerified(false, L("Lỗi kiểm tra mô-đun mã hóa.", "The encryption module self-test failed."));
    }
    return ok;
}

}
