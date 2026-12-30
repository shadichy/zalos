#pragma once

#include <QHash>
#include <QList>
#include <QObject>
#include <QPair>
#include <QString>
#include <QStringList>

namespace Zalos::Core::Platform {

class DesktopNotifications : public QObject {
    Q_OBJECT
public:
    struct Request {
        QString title;
        QString body;
        QString icon = QStringLiteral("zalos");
        QString category;
        QList<QPair<QString, QString>> actions;
        bool inlineReply = false;
        QString replyPlaceholder;
        QString imagePath;
        int urgency = 1;
        int timeoutMs = -1;
    };

    explicit DesktopNotifications(QObject* parent = nullptr);

    void show(const QString& key, const Request& request);
    void close(const QString& key);
    void closeAll();
    bool supportsInlineReply() const { return m_capabilities.contains(QStringLiteral("inline-reply")); }

    QStringList actionList(const Request& request) const;

    void setCapabilitiesForTesting(const QStringList& caps) { m_capabilities = caps; }

    // Android only: dispatches a notification action arriving via the JNI
    // bridge (PlatformBridge.notifyAction) to the normal actionInvoked path.
    void invokeAction(uint id, const QString& action) { onActionInvoked(id, action); }
    // Android only: dispatches an inline reply from the notification shade.
    void invokeReply(uint id, const QString& text) { onReplied(id, text); }
    void registerForTesting(const QString& key, uint id) { remember(key, id); }
    void invokeForTesting(uint id, const QString& action) { onActionInvoked(id, action); }
    void replyForTesting(uint id, const QString& text) { onReplied(id, text); }
    void tokenForTesting(uint id, const QString& token) { onActivationToken(id, token); }
    void closedForTesting(uint id) { onClosed(id, 2); }
    uint idForTesting(const QString& key) const { return m_ids.value(key, 0); }
    int shownForTesting(const QString& key) const { return m_shownCounts.value(key); }
    QString imageHintForTesting(const QString& key) const { return m_imageHints.value(key); }

signals:
    void actionInvoked(const QString& key, const QString& action, const QString& activationToken);
    void replied(const QString& key, const QString& text);

private slots:
    void onActionInvoked(uint id, const QString& action);
    void onReplied(uint id, const QString& text);
    void onActivationToken(uint id, const QString& token);
    void onClosed(uint id, uint reason);

private:
    void remember(const QString& key, uint id);
    void forget(uint id);

    QStringList m_capabilities;
    QHash<QString, uint> m_ids;
    QHash<uint, QString> m_keys;
    QHash<uint, QString> m_tokens;
    QHash<QString, int> m_shownCounts;
    QHash<QString, QString> m_imageHints;
};

}
