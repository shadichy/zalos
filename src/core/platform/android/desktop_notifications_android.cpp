// Android DesktopNotifications: posts to the system notification manager
// (NotificationChannel + NotificationCompat via PlatformBridge). Inline reply
// is not wired yet, so supportsInlineReply() stays false.
#include "desktop_notifications.h"

#include "android/android_bridge.h"

#include <atomic>

namespace Zalos::Core::Platform {

namespace {
std::atomic<uint> s_nextId{1};
QString channelFor(const DesktopNotifications::Request& request) {
    return request.category.startsWith(QLatin1String("call")) ? QStringLiteral("calls")
                                                              : QStringLiteral("messages");
}
} // namespace

DesktopNotifications::DesktopNotifications(QObject* parent) : QObject(parent) {
    // The bridge dispatches notification actions to this instance.
    Android::bridge_internal::setNotificationsInstance(this);
    Android::ensureNotificationChannels();
    // Desktop defaults; Android supports inline replies (RemoteInput).
    if (m_capabilities.isEmpty())
        m_capabilities = QStringList{QStringLiteral("actions"), QStringLiteral("inline-reply")};
}

void DesktopNotifications::show(const QString& key, const Request& request) {
    const uint id = s_nextId.fetch_add(1);
    remember(key, id);
    Android::showNotification(id, request.title, request.body, channelFor(request), request.actions,
                              request.inlineReply, request.replyPlaceholder);
}

void DesktopNotifications::close(const QString& key) {
    const uint id = m_ids.value(key, 0);
    if (id) {
        Android::cancelNotification(id);
        forget(id);
    }
}

void DesktopNotifications::closeAll() {
    Android::cancelAllNotifications();
    const QList<uint> ids = m_ids.values();
    for (uint id : ids) forget(id);
}

QStringList DesktopNotifications::actionList(const Request& request) const {
    QStringList out;
    for (const auto& [action, label] : request.actions) out << action;
    return out;
}

void DesktopNotifications::onActionInvoked(uint id, const QString& action) {
    const QString key = m_keys.value(id);
    if (key.isEmpty()) return;
    emit actionInvoked(key, action, m_tokens.value(id));
}

void DesktopNotifications::onReplied(uint id, const QString& text) {
    const QString key = m_keys.value(id);
    if (!key.isEmpty()) emit replied(key, text);
}

void DesktopNotifications::onActivationToken(uint id, const QString& token) {
    m_tokens[id] = token;
}

void DesktopNotifications::onClosed(uint id, uint reason) {
    Q_UNUSED(reason)
    forget(id);
}

void DesktopNotifications::remember(const QString& key, uint id) {
    m_ids[key] = id;
    m_keys[id] = key;
    m_shownCounts[key] = m_shownCounts.value(key, 0) + 1;
}

void DesktopNotifications::forget(uint id) {
    m_ids.remove(m_keys.value(id));
    m_keys.remove(id);
    m_tokens.remove(id);
}

} // namespace Zalos::Core::Platform
