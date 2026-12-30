// Android DesktopNotifications: posts to the system notification manager
// (NotificationChannel + NotificationCompat via PlatformBridge). Inline reply
// is not wired yet, so supportsInlineReply() stays false.
#include "desktop_notifications.h"

#include "android/android_bridge.h"

#include <atomic>

namespace Zalos::Core::Platform {

namespace {
std::atomic<uint> s_nextId{100}; // ids 1..99 are reserved for the FGS/service notifications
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
    // Reuse the id per key so a re-posted notification replaces the old one
    // in place — otherwise the previous copy is orphaned and never cleared.
    const uint id = m_ids.value(key, 0) != 0 ? m_ids.value(key) : s_nextId.fetch_add(1);
    remember(key, id);
    Android::showNotification(id, request.title, request.body, channelFor(request), request.actions,
                              request.inlineReply, request.replyPlaceholder);
}

void DesktopNotifications::close(const QString& key) {
    const uint id = m_ids.value(key, 0);
    qWarning("[zalos] notify close: key=%s id=%u", qPrintable(key), id);
    if (id) {
        Android::cancelNotification(id);
        forget(id);
    }
}

} // namespace Zalos::Core::Platform
