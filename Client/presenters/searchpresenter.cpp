#include "searchpresenter.h"
#include "contactpresenter.h"
#include "grouppresenter.h"
#include "../services/messageservice.h"
#include "../factories/messagecontent.h"
#include <QDateTime>

// 搜索结果里的时间：今天只显示时分，今年显示月日，跨年显示完整日期
static QString searchResultTime(qint64 ts)
{
    if (ts <= 0)
        return QString();
    const QDateTime dt = QDateTime::fromMSecsSinceEpoch(ts);
    const QDate today = QDate::currentDate();
    if (dt.date() == today)
        return dt.toString(QStringLiteral("HH:mm"));
    if (dt.date().year() == today.year())
        return dt.toString(QStringLiteral("MM-dd HH:mm"));
    return dt.toString(QStringLiteral("yyyy-MM-dd"));
}

QList<SearchPresenter::Result> SearchPresenter::search(const QString &text) const
{
    QList<Result> results;
    const QString keyword = text.trimmed();
    if (keyword.isEmpty() || !m_messageRepo.isOpen())
        return results;

    const auto rows = m_messageRepo.searchMessages(keyword, 100);
    for (const auto &r : rows)
    {
        const bool group = r.peer_type == int(MessageService::ContactType::Group);
        Result item{r.peer_type, r.peer_id, r.local_id};
        if (group)
        {
            Protocol::GroupInfo g;
            m_groupRepo.groupInfo(r.peer_id, g);
            item.name = m_groups.displayName(r.peer_id);
            if (item.name.isEmpty())
                item.name = g.name;
            item.avatar = m_groups.avatar(r.peer_id);
            if (item.avatar.isEmpty())
                item.avatar = g.avatar;
        }
        else
        {
            const auto p = m_contacts.profile(r.peer_id);
            item.name = p.remark.isEmpty() ? (p.nickname.isEmpty() ? p.account : p.nickname) : p.remark;
            item.avatar = p.avatar;
        }
        if (item.name.isEmpty())
            item.name = r.peer_name;
        if (item.name.isEmpty())
            item.name = (group ? QStringLiteral("群聊 #%1") : QStringLiteral("用户 #%1")).arg(r.peer_id);
        item.summary = MessageWidgetFactory::previewText(r.body, r.kind);
        item.summary.replace('\n', ' ').replace('\r', ' ');
        item.time = searchResultTime(r.ts);
        results.append(item);
    }
    return results;
}
