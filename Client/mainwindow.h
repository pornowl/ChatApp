#ifndef MAINWINDOW_H
#define MAINWINDOW_H

#include <QWidget>
#include <QListWidgetItem>
#include <QHash>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QImage>
#include <QByteArray>

#include "protocol.h"
#include "selfinfo.h"
#include "net/chatclient.h"
#include "chatitem.h"
#include "groupdetail.h"
#include "frienddetail.h"
#include "store/localstore.h"

class TextBubble;
class QToolButton;
class QPushButton;
class QTimer;
class QDialog;
class QLabel;
class QResizeEvent;
class QShowEvent;
class QDragEnterEvent;
class QDropEvent;
class QEvent;
class QSizeGrip;
class WindowTitleBar;
class QButtonGroup;
class QModelIndex;
class QListView;
class QListWidget;
class QSplitter;
class ContactModel;
class AddFriendDialog;
class UserProfilePopup;
class DetailWindow;
class GroupDetailWidget;
class FriendDetailWidget;

namespace Ui {
class MainWindow;
}

class MainWindow : public QWidget
{
    Q_OBJECT

public:
    struct PendingSend
    {
        QString request_id;
        Protocol::MessageType type = Protocol::MessageType::Unknown;
        QJsonObject data;
        int peer_type = 0;
        qint64 peer_id = 0;
        QString body;
        qint64 ts = 0;
        int kind = 0;
        int attempts = 0;
    };

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
    bool nativeEvent(const QByteArray &eventType, void *message, qintptr *result) override;
    void resizeEvent(QResizeEvent *event) override;
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dropEvent(QDropEvent *event) override;
    void changeEvent(QEvent *event) override;

public:
    enum class ContactType
    {
        Friend = 0,
        Group  = 1,
    };

    static constexpr int RoleId   = Qt::UserRole;
    static constexpr int RoleType = Qt::UserRole + 1;
    static constexpr int RoleName = Qt::UserRole + 2;
    static constexpr int RoleLocalId = Qt::UserRole + 3;   // 搜索结果对应的本地消息 id

    static constexpr int StateNone = -100;
    static constexpr qint64 RequestEntryId      = -1;
    static constexpr qint64 GroupRequestEntryId = -2;

    static constexpr int ChatListWidth  = 220;
    static constexpr int ContactsWidth  = 280;
    static constexpr int SendTimeoutMs  = 5000;
    static constexpr int SendMaxAttempts = 3;   // 首次发送 + 2 次重试后停止
    static constexpr int ProfileTimeoutMs = 3000;

    // stackChat 的页：0=未选会话、1=聊天、2=群聊详情
    static constexpr int ChatPageIndex        = 1;
    static constexpr int GroupDetailPageIndex = 2;
    static constexpr int FriendDetailPageIndex = 3;

    static QString conversationKey(ContactType type, qint64 id);
    QString groupDisplayName(qint64 group_id) const;
    QString contactDisplayName(ContactType type, qint64 id) const;

    explicit MainWindow(const SelfInfo &info, ChatClient *client, QWidget *parent = nullptr);
    ~MainWindow();

    // 服务端推过来的消息都从这里进
    void onMessageReceived(const Protocol::MessageData &msg);

private:
    void showConnectionBanner(const QString &text, const QString &color);
    void switchListPage(int index);
    void openAddFriendDialog();
    void closeDetailWindow();

private slots:
    void on_btnChat_clicked();
    void on_btnContacts_clicked();
    void on_btnQuickAdd_clicked();
    void on_btnAvatar_clicked();
    void on_listChats_itemClicked(QListWidgetItem *item);
    void on_listFriends_clicked(const QModelIndex &index);
    void on_listGroups_clicked(const QModelIndex &index);
    void on_listChats_customContextMenuRequested(const QPoint &pos);    void deleteConversation(const QString &key);
    void on_btnSend_clicked();
    void on_btnEmoji_clicked();
    void on_btnImage_clicked();
    void on_btnFile_clicked();

    void on_btnRequestsBack_clicked();
    void on_btnAcceptRequest_clicked();
    void on_btnRejectRequest_clicked();

    void on_btnCreateGroup_clicked();
    void on_btnGroupRequestsBack_clicked();
    void on_btnAcceptGroupRequest_clicked();
    void on_btnRejectGroupRequest_clicked();

    void on_btnTabFriends_clicked();
    void on_btnTabGroups_clicked();

private:
    // conversations
    void rebuildConversationsFromStore();
    QListWidgetItem *ensureConversation(ContactType type, qint64 id, const QString &title);
    void updateConversationPreview(const QString &key, const QString &text, const QString &time);
    void setUnread(const QString &key, int count);
    void updateContactName(ContactType type, qint64 id, const QString &name);
    void openConversation(ContactType type, qint64 id, const QString &title,
                          qint64 focus_local_id = 0);
    void reportMessageState(qint64 msg_id, Protocol::MessageState state);

    // bubbles
    TextBubble *addBubble(const QString &from, const QString &text, bool is_self,
                          const QDateTime &time, int state = StateNone,
                          const QString &avatar = QString(), int kind = 0,
                          qint64 sender_id = 0);
    void clearBubble();

    // sending
    TextBubble *sendMessageBody(const QString &body, int kind);
    void trackPendingSend(const PendingSend &pending, TextBubble *bubble);
    void scheduleSendRetry(const QString &request_id);
    void requestGroupProfile(qint64 group_id);
    void requestFriendProfile(qint64 uid);
    void refreshGroupBubbles(qint64 group_id);
    void refreshFriendBubbles(qint64 uid);
    void updatePresence(qint64 uid, bool online);
    void showTyping(qint64 uid, int peer_type, qint64 peer_id, bool typing);
    void refreshSystemBadge();
    void openSystemCenter();
    void applyTheme();
    void applyNavIcons();
    void showChatScrollBar();
    void hideChatScrollBar();
    QString previewText(const QString &body, int kind) const;
    // local message search
    void runSearch(const QString &text);
    void setListColumnWidth(int list_width);
    void hideSearchList();
    void updateSearchListGeometry();
    void showSearchScrollBar();
    void hideSearchScrollBar();
    void scrollToBubble(qint64 local_id);
    void applyPendingBubbleScroll();
    QString searchPeerName(ContactType type, qint64 id, const QString &fallback,
                           QString *avatar) const;
    int currentBubbleMaxWidth() const;
    void updateBubbleWidths();
    void sendImage(QImage img);
    void uploadFileBytes(const QString &name, const QByteArray &bytes, bool as_file);

    // emoji panel
    void buildEmojiPanel();

    // files
    void startDownload(const QString &file_id, const QString &name);

    // contacts
    void addContact(ContactType type, qint64 id,
                    const QString &display_name, const QString &subtitle = QString(),
                    const QString &avatar = QString(), bool online = false,
                    bool muted = false, int badge = 0,
                    bool request = false, bool empty = false);
    void rebuildFriendList(const QList<Protocol::FriendInfo> &friends);
    void ensureRequestEntry();
    void updateRequestEntry();
    void refreshRequestList();
    void removePendingRequest(qint64 from_id);

    // groups
    void ensureGroupRequestEntry();
    void updateGroupRequestEntry();
    void refreshGroupRequestList();
    void rebuildGroupColumn(const QList<Protocol::GroupInfo> &groups);
    void replyGroupRequest(bool accept);

    // group detail（群聊详情页）
    void openGroupDetail();
    void closeGroupDetail();
    void requestGroupDetail(qint64 group_id);
    void showGroupMemberInfo(qint64 user_id);
    void onGroupNameSubmitted(const QString &name);
    void onMyNicknameSubmitted(const QString &nickname);
    void inviteFriendsToGroup();
    void updateGroupListText(qint64 group_id);

    // friend / group detail 入口与删除/退群
    void openChatDetail();
    void openFriendDetail();
    void closeFriendDetail();
    void onDeleteFriend(qint64 uid);
    void onLeaveGroup();

private:
    Ui::MainWindow *ui = nullptr;
    SelfInfo        m_my_info;
    ChatClient     *m_sc = nullptr;
    LocalStore      m_store;
    QLabel         *m_connection_banner = nullptr;

    // 聊天页顶栏右上角的“...”和群聊详情页（都是代码里搭的，见构造函数）
    QToolButton      *m_btn_chat_more = nullptr;
    GroupDetailWidget *m_group_detail = nullptr;
    FriendDetailWidget *m_friend_detail = nullptr;

    // current conversation
    QString     m_current_conv_key;
    qint64      m_current_peer_id = 0;
    ContactType m_current_peer_type = ContactType::Friend;
    Protocol::MessageType m_current_session_type = Protocol::MessageType::Unknown;
    bool        m_stick_to_bottom = true;

    // conversations
    QHash<QString, QListWidgetItem *> m_conversations;
    QHash<QString, int>               m_unread;
    QHash<QString, TextBubble *>      m_bubble_by_request;
    QHash<qint64,  TextBubble *>      m_bubble_by_msg;
    QHash<qint64,  TextBubble *>      m_bubble_by_local;   // 本地消息 id -> 气泡（搜索跳转用）
    qint64 m_scroll_target_local_id = 0;
    QHash<QString, PendingSend>       m_pending_sends;

    // friend requests
    QHash<qint64, Protocol::FriendRequestPush> m_pending_requests;
    QSet<qint64> m_known_friend_ids;
    bool         m_friend_list_loaded = false;
    QHash<qint64, QString> m_avatar_by_user;
    QHash<qint64, int>      m_group_profile_versions;
    QSet<qint64>            m_group_profile_requests;
    QSet<qint64>            m_friend_profile_requests;
    bool                    m_group_profiles_synced = false;   // 本次登录是否已全量请求过群成员

    // groups
    QHash<qint64, QString> m_group_names;
    QHash<qint64, QString> m_group_avatars;
    QHash<qint64, qint64>  m_group_owners;        // group_id -> owner user_id
    QHash<qint64, int>     m_group_member_counts; // group_id -> 成员数
    QHash<QString, Protocol::GroupRequestPush> m_pending_group_requests;

    // group detail
    qint64 m_detail_group_id = 0;                 // 0 = 详情页没开
    qint64 m_detail_friend_id = 0;                // 0 = 好友详情页没开
    QHash<qint64, Protocol::GroupMemberInfo> m_group_members;
    QHash<qint64, QString> m_my_group_nicknames;  // group_id -> 我在本群的昵称
    QHash<qint64, Protocol::FriendInfo> m_friends; // 好友快照：邀请好友时选人用
    QHash<qint64, QString> m_group_remarks;       // 群备注（本地）
    ContactModel *m_friend_model = nullptr;
    ContactModel *m_group_model = nullptr;
    QHash<qint64, bool> m_online_by_user;
    QHash<qint64, qint64> m_typing_until;          // uid -> 到期时间
    QPushButton *m_btn_system = nullptr;
    QLabel *m_system_badge = nullptr;
    QButtonGroup *m_nav_group = nullptr;
    QWidget *m_quick_add_menu = nullptr;
    AddFriendDialog *m_add_friend_dialog = nullptr;
    DetailWindow *m_detail_window = nullptr;
    WindowTitleBar *m_title_bar = nullptr;
    QSizeGrip *m_size_grip = nullptr;
    QSplitter *m_main_splitter = nullptr;
    QWidget *m_left_panel = nullptr;
    bool m_list_width_customized = false;
    QTimer *m_typing_timer = nullptr;
    QTimer *m_scrollbar_hide_timer = nullptr;
    QTimer *m_bubble_scroll_settle_timer = nullptr;
    QListWidget *m_search_list = nullptr;
    QTimer *m_search_scrollbar_hide_timer = nullptr;
    UserProfilePopup *m_profile_dialog = nullptr;
    qint64 m_last_typing_ms = 0;

    // 一次邀请多个好友：收齐回执后弹一个汇总
    int m_invite_expected = 0;
    int m_invite_ok = 0;
    int m_invite_added = 0;
    QStringList m_invite_errors;

    // emoji
    QWidget *m_emoji_panel = nullptr;

    // file upload / download
    QByteArray m_upload_bytes;
    QString    m_upload_name;
    QString    m_upload_id;
    bool       m_upload_as_file = false;
    int        m_upload_seq = 0;
    QHash<QString, QByteArray>  m_download_buffers;
    QHash<QString, QString>     m_download_kinds;
    QHash<QString, QString>     m_download_names;
    QHash<QString, TextBubble *> m_image_bubbles;
    QHash<QString, TextBubble *> m_file_bubbles;
    bool m_updating_bubble_widths = false;
};

#endif // MAINWINDOW_H
