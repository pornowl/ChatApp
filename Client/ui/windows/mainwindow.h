#ifndef MAINWINDOW_H
#define MAINWINDOW_H

#include "ui/common/framelesswindow.h"
#include <QList>
#include <QHash>
#include <QSet>
#include <QString>
#include <QStringList>

#include "protocol.h"
#include "selfinfo.h"
#include "net/chatclient.h"

#include "store/localstore.h"
#include "presenters/chatpresenter.h"
#include "presenters/contactpresenter.h"
#include "presenters/grouppresenter.h"
#include "presenters/searchpresenter.h"

class ChatPage;
class MessageRenderer;
class DetailPageController;
class ConversationController;
class SearchPopup;
class QEvent;
class AddFriendDialog;
class UserProfilePopup;
class ContactsPanel;

namespace Ui {
class MainWindow;
}

class MainWindow : public FramelessWindow
{
    Q_OBJECT

protected:
    void changeEvent(QEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

public:
    using ContactType = MessageService::ContactType;

    static constexpr int ChatListWidth  = 220;
    static constexpr int ContactsWidth  = 280;

    explicit MainWindow(const SelfInfo &info, ChatClient *client, QWidget *parent = nullptr);
    ~MainWindow();

    // 各 Presenter 处理自己的回执，这里只处理通用操作失败
    void onMessageReceived(const Protocol::MessageData &msg);

private:
    void switchListPage(int index);
    void setupQuickAddMenu();
    void applyQuickAddTheme();
    void openAddFriendDialog();

private slots:
    void on_btnQuickAdd_clicked();
    void on_btnAvatar_clicked();

private:
    void showStorageError(const QString &reason);
    void setupWindow();
    void setupChatComponents();
    void setupAttachments(MessageRenderer *renderer);
    void setupConnectionBanner();
    void setupDetails();
    void openCreateGroupDialog();

    void applyTheme();
    void setListColumnWidth(int list_width);

    // contacts
    void setupContactPresenter();
    void setupGroupPresenter();
    void setupContactsPanel();
    void refreshContactsPanel();

private:
    Ui::MainWindow *ui = nullptr;
    SelfInfo        m_my_info;
    ChatClient     *m_sc = nullptr;
    LocalStore      m_store;
    MessageService  m_messages;
    ContactPresenter m_contacts;
    GroupPresenter m_groups;
    SearchPresenter m_search;
    ChatPage *m_page = nullptr;
    DetailPageController *m_details = nullptr;
    ConversationController *m_conversations = nullptr;
    SearchPopup *m_searchPopup = nullptr;

    ContactsPanel *m_contacts_panel = nullptr;
    QWidget *m_quick_add_menu = nullptr;
    AddFriendDialog *m_add_friend_dialog = nullptr;
    bool m_list_width_customized = false;
    UserProfilePopup *m_profile_dialog = nullptr;
};

#endif // MAINWINDOW_H
