#ifndef CONTACTMODEL_H
#define CONTACTMODEL_H

#include <QAbstractListModel>
#include <QList>
#include <QString>

struct ContactEntry
{
    int type = 0;              // 0=好友 1=群
    qint64 id = 0;
    QString name;
    QString subtitle;
    QString avatar;
    bool online = false;
    bool request = false;      // 好友申请 / 群申请入口
    bool empty = false;        // 空状态占位
    int badge = 0;
    bool muted = false;
};

class ContactModel : public QAbstractListModel
{
    Q_OBJECT

public:
    enum Roles
    {
        IdRole = Qt::UserRole + 1,
        TypeRole,
        NameRole,
        SubtitleRole,
        AvatarRole,
        OnlineRole,
        RequestRole,
        EmptyRole,
        BadgeRole,
        MutedRole
    };

    explicit ContactModel(QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;

    void clear();
    void add(const ContactEntry &entry);
    void addFront(const ContactEntry &entry);
    void removeAt(int row);
    int count() const { return m_entries.size(); }
    ContactEntry at(int row) const;
    QModelIndex indexOf(int type, qint64 id) const;
    ContactEntry entryOf(int type, qint64 id) const;
    bool update(int type, qint64 id, const ContactEntry &entry);
    void setBadge(int type, qint64 id, int badge);

private:
    QList<ContactEntry> m_entries;
};

#endif // CONTACTMODEL_H
