#ifndef MAINWINDOW_H
#define MAINWINDOW_H

#include <QWidget>
#include <QList>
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
#include "presenters/chatpresenter.h"
#include "presenters/contactpresenter.h"
#include "presenters/grouppresenter.h"
#include "presenters/searchpresenter.h"
#include "services/filetransferservice.h"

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
class QListWidget;
class QSplitter;
class AddFriendDialog;
class UserProfilePopup;
class DetailWindow;
class GroupDetailWidget;
class FriendDetailWidget;
class ContactsPanel;

namespace Ui {
class MainWindow;
}

class MainWindow : public QWidget, private ChatView
{
    Q_OBJECT

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
    bool nativeEvent(const QByteArray &eventType, void *message, qintptr *result) override;
    void resizeEvent(QResizeEvent *event) override;
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dropEvent(QDropEvent *event) override;
    void changeEvent(QEvent *event) override;

public:
    using ContactType = MessageService::ContactType;

    static constexpr int RoleId   = Qt::UserRole;
    static constexpr int RoleType = Qt::UserRole + 1;
    static constexpr int RoleName = Qt::UserRole + 2;
    static constexpr int RoleLocalId = Qt::UserRole + 3;   // 搜索结果对应的本地消息 id

    static constexpr int StateNone = -100;

    static constexpr int ChatListWidth  = 220;
    static constexpr int ContactsWidth  = 280;

    // stackChat 的页：0=未选会话、1=聊天、2=群聊详情
    static constexpr int ChatPageIndex        = 1;
    static constexpr int GroupDetailPageIndex = 2;
    static constexpr int FriendDetailPageIndex = 3;


    QString groupDisplayName(qint64 group_id) const;
    QString contactDisplayName(ContactType type, qint64 id) const;

    explicit MainWindow(const SelfInfo &info, ChatClient *client, QWidget *parent = nullptr);
    ~MainWindow();

    // 各 Presenter 处理自己的回执，这里只处理通用操作失败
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
    void on_listChats_customContextMenuRequested(const QPoint &pos);
    void deleteConversation(const QString &key);
    void on_btnSend_clicked();
    void on_btnEmoji_clicked();
    void on_btnImage_clicked();
    void on_btnFile_clicked();


private:
    void openCreateGroupDialog();

    // conversations
    void rebuildConversationsFromStore();
    QListWidgetItem *ensureConversation(ContactType type, qint64 id, const QString &title);
    void updateConversationPreview(const QString &key, const QString &text,
                                   const QString &time, qint64 ts);
    void sortConversationList();
    bool isChatPageVisible() const override;
    bool isFriendMuted(qint64 uid) const override;
    void setUnread(const QString &key, int count) override;
    void updateContactName(ContactType type, qint64 id, const QString &name);
    void showConversation(ContactType type, qint64 id, const QString &title,
                          const QList<LocalMessage> &history) override;
    void showIncoming(ContactType type, qint64 peer, const LocalMessage &message,
                      bool profile_missing, bool active) override;
    void showOutgoing(const LocalMessage &message) override;
    void showSent(ContactType type, qint64 peer, const LocalMessage &message) override;
    void showFailure(const QString &request, const QString &reason) override;
    void showState(qint64 id, int state) override;

    // bubbles
    TextBubble *addBubble(const QString &from, const QString &text, bool is_self,
                          const QDateTime &time, int state = StateNone,
                          const QString &avatar = QString(), int kind = 0,
                          qint64 sender_id = 0);
    void clearBubble();

    // sending
    void sendMessageBody(const QString &body, int kind);
    void refreshGroupBubbles(qint64 group_id);
    void refreshFriendBubbles(qint64 uid);
    void updatePresence(qint64 uid, bool online);
    void showTyping(qint64 uid, int peer_type, qint64 peer_id, bool typing);
    void applyTheme();
    void applyNavIcons();
    void showChatScrollBar();
    void hideChatScrollBar();
    void showDownloadedImage(const QString &id, const QByteArray &bytes);
    // local message search
    void runSearch(const QString &text);
    void setListColumnWidth(int list_width);
    void hideSearchList();
    void updateSearchListGeometry();
    void showSearchScrollBar();
    void hideSearchScrollBar();
    void scrollToBubble(qint64 local_id);
    void applyPendingBubbleScroll();
    int currentBubbleMaxWidth() const;
    void updateBubbleWidths();
    void sendImage(QImage img);
    void setupFileTransfers();

    // emoji panel
    void buildEmojiPanel();

    // files

    // contacts
    void setupContactPresenter();
    void setupGroupPresenter();
    void setupContactsPanel();
    void refreshContactsPanel();

    // groups

    // group detail（群聊详情页）
    void openGroupDetail();
    void closeGroupDetail();
    void showGroupMemberInfo(qint64 user_id);
    void onGroupNameSubmitted(const QString &name);
    void onMyNicknameSubmitted(const QString &nickname);
    void inviteFriendsToGroup();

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
    MessageService  m_messages;
    ChatPresenter   m_chat;
    ContactPresenter m_contacts;
    GroupPresenter m_groups;
    SearchPresenter m_search;
    QLabel         *m_connection_banner = nullptr;

    // 聊天页顶栏右上角的“...”和群聊详情页（都是代码里搭的，见构造函数）
    QToolButton      *m_btn_chat_more = nullptr;
    GroupDetailWidget *m_group_detail = nullptr;
    FriendDetailWidget *m_friend_detail = nullptr;

    bool        m_stick_to_bottom = true;

    // conversations
    QHash<QString, QListWidgetItem *> m_conversations;
    QHash<QString, TextBubble *>      m_bubble_by_request;
    QHash<qint64,  TextBubble *>      m_bubble_by_msg;
    QHash<qint64,  TextBubble *>      m_bubble_by_local;   // 本地消息 id -> 气泡（搜索跳转用）
    qint64 m_scroll_target_local_id = 0;

    // group detail
    qint64 m_detail_group_id = 0;                 // 0 = 详情页没开
    qint64 m_detail_friend_id = 0;                // 0 = 好友详情页没开
    QHash<qint64, Protocol::GroupMemberInfo> m_group_members;
    QHash<qint64, qint64> m_typing_until;          // uid -> 到期时间
    QButtonGroup *m_nav_group = nullptr;
    ContactsPanel *m_contacts_panel = nullptr;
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


    // emoji
    QWidget *m_emoji_panel = nullptr;

    FileTransferService m_files;
    QMultiHash<QString, TextBubble *> m_image_bubbles;
    QHash<QString, TextBubble *> m_file_bubbles;
    bool m_updating_bubble_widths = false;
};

#endif // MAINWINDOW_H
