#pragma once

#include <QObject>
#include <QHash>

class ChatItem;
class QListWidget;
class QListWidgetItem;

class ConversationList : public QObject
{
    Q_OBJECT
public:
    explicit ConversationList(QListWidget *list);
    bool contains(const QString &key) const { return m_items.contains(key); }
    void add(const QString &key, int type, qint64 id, const QString &title, const QString &avatar);
    void setPreview(const QString &key, const QString &text, const QString &time, qint64 timestamp);
    void setName(const QString &key, const QString &name);
    void setAvatar(const QString &key, const QString &avatar, const QString &name);
    void setUnread(const QString &key, int count);
    void select(const QString &key);
    void remove(const QString &key);

signals:
    void opened(int type, qint64 id, const QString &name);
    void removalRequested(const QString &key, int type, qint64 id);

private:
    ChatItem *row(const QString &key) const;
    void contextMenu(const QPoint &pos);
    QListWidget *m_list;
    QHash<QString, QListWidgetItem *> m_items;
};
