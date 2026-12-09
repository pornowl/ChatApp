#include "contactmodel.h"

ContactModel::ContactModel(QObject *parent)
    : QAbstractListModel(parent)
{
}

int ContactModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : m_entries.size();
}

QVariant ContactModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_entries.size())
        return QVariant();

    const ContactEntry &e = m_entries.at(index.row());
    switch (role)
    {
    case Qt::DisplayRole:
        return e.name;
    case IdRole: return e.id;
    case TypeRole: return e.type;
    case NameRole: return e.name;
    case SubtitleRole: return e.subtitle;
    case AvatarRole: return e.avatar;
    case OnlineRole: return e.online;
    case RequestRole: return e.request;
    case EmptyRole: return e.empty;
    case BadgeRole: return e.badge;
    case MutedRole: return e.muted;
    default: break;
    }
    return QVariant();
}

void ContactModel::clear()
{
    if (m_entries.isEmpty())
        return;
    beginResetModel();
    m_entries.clear();
    endResetModel();
}

void ContactModel::add(const ContactEntry &entry)
{
    beginInsertRows(QModelIndex(), m_entries.size(), m_entries.size());
    m_entries.append(entry);
    endInsertRows();
}

void ContactModel::addFront(const ContactEntry &entry)
{
    beginInsertRows(QModelIndex(), 0, 0);
    m_entries.prepend(entry);
    endInsertRows();
}

void ContactModel::removeAt(int row)
{
    if (row < 0 || row >= m_entries.size())
        return;
    beginRemoveRows(QModelIndex(), row, row);
    m_entries.removeAt(row);
    endRemoveRows();
}

ContactEntry ContactModel::at(int row) const
{
    if (row < 0 || row >= m_entries.size())
        return ContactEntry();
    return m_entries.at(row);
}

QModelIndex ContactModel::indexOf(int type, qint64 id) const
{
    for (int i = 0; i < m_entries.size(); ++i)
    {
        if (m_entries.at(i).type == type && m_entries.at(i).id == id)
            return index(i);
    }
    return QModelIndex();
}

ContactEntry ContactModel::entryOf(int type, qint64 id) const
{
    const QModelIndex idx = indexOf(type, id);
    return idx.isValid() ? at(idx.row()) : ContactEntry();
}

bool ContactModel::update(int type, qint64 id, const ContactEntry &entry)
{
    const QModelIndex idx = indexOf(type, id);
    if (!idx.isValid())
        return false;

    m_entries[idx.row()] = entry;
    emit dataChanged(idx, idx);
    return true;
}

void ContactModel::setBadge(int type, qint64 id, int badge)
{
    const QModelIndex idx = indexOf(type, id);
    if (!idx.isValid())
        return;
    m_entries[idx.row()].badge = badge;
    emit dataChanged(idx, idx, {BadgeRole});
}
