#include "contactspanel.h"

#include "ui/profile/avatar.h"
#include "ui/profile/baseprofile.h"
#include "ui/common/elidedlabel.h"
#include "ui/common/theme.h"

#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QResizeEvent>
#include <QScrollBar>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>
#include <functional>

namespace
{
// 折叠按钮右侧的小箭头：折叠朝右，展开朝下
class ArrowIndicator : public QWidget
{
public:
    explicit ArrowIndicator(QWidget *parent = nullptr)
        : QWidget(parent)
    {
        setFixedSize(16, 16);
        setAttribute(Qt::WA_TransparentForMouseEvents, true);
        QObject::connect(&AppTheme::instance(), &AppTheme::modeChanged, this,
                         [this](AppTheme::Mode) { update(); });
    }

    void setExpanded(bool expanded)
    {
        if (m_expanded == expanded)
            return;
        m_expanded = expanded;
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        painter.setPen(QPen(AppTheme::instance().textSecondary(), 1.6,
                            Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));

        const QPointF c = rect().center();
        QPolygonF arrow;
        if (m_expanded)
        {
            arrow << QPointF(c.x() - 4, c.y() - 2)
                  << QPointF(c.x(), c.y() + 2.5)
                  << QPointF(c.x() + 4, c.y() - 2);
        }
        else
        {
            arrow << QPointF(c.x() - 2, c.y() - 4)
                  << QPointF(c.x() + 2.5, c.y())
                  << QPointF(c.x() - 2, c.y() + 4);
        }
        painter.drawPolyline(arrow);
    }

private:
    bool m_expanded = false;
};

// 整行可点击的容器：子控件设了 WA_TransparentForMouseEvents 后，点击会落到这里
class ClickableRow : public QWidget
{
public:
    explicit ClickableRow(QWidget *parent = nullptr)
        : QWidget(parent)
    {
        setObjectName(QStringLiteral("clickableRow"));
        setAttribute(Qt::WA_StyledBackground, true);
        setAttribute(Qt::WA_Hover, true);
        setCursor(Qt::PointingHandCursor);
    }

    std::function<void()> onClick;

protected:
    void mousePressEvent(QMouseEvent *event) override
    {
        if (event->button() == Qt::LeftButton)
        {
            event->accept();
            return;
        }
        QWidget::mousePressEvent(event);
    }

    void mouseReleaseEvent(QMouseEvent *event) override
    {
        if (event->button() == Qt::LeftButton && rect().contains(event->position().toPoint()))
        {
            event->accept();
            if (onClick)
                onClick();
            return;
        }
        QWidget::mouseReleaseEvent(event);
    }
};
}   // namespace

// 折叠区：左侧标题（含数量），最右侧箭头；内容区可按需显示/隐藏
class CollapsibleSection : public QWidget
{
public:
    explicit CollapsibleSection(const QString &title, QWidget *parent = nullptr)
        : QWidget(parent)
    {
        setObjectName(QStringLiteral("collapsibleSection"));

        auto *root = new QVBoxLayout(this);
        root->setContentsMargins(0, 0, 0, 0);
        root->setSpacing(0);

        m_header = new QPushButton(this);
        m_header->setObjectName(QStringLiteral("sectionHeader"));
        m_header->setFlat(true);
        m_header->setMinimumHeight(36);
        m_header->setCursor(Qt::PointingHandCursor);
        m_header->setFocusPolicy(Qt::NoFocus);

        auto *header_layout = new QHBoxLayout(m_header);
        header_layout->setContentsMargins(8, 0, 8, 0);
        header_layout->setSpacing(6);

        m_title = new QLabel(title, m_header);
        m_title->setObjectName(QStringLiteral("sectionTitle"));
        m_title->setAttribute(Qt::WA_TransparentForMouseEvents, true);

        m_arrow = new ArrowIndicator(m_header);
        m_arrow->setAttribute(Qt::WA_TransparentForMouseEvents, true);

        header_layout->addWidget(m_title);
        header_layout->addStretch(1);
        header_layout->addWidget(m_arrow);
        root->addWidget(m_header);

        m_content = new QWidget(this);
        m_content->setObjectName(QStringLiteral("sectionContent"));
        m_content_layout = new QVBoxLayout(m_content);
        m_content_layout->setContentsMargins(6, 0, 0, 4);
        m_content_layout->setSpacing(0);
        root->addWidget(m_content);

        m_content->hide();
        m_arrow->setExpanded(false);

        connect(m_header, &QPushButton::clicked, this, [this]()
        {
            setExpanded(!m_expanded);
        });
    }

    void setTitle(const QString &title)
    {
        m_title->setText(title);
    }

    void setExpanded(bool expanded)
    {
        if (m_expanded == expanded)
            return;
        m_expanded = expanded;
        m_content->setVisible(expanded);
        m_arrow->setExpanded(expanded);
        if (onExpandedChanged)
            onExpandedChanged(expanded);
    }

    bool isExpanded() const { return m_expanded; }
    QVBoxLayout *contentLayout() const { return m_content_layout; }

    std::function<void(bool)> onExpandedChanged;

private:
    QPushButton *m_header = nullptr;
    QLabel *m_title = nullptr;
    ArrowIndicator *m_arrow = nullptr;
    QWidget *m_content = nullptr;
    QVBoxLayout *m_content_layout = nullptr;
    bool m_expanded = false;
};

namespace
{
// 申请行的文字：昵称、固定后缀、群名可能很长。这里按可用宽度给三段分配空间，
// 名字部分分别用省略号收尾，但固定后缀始终保留；短名字不会留下大段空白。
class RequestSentenceWidget : public QWidget
{
public:
    RequestSentenceWidget(const QString &nickname, const QString &suffixText,
                          const QString &groupName, QWidget *parent = nullptr)
        : QWidget(parent)
    {
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);

        auto *layout = new QHBoxLayout(this);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSpacing(0);

        m_nickname = new ElidedLabel(nickname, this);
        m_nickname->setObjectName(QStringLiteral("rowText"));
        m_nickname->setFixedWidth(0);
        m_nickname->setHoverScrollEnabled(true);

        m_suffix = new QLabel(suffixText, this);
        m_suffix->setObjectName(QStringLiteral("rowText"));
        m_suffix->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Preferred);
        m_suffix->setAttribute(Qt::WA_TransparentForMouseEvents, true);

        layout->addWidget(m_nickname);
        layout->addWidget(m_suffix);

        if (!groupName.isEmpty())
        {
            m_group = new ElidedLabel(groupName, this);
            m_group->setObjectName(QStringLiteral("rowText"));
            m_group->setFixedWidth(0);
            layout->addWidget(m_group);
        }
        layout->addStretch(1);

        setToolTip(nickname + suffixText + groupName);
        QTimer::singleShot(0, this, [this]() { relayout(); });
    }

    QSize sizeHint() const override
    {
        return QSize(0, fontMetrics().height());
    }

    QSize minimumSizeHint() const override
    {
        return QSize(0, fontMetrics().height());
    }

protected:
    void resizeEvent(QResizeEvent *event) override
    {
        QWidget::resizeEvent(event);
        relayout();
    }

    void changeEvent(QEvent *event) override
    {
        QWidget::changeEvent(event);
        if (event->type() == QEvent::FontChange
            || event->type() == QEvent::StyleChange
            || event->type() == QEvent::Polish)
        {
            relayout();
        }
    }

private:
    static int naturalWidth(ElidedLabel *label)
    {
        return label->fontMetrics().horizontalAdvance(label->fullText());
    }

    void relayout()
    {
        if (!m_nickname || !m_suffix)
            return;

        m_nickname->ensurePolished();
        m_suffix->ensurePolished();
        if (m_group)
            m_group->ensurePolished();

        const int available = width();
        const int suffix_width = m_suffix->sizeHint().width();
        const int names_available = qMax(0, available - suffix_width);
        const int nickname_width = naturalWidth(m_nickname);

        int nick_w = 0;
        int group_w = 0;
        if (!m_group)
        {
            nick_w = qMin(nickname_width, names_available);
        }
        else
        {
            const int group_width = naturalWidth(m_group);
            const int min_side = 24;

            if (nickname_width + group_width <= names_available)
            {
                nick_w = nickname_width;
                group_w = group_width;
            }
            else if (group_width <= names_available - qMin(nickname_width, min_side))
            {
                // 群名能完整放下，昵称吃掉剩余空间
                group_w = group_width;
                nick_w = qMin(nickname_width, names_available - group_w);
            }
            else if (nickname_width <= names_available - min_side)
            {
                // 昵称能完整放下，群名吃掉剩余空间
                nick_w = nickname_width;
                group_w = names_available - nick_w;
            }
            else
            {
                // 两边都很长：各自保留一点空间后按原始宽度比例分配
                const int min_nick = qMin(nickname_width, min_side);
                const int min_group = qMin(group_width, min_side);
                if (names_available <= min_nick + min_group)
                {
                    const int total = qMax(1, nickname_width + group_width);
                    nick_w = names_available * nickname_width / total;
                    group_w = names_available - nick_w;
                }
                else
                {
                    const int extra = names_available - min_nick - min_group;
                    const int nick_rest = qMax(0, nickname_width - min_nick);
                    const int group_rest = qMax(0, group_width - min_group);
                    const int rest = qMax(1, nick_rest + group_rest);
                    nick_w = min_nick + extra * nick_rest / rest;
                    group_w = names_available - nick_w;
                }
            }
        }

        m_nickname->setFixedWidth(qMax(0, nick_w));
        if (m_group)
            m_group->setFixedWidth(qMax(0, group_w));
        m_suffix->setFixedWidth(suffix_width);
    }

    ElidedLabel *m_nickname = nullptr;
    QLabel *m_suffix = nullptr;
    ElidedLabel *m_group = nullptr;
};

// 一条可展开的申请：上面一行是“xxx想添加你为好友”/“xxx想加入群聊yyy”，
// 点击后下面展开 BaseProfile、申请留言和同意/拒绝按钮。
class RequestItemWidget : public QWidget
{
public:
    RequestItemWidget(const QString &nickname, const QString &account,
                      const QString &avatar, const QString &message,
                      const QString &actionSuffix, const QString &groupName,
                      bool expanded, QWidget *parent = nullptr)
        : QWidget(parent)
    {
        auto *root = new QVBoxLayout(this);
        root->setContentsMargins(0, 0, 0, 0);
        root->setSpacing(0);

        m_header = new ClickableRow(this);
        auto *header_layout = new QHBoxLayout(m_header);
        header_layout->setContentsMargins(8, 8, 8, 8);
        header_layout->setSpacing(0);

        const QString display_name = nickname.isEmpty()
                                         ? (account.isEmpty() ? QStringLiteral("未知用户")
                                                              : account)
                                         : nickname;
        auto *sentence = new RequestSentenceWidget(display_name, actionSuffix,
                                                   groupName, m_header);
        header_layout->addWidget(sentence, 1);
        root->addWidget(m_header);

        m_detail = new QWidget(this);
        auto *detail_layout = new QVBoxLayout(m_detail);
        detail_layout->setContentsMargins(8, 0, 8, 8);
        detail_layout->setSpacing(6);

        auto *profile = new BaseProfile(m_detail);
        profile->setPermissions(false, false, false);
        profile->setInfo(avatar, display_name,
                         account.isEmpty() ? QStringLiteral("账号未知")
                                           : QStringLiteral("账号：%1").arg(account));
        detail_layout->addWidget(profile);

        auto *message_label = new QLabel(
            message.isEmpty() ? QStringLiteral("申请留言：（无留言）")
                              : QStringLiteral("申请留言：%1").arg(message),
            m_detail);
        message_label->setObjectName(QStringLiteral("requestMessage"));
        message_label->setWordWrap(true);
        message_label->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        detail_layout->addWidget(message_label);

        auto *buttons = new QHBoxLayout();
        buttons->setContentsMargins(0, 0, 0, 0);
        buttons->setSpacing(8);
        buttons->addStretch(1);

        m_reject = new QPushButton(QStringLiteral("拒绝"), m_detail);
        m_reject->setObjectName(QStringLiteral("rejectButton"));
        m_reject->setCursor(Qt::PointingHandCursor);
        m_reject->setFixedHeight(28);

        m_accept = new QPushButton(QStringLiteral("同意"), m_detail);
        m_accept->setObjectName(QStringLiteral("acceptButton"));
        m_accept->setCursor(Qt::PointingHandCursor);
        m_accept->setFixedHeight(28);

        buttons->addWidget(m_reject);
        buttons->addWidget(m_accept);
        detail_layout->addLayout(buttons);
        root->addWidget(m_detail);

        m_expanded = expanded;
        m_detail->setVisible(expanded);

        m_header->onClick = [this]()
        {
            m_expanded = !m_expanded;
            m_detail->setVisible(m_expanded);
            if (onExpandedChanged)
                onExpandedChanged(m_expanded);
        };

        connect(m_accept, &QPushButton::clicked, this, [this]()
        {
            if (onAccept)
                onAccept();
        });
        connect(m_reject, &QPushButton::clicked, this, [this]()
        {
            if (onReject)
                onReject();
        });
    }

    std::function<void(bool)> onExpandedChanged;
    std::function<void()> onAccept;
    std::function<void()> onReject;

private:
    ClickableRow *m_header = nullptr;
    QWidget *m_detail = nullptr;
    QPushButton *m_accept = nullptr;
    QPushButton *m_reject = nullptr;
    bool m_expanded = false;
};

void clearLayoutBox(QVBoxLayout *layout)
{
    while (QLayoutItem *item = layout->takeAt(0))
    {
        if (QWidget *widget = item->widget())
        {
            widget->hide();
            widget->deleteLater();
        }
        delete item;
    }
}

void addEmptyHint(QWidget *parent, QVBoxLayout *layout, const QString &text)
{
    auto *hint = new QLabel(text, parent);
    hint->setObjectName(QStringLiteral("emptyHint"));
    hint->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    layout->addWidget(hint);
}

QString friendDisplayName(const Protocol::FriendInfo &friend_info)
{
    return !friend_info.remark.isEmpty()
               ? friend_info.remark
               : (friend_info.nickname.isEmpty() ? friend_info.account
                                                : friend_info.nickname);
}
}   // namespace

ContactsPanel::ContactsPanel(QWidget *parent)
    : QScrollArea(parent)
{
    setObjectName(QStringLiteral("contactsPanel"));
    setWidgetResizable(true);
    setFrameShape(QFrame::NoFrame);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    // 给 viewport 独立对象名并只对 viewport 设背景，避免无选择器样式把子按钮的背景也刷白
    viewport()->setObjectName(QStringLiteral("contactsViewport"));

    m_content = new QWidget(this);
    m_content->setObjectName(QStringLiteral("contactsContent"));
    m_root_layout = new QVBoxLayout(m_content);
    m_root_layout->setContentsMargins(2, 2, 2, 6);
    m_root_layout->setSpacing(2);

    m_applications = new CollapsibleSection(QStringLiteral("申请列表"), m_content);
    m_friend_requests = new CollapsibleSection(QStringLiteral("好友申请（0）"), m_content);
    m_group_requests = new CollapsibleSection(QStringLiteral("入群申请（0）"), m_content);

    m_applications->contentLayout()->addWidget(m_friend_requests);
    m_applications->contentLayout()->addWidget(m_group_requests);

    m_groups = new CollapsibleSection(QStringLiteral("群聊（0）"), m_content);
    m_friends = new CollapsibleSection(QStringLiteral("我的好友（0）"), m_content);

    m_root_layout->addWidget(m_applications);
    m_root_layout->addWidget(m_groups);
    m_root_layout->addWidget(m_friends);
    m_root_layout->addStretch(1);
    setWidget(m_content);

    m_applications->onExpandedChanged = [this](bool expanded)
    {
        if (!expanded)
            return;
        emit friendRequestsRefreshRequested();
        emit groupRequestsRefreshRequested();
    };
    m_friend_requests->onExpandedChanged = [this](bool expanded)
    {
        if (expanded)
            emit friendRequestsRefreshRequested();
    };
    m_group_requests->onExpandedChanged = [this](bool expanded)
    {
        if (expanded)
            emit groupRequestsRefreshRequested();
    };

    connect(&AppTheme::instance(), &AppTheme::modeChanged, this,
            [this](AppTheme::Mode) { applyTheme(); });

    applyTheme();
}

void ContactsPanel::applyTheme()
{
    const AppTheme &t = AppTheme::instance();
    const QString panel = t.css(t.panelBg());
    const QString text_primary = t.css(t.textPrimary());
    const QString text_secondary = t.css(t.textSecondary());
    const QString muted = t.css(t.mutedText());
    const QString border = t.css(t.borderColor());
    const QString hover = t.css(t.hoverBg());
    const QString accent = t.css(t.accent());
    const QString accent_hover = t.css(t.accent().darker(112));

    viewport()->setStyleSheet(
        QStringLiteral("QWidget#contactsViewport { background:%1; }").arg(panel));
    setStyleSheet(QStringLiteral(
        "QScrollArea#contactsPanel { background:%1; border:none; }"
        "QWidget#contactsContent { background:%1; }"
        "QWidget#collapsibleSection { background:transparent; }"
        "QWidget#sectionContent { background:transparent; }"
        "QPushButton#sectionHeader { border:none; background:transparent; }"
        "QPushButton#sectionHeader:hover { background:%2; border-radius:6px; }"
        "QLabel#sectionTitle { color:%3; font-size:13px; font-weight:bold; }"
        "QLabel#rowText { color:%3; font-size:13px; }"
        "QLabel#emptyHint { color:%4; font-size:12px; padding:6px 8px; }"
        "QLabel#requestMessage { color:%5; font-size:12px; }"
        "QWidget#clickableRow { background:transparent; border-bottom:1px solid %6; }"
        "QWidget#clickableRow:hover { background:%2; }"
        "QPushButton#acceptButton { background:%7; color:#ffffff; border:none;"
        " border-radius:5px; padding:4px 14px; font-size:12px; }"
        "QPushButton#acceptButton:hover { background:%8; }"
        "QPushButton#rejectButton { background:%1; color:%5; border:1px solid %6;"
        " border-radius:5px; padding:4px 14px; font-size:12px; }"
        "QPushButton#rejectButton:hover { background:%2; }")
        .arg(panel, hover, text_primary, muted, text_secondary, border, accent, accent_hover));

    verticalScrollBar()->setStyleSheet(t.scrollBarStyle());
}

void ContactsPanel::setFriends(const QList<Protocol::FriendInfo> &friends)
{
    m_friends->setTitle(QStringLiteral("我的好友（%1）").arg(friends.size()));

    QVBoxLayout *layout = m_friends->contentLayout();
    clearLayoutBox(layout);

    if (friends.isEmpty())
    {
        addEmptyHint(m_friends, layout, QStringLiteral("暂无好友"));
        return;
    }

    QList<Protocol::FriendInfo> ordered = friends;
    std::sort(ordered.begin(), ordered.end(),
              [](const Protocol::FriendInfo &a, const Protocol::FriendInfo &b)
    {
        const int cmp = QString::compare(friendDisplayName(a), friendDisplayName(b),
                                         Qt::CaseSensitive);
        if (cmp != 0)
            return cmp < 0;
        return a.id < b.id;
    });

    for (const Protocol::FriendInfo &friend_info : ordered)
    {
        const QString display = friendDisplayName(friend_info);

        auto *row = new ClickableRow;
        auto *row_layout = new QVBoxLayout(row);
        row_layout->setContentsMargins(0, 0, 0, 0);
        row_layout->setSpacing(0);

        auto *profile = new BaseProfile(row);
        profile->setCompact(true);
        profile->setPermissions(false, false, false);
        profile->setInfo(friend_info.avatar, display,
                         friend_info.signature.isEmpty()
                             ? QStringLiteral("暂无个性签名")
                             : friend_info.signature);
        profile->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);

        row_layout->addWidget(profile);
        row->onClick = [this, id = friend_info.id]()
        {
            emit friendActivated(id);
        };
        layout->addWidget(row);
    }
}

void ContactsPanel::setGroups(const QList<ContactGroupItem> &groups)
{
    m_groups->setTitle(QStringLiteral("群聊（%1）").arg(groups.size()));

    QVBoxLayout *layout = m_groups->contentLayout();
    clearLayoutBox(layout);

    if (groups.isEmpty())
    {
        addEmptyHint(m_groups, layout, QStringLiteral("暂无群聊"));
        return;
    }

    QList<ContactGroupItem> ordered = groups;
    std::sort(ordered.begin(), ordered.end(),
              [](const ContactGroupItem &a, const ContactGroupItem &b)
    {
        const QString an = a.name.isEmpty() ? QStringLiteral("群聊 #%1").arg(a.id) : a.name;
        const QString bn = b.name.isEmpty() ? QStringLiteral("群聊 #%1").arg(b.id) : b.name;
        const int cmp = QString::compare(an, bn, Qt::CaseSensitive);
        if (cmp != 0)
            return cmp < 0;
        return a.id < b.id;
    });

    for (const ContactGroupItem &group : ordered)
    {
        const QString display = group.name.isEmpty()
                                    ? QStringLiteral("群聊 #%1").arg(group.id)
                                    : group.name;

        auto *row = new ClickableRow;
        auto *row_layout = new QHBoxLayout(row);
        row_layout->setContentsMargins(8, 8, 8, 8);
        row_layout->setSpacing(10);

        auto *avatar = new QLabel(row);
        avatar->setFixedSize(40, 40);
        avatar->setPixmap(Avatar::pixmap(group.avatar, 40, display, avatar->devicePixelRatioF()));
        avatar->setAttribute(Qt::WA_TransparentForMouseEvents, true);

        auto *name = new ElidedLabel(display, row);
        name->setObjectName(QStringLiteral("rowText"));
        name->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        name->setAttribute(Qt::WA_TransparentForMouseEvents, true);
        name->setToolTip(display);

        row_layout->addWidget(avatar);
        row_layout->addWidget(name, 1);
        row->onClick = [this, id = group.id]()
        {
            emit groupActivated(id);
        };
        layout->addWidget(row);
    }
}

void ContactsPanel::setFriendRequests(const QList<ContactFriendRequestItem> &requests)
{
    m_friend_requests->setTitle(QStringLiteral("好友申请（%1）").arg(requests.size()));

    QSet<qint64> current;
    for (const ContactFriendRequestItem &request : requests)
        current.insert(request.from_id);
    m_expanded_friend_requests.intersect(current);

    QVBoxLayout *layout = m_friend_requests->contentLayout();
    clearLayoutBox(layout);

    if (requests.isEmpty())
    {
        addEmptyHint(m_friend_requests, layout, QStringLiteral("暂无待处理的好友申请"));
        return;
    }

    for (const ContactFriendRequestItem &request : requests)
    {
        auto *item = new RequestItemWidget(
            request.nickname, request.account, request.avatar, request.message,
            QStringLiteral("想添加你为好友"), QString(),
            m_expanded_friend_requests.contains(request.from_id));
        item->onExpandedChanged = [this, id = request.from_id](bool expanded)
        {
            if (expanded)
                m_expanded_friend_requests.insert(id);
            else
                m_expanded_friend_requests.remove(id);
        };
        item->onAccept = [this, id = request.from_id]()
        {
            emit friendRequestReplied(id, true);
        };
        item->onReject = [this, id = request.from_id]()
        {
            emit friendRequestReplied(id, false);
        };
        layout->addWidget(item);
    }
}

void ContactsPanel::setGroupRequests(const QList<ContactGroupRequestItem> &requests)
{
    m_group_requests->setTitle(QStringLiteral("入群申请（%1）").arg(requests.size()));

    QSet<QString> current;
    for (const ContactGroupRequestItem &request : requests)
        current.insert(QStringLiteral("%1|%2").arg(request.group_id).arg(request.from_id));
    m_expanded_group_requests.intersect(current);

    QVBoxLayout *layout = m_group_requests->contentLayout();
    clearLayoutBox(layout);

    if (requests.isEmpty())
    {
        addEmptyHint(m_group_requests, layout, QStringLiteral("暂无待处理的入群申请"));
        return;
    }

    for (const ContactGroupRequestItem &request : requests)
    {
        const QString key = QStringLiteral("%1|%2").arg(request.group_id).arg(request.from_id);
        const QString group_name = request.group_name.isEmpty()
                                       ? QStringLiteral("群聊 #%1").arg(request.group_id)
                                       : request.group_name;

        auto *item = new RequestItemWidget(
            request.nickname, request.account, request.avatar, request.message,
            QStringLiteral("想加入群聊"), group_name,
            m_expanded_group_requests.contains(key));
        item->onExpandedChanged = [this, key](bool expanded)
        {
            if (expanded)
                m_expanded_group_requests.insert(key);
            else
                m_expanded_group_requests.remove(key);
        };
        item->onAccept = [this, group_id = request.group_id, from_id = request.from_id]()
        {
            emit groupRequestReplied(group_id, from_id, true);
        };
        item->onReject = [this, group_id = request.group_id, from_id = request.from_id]()
        {
            emit groupRequestReplied(group_id, from_id, false);
        };
        layout->addWidget(item);
    }
}
