#include "detailpagecontroller.h"
#include "detailwindow.h"
#include "presenters/contactpresenter.h"
#include "presenters/grouppresenter.h"
#include "ui/profile/groupdetail.h"
#include "ui/profile/frienddetail.h"
#include "ui/dialogs/confirmdialog.h"
#include "ui/dialogs/invitefriendsdialog.h"
#include "ui/dialogs/memberprofiledialog.h"
#include "ui/common/theme.h"
#include "ui/common/windoweffects.h"

#include <QApplication>
#include <QMouseEvent>
#include <QSizeGrip>
#include <QToolTip>

DetailPageController::DetailPageController(QWidget *anchor, QWidget *input, const SelfInfo &self,
                                           ContactPresenter &contacts, GroupPresenter &groups)
    : QObject(anchor->window()), m_anchor(anchor), m_input(input), m_host(anchor->window()),
      m_my_info(self), m_contacts(contacts), m_groups(groups)
{
    // 详情页放到聊天区右侧的无边框浮层里
    m_detail_window = new DetailWindow(m_host);
    m_detail_window->hide();

    // 群聊详情
    m_group_detail = new GroupDetailWidget(m_detail_window);
    m_detail_window->addPage(m_group_detail, false);
    connect(m_group_detail, &GroupDetailWidget::backRequested, this, &DetailPageController::returnToChat);
    connect(m_group_detail, &GroupDetailWidget::groupNameSubmitted,
            this, &DetailPageController::onGroupNameSubmitted);
    connect(m_group_detail, &GroupDetailWidget::groupTitleSubmitted, this,
            [this](const QString &name)
    {
        m_groups.rename(m_detail_group_id, name, m_groups.avatar(m_detail_group_id));
    });
    connect(m_group_detail, &GroupDetailWidget::groupAvatarSubmitted, this,
            [this](const QString &avatar)
    {
        if (!avatar.isEmpty())
            m_groups.rename(m_detail_group_id, m_groups.name(m_detail_group_id), avatar);
    });
    connect(m_group_detail, &GroupDetailWidget::myNicknameSubmitted,
            this, &DetailPageController::onMyNicknameSubmitted);
    connect(m_group_detail, &GroupDetailWidget::inviteRequested,
            this, &DetailPageController::inviteFriendsToGroup);
    connect(m_group_detail, &GroupDetailWidget::memberClicked,
            this, &DetailPageController::showGroupMemberInfo);
    connect(m_group_detail, &GroupDetailWidget::leaveRequested,
            this, &DetailPageController::onLeaveGroup);

    m_friend_detail = new FriendDetailWidget(m_detail_window);
    m_detail_window->addPage(m_friend_detail, false);
    connect(m_friend_detail, &FriendDetailWidget::backRequested,
            this, &DetailPageController::returnToChat);
    connect(m_friend_detail, &FriendDetailWidget::deleteRequested,
            this, &DetailPageController::onDeleteFriend);
    connect(m_friend_detail, &FriendDetailWidget::settingsRequested,
            this, [this](qint64 uid, const QString &remark, bool muted, bool blocked)
    {
        m_friend_detail->showStatus(QStringLiteral("正在保存..."));
        m_contacts.settings(uid, remark, muted, blocked);
    });
    bindContacts();
    bindGroups();
}

void DetailPageController::bindContacts()
{
    connect(&m_contacts, &ContactPresenter::presence, this, [this](qint64 uid, bool online) {
        if (m_group_members.contains(uid))
        {
            m_group_members[uid].online = online;
            if (m_detail_group_id > 0)
                m_group_detail->setMemberPresence(uid, online);
        }
    });
    connect(&m_contacts, &ContactPresenter::removed, this,
            [this](qint64 uid, bool ok, const QString &error) {
        if (m_detail_friend_id == uid)
        {
            if (ok)
                returnToChat();
            else
            {
                m_friend_detail->setDeleteEnabled(true);
                m_friend_detail->showStatus(error, true);
            }
        }
        QToolTip::showText(QCursor::pos(), ok ? tr("已删除好友") : error, m_host, QRect(), 3000);
    });
    connect(&m_contacts, &ContactPresenter::profileReady, this,
            [this](const Protocol::FriendInfo &f) {
        const auto name = f.remark.isEmpty() ? (f.nickname.isEmpty() ? f.account : f.nickname) : f.remark;
        if (m_detail_friend_id == f.id)
        {
            m_friend_detail->setFriend(f.id, f.account, name, f.avatar);
            m_friend_detail->setProfileDetails(f.signature, f.remark, f.muted, f.blocked);
            m_detail_window->reposition(m_anchor);
        }
    });
    connect(&m_contacts, &ContactPresenter::settingsSaved, this,
            [this](const Protocol::FriendSettingsResult &r) {
        if (m_detail_friend_id == r.uid)
            m_friend_detail->showStatus(r.ok ? tr("好友设置已保存") : r.err, !r.ok);
    });
}

void DetailPageController::bindGroups()
{
    connect(&m_groups, &GroupPresenter::status, this, [this](qint64 id, const QString &text, bool error) {
        if (m_detail_group_id == id && id > 0)
            m_group_detail->showStatus(text, error);
    });
    connect(&m_groups, &GroupPresenter::listReady, this, [this](const QList<Protocol::GroupInfo> &groups) {
        if (m_detail_group_id <= 0)
            return;
        for (const auto &g : groups)
        {
            if (m_detail_group_id == g.group_id)
            {
                m_group_detail->setGroupRemark(m_groups.remark(g.group_id));
                m_groups.requestProfile(g.group_id);
                return;
            }
        }
        returnToChat();
    });
    connect(&m_groups, &GroupPresenter::membersReady, this,
            [this](const Protocol::GroupMemberListResult &r) {
        if (m_detail_group_id == r.group_id)
        {
            m_group_members.clear();
            for (const auto &member : r.members)
                m_group_members.insert(member.user_id, member);
            m_group_detail->setGroupInfo(r.group_name, r.owner_id, r.members.size(), r.group_avatar);
            m_group_detail->setMembers(r.members);
            m_group_detail->setMyNickname(m_groups.nickname(r.group_id, m_my_info.nickname));
            m_detail_window->reposition(m_anchor);
        }
    });
    connect(&m_groups, &GroupPresenter::departed, this, [this](qint64 id, bool dissolved) {
        if (m_detail_group_id == id)
            returnToChat();
        QToolTip::showText(QCursor::pos(), dissolved ? tr("群聊已解散") : tr("已退出群聊"), m_host, QRect(), 3000);
    });
    connect(&m_groups, &GroupPresenter::infoChanged, this, [this](qint64 id) {
        if (m_detail_group_id == id)
        {
            const auto g = m_groups.info(id);
            m_group_detail->setGroupInfo(g.name, g.owner_id, g.member_count, g.avatar);
        }
    });
    connect(&m_groups, &GroupPresenter::nicknameError, this, [this](qint64 id, const QString &error) {
        if (m_detail_group_id == id)
            m_group_detail->setMyNicknameError(error);
    });
    connect(&m_groups, &GroupPresenter::nicknameSaving, this, [this](qint64 id) {
        if (m_detail_group_id == id)
            m_group_detail->setMyNicknameHint(tr("正在保存…"));
    });
    connect(&m_groups, &GroupPresenter::nicknameSaved, this, [this](qint64 id, const QString &name) {
        if (m_detail_group_id == id)
        {
            m_group_detail->setMyNickname(name);
            m_group_detail->endMyNicknameEdit();
        }
    });
}

void DetailPageController::applyTheme()
{
    const auto &t = AppTheme::instance();
    m_detail_window->setStyleSheet(QStringLiteral(
        "QWidget#detailWindow { background:%1; border:1px solid %2; }")
        .arg(t.css(t.cardBg()), t.css(t.borderColor())));
    WindowEffects::apply(m_detail_window, t.isDark(), false);
}

void DetailPageController::openGroup(qint64 id, const QString &fallback)
{
    if (id <= 0)
        return;
    dismiss();
    m_detail_group_id = id;
    // 先用群列表里的信息垫一下，成员列表到了再刷新
    const QString name = m_groups.name(m_detail_group_id, fallback);
    m_group_detail->setGroup(m_detail_group_id, m_my_info.uid);
    m_group_detail->setGroupInfo(name, m_groups.info(m_detail_group_id).owner_id,
                                 m_groups.info(m_detail_group_id).member_count,
                                 m_groups.avatar(m_detail_group_id));
    const QString remark = m_groups.remark(m_detail_group_id);
    m_group_detail->setGroupRemark(remark);
    m_group_detail->setMyNickname(m_groups.nickname(m_detail_group_id, m_my_info.nickname));

    m_detail_window->setCurrentPage(m_group_detail);
    qApp->installEventFilter(this);
    m_detail_window->showAt(m_anchor);
    m_groups.requestProfile(m_detail_group_id);
}

void DetailPageController::openFriend(qint64 id, const QString &fallback)
{
    if (id <= 0)
        return;
    dismiss();
    m_detail_friend_id = id;
    const auto profile = m_contacts.profile(m_detail_friend_id);
    const QString account = profile.account.isEmpty() ? fallback : profile.account;
    const QString name = profile.remark.isEmpty() ? profile.nickname : profile.remark;
    m_friend_detail->setFriend(m_detail_friend_id, account, name.isEmpty() ? account : name, profile.avatar);
    m_friend_detail->setProfileDetails(profile.signature, profile.remark, profile.muted, profile.blocked);
    m_detail_window->setCurrentPage(m_friend_detail);
    qApp->installEventFilter(this);
    m_detail_window->showAt(m_anchor);
}

void DetailPageController::dismiss()
{
    qApp->removeEventFilter(this);
    m_detail_friend_id = 0;
    m_detail_group_id = 0;
    m_group_members.clear();
    m_detail_window->hide();
}

void DetailPageController::returnToChat()
{
    dismiss();
    m_input->setFocus();
}

bool DetailPageController::eventFilter(QObject *watched, QEvent *event)
{
    if (event->type() == QEvent::Move || event->type() == QEvent::Resize)
    {
        if (watched == m_host || watched == m_anchor)
            m_detail_window->reposition(m_anchor);
    }
    else if (event->type() == QEvent::KeyPress)
    {
        auto *key = static_cast<QKeyEvent *>(event);
        auto *widget = qobject_cast<QWidget *>(watched);
        if (key->key() == Qt::Key_Escape && widget
            && (widget->window() == m_host || widget->window() == m_detail_window))
        {
            returnToChat();
            return true;
        }
    }
    else if (event->type() == QEvent::MouseButtonPress)
    {
        auto *clicked = qobject_cast<QWidget *>(watched);
        if (!clicked || clicked->window() == m_detail_window || qobject_cast<QDialog *>(clicked->window())
            || qobject_cast<QSizeGrip *>(clicked))
            return false;
        const auto pos = static_cast<QMouseEvent *>(event)->globalPosition().toPoint();
        const auto local = m_host->mapFromGlobal(pos);
        const auto bounds = m_host->rect();
        if (!bounds.contains(local) || bounds.adjusted(10, 10, -10, -10).contains(local))
            dismiss();
    }
    return false;
}

void DetailPageController::onDeleteFriend(qint64 uid)
{
    if (uid <= 0 || uid != m_detail_friend_id)
        return;

    ConfirmDialog confirm(QStringLiteral("删除好友"),
                          QStringLiteral("确定删除该好友吗？聊天记录不会删除。"),
                          QStringLiteral("删除"), m_detail_window);
    if (confirm.exec() != QDialog::Accepted)
        return;

    m_friend_detail->setDeleteEnabled(false);
    m_friend_detail->showStatus(QStringLiteral("正在删除..."));

    m_contacts.remove(uid);
}

void DetailPageController::onLeaveGroup()
{
    if (m_detail_group_id <= 0)
        return;

    const qint64 group_id = m_detail_group_id;
    const bool is_owner = m_groups.info(group_id).owner_id == m_my_info.uid;

    if (is_owner)
    {
        ConfirmDialog confirm(QStringLiteral("解散群聊"),
                              QStringLiteral("确定解散该群聊吗？解散后所有成员将被移出，群聊不可恢复。"),
                              QStringLiteral("解散"), m_detail_window);
        if (confirm.exec() != QDialog::Accepted)
            return;

        m_group_detail->showStatus(QStringLiteral("正在解散..."));

        m_groups.dissolve(group_id);
        return;
    }

    ConfirmDialog confirm(QStringLiteral("退出群聊"),
                          QStringLiteral("确定退出该群聊吗？聊天记录不会删除。"),
                          QStringLiteral("退出"), m_detail_window);
    if (confirm.exec() != QDialog::Accepted)
        return;

    m_group_detail->showStatus(QStringLiteral("正在退出..."));

    m_groups.leave(group_id);
}

void DetailPageController::showGroupMemberInfo(qint64 user_id)
{
    if (!m_group_members.contains(user_id))
        return;

    const Protocol::GroupMemberInfo member = m_group_members.value(user_id);
    const qint64 group_id = m_detail_group_id;
    const qint64 owner_id = m_groups.info(group_id).owner_id;
    const bool can_manage = owner_id == m_my_info.uid
                            && user_id != m_my_info.uid
                            && user_id != owner_id;

    MemberProfileDialog dlg(member, can_manage, can_manage, m_detail_window);
    if (dlg.exec() != QDialog::Accepted)
        return;

    const QString shown = member.group_nickname.isEmpty() ? member.nickname
                                                          : member.group_nickname;
    if (dlg.transferRequested())
    {
        ConfirmDialog confirm(QStringLiteral("转移群主"),
                              QStringLiteral("确定将群主身份转移给 %1 吗？转移后你将成为普通成员。")
                                  .arg(shown),
                              QStringLiteral("转移"), m_detail_window);
        if (confirm.exec() != QDialog::Accepted)
            return;

        m_group_detail->showStatus(QStringLiteral("正在转移群主..."));
        m_groups.transfer(group_id, user_id);
        return;
    }

    if (!dlg.removeRequested())
        return;

    ConfirmDialog confirm(QStringLiteral("移出群聊"),
                          QStringLiteral("确定将 %1 移出群聊吗？聊天记录不会删除。").arg(shown),
                          QStringLiteral("移出"), m_detail_window);
    if (confirm.exec() != QDialog::Accepted)
        return;

    m_group_detail->showStatus(QStringLiteral("正在移出..."));
    m_groups.removeMember(group_id, user_id);
}

void DetailPageController::onGroupNameSubmitted(const QString &name)
{
    if (m_detail_group_id <= 0)
        return;

    const QString remark = name.trimmed();
    if (!m_groups.setRemark(m_detail_group_id, remark))
    {
        m_group_detail->showStatus(tr("群备注保存失败，请检查本地数据库后重试"), true);
        return;
    }

    m_group_detail->setGroupRemark(remark);
    m_group_detail->endGroupNameEdit();
    m_group_detail->showStatus(remark.isEmpty()
                                   ? QStringLiteral("群备注已清除")
                                   : QStringLiteral("群备注已保存"));

}

void DetailPageController::onMyNicknameSubmitted(const QString &nickname)
{
    if (m_detail_group_id > 0)
        m_groups.setNickname(m_detail_group_id, nickname, m_my_info.nickname, m_group_members);
}

void DetailPageController::inviteFriendsToGroup()
{
    if (!m_groups.canInvite(m_detail_group_id))
        return;

    const auto candidates = m_contacts.inviteCandidates();
    const qint64 group_id = m_detail_group_id;
    QSet<qint64> member_ids;
    for (auto it = m_group_members.constBegin(); it != m_group_members.constEnd(); ++it)
        member_ids.insert(it.key());
    InviteFriendsDialog dlg(candidates, member_ids, m_detail_window);
    if (dlg.exec() != QDialog::Accepted)
        return;

    const QList<qint64> selected = dlg.selectedIds();
    if (selected.isEmpty())
        return;

    m_groups.invite(group_id, selected, m_my_info.nickname);
}
