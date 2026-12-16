#pragma once

#include "../store/localstore.h"

class ContactPresenter;
class GroupPresenter;

class SearchPresenter
{
public:
    struct Result {
        int peer_type;
        qint64 peer_id;
        qint64 local_id;
        QString name, avatar, summary, time;
    };

    SearchPresenter(const LocalStore &store, const ContactPresenter &contacts, const GroupPresenter &groups)
        : m_store(store), m_contacts(contacts), m_groups(groups) {}
    QList<Result> search(const QString &text) const;

private:
    const LocalStore &m_store;
    const ContactPresenter &m_contacts;
    const GroupPresenter &m_groups;
};
