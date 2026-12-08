#include "frienddetail.h"
#include "avatar.h"

#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QResizeEvent>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

FriendDetailWidget::FriendDetailWidget(QWidget *parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("friendDetail"));
    setStyleSheet(QStringLiteral("QWidget#friendDetail { background:#f2f2f2; }"));

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    auto *header = new QWidget(this);
    header->setFixedHeight(44);
    header->setStyleSheet(QStringLiteral(
        "background:#ffffff; border-bottom:1px solid #e6e6e6;"));
    auto *header_layout = new QHBoxLayout(header);
    header_layout->setContentsMargins(6, 0, 6, 0);
    header_layout->setSpacing(6);

    auto *back = new QToolButton(header);
    back->setText(QStringLiteral("‹ 返回"));
    back->setCursor(Qt::PointingHandCursor);
    back->setStyleSheet(QStringLiteral(
        "QToolButton { border:none; background:transparent; color:#576b95;"
        "              font-size:13px; padding:4px 6px; }"
        "QToolButton:hover { color:#1a3d8f; }"));
    connect(back, &QToolButton::clicked, this, &FriendDetailWidget::backRequested);

    auto *title = new QLabel(QStringLiteral("好友详情"), header);
    title->setAlignment(Qt::AlignCenter);
    title->setStyleSheet(QStringLiteral("color:#222222; font-size:15px; font-weight:600;"));

    auto *placeholder = new QWidget(header);
    placeholder->setFixedWidth(56);

    header_layout->addWidget(back);
    header_layout->addWidget(title, 1);
    header_layout->addWidget(placeholder);
    root->addWidget(header);

    auto *content = new QWidget(this);
    content->setStyleSheet(QStringLiteral("background:#f2f2f2;"));
    auto *content_layout = new QVBoxLayout(content);
    content_layout->setContentsMargins(16, 18, 16, 16);
    content_layout->setSpacing(14);

    auto *card = new QWidget(content);
    card->setStyleSheet(QStringLiteral("background:#ffffff; border-radius:10px;"));
    auto *card_layout = new QVBoxLayout(card);
    card_layout->setContentsMargins(20, 26, 20, 24);
    card_layout->setSpacing(8);

    m_avatar = new QLabel(card);
    m_avatar->setAlignment(Qt::AlignCenter);
    card_layout->addWidget(m_avatar);

    m_name = new QLabel(card);
    m_name->setAlignment(Qt::AlignCenter);
    m_name->setStyleSheet(QStringLiteral("color:#222222; font-size:18px; font-weight:600;"));
    card_layout->addWidget(m_name);

    m_account = new QLabel(card);
    m_account->setAlignment(Qt::AlignCenter);
    m_account->setStyleSheet(QStringLiteral("color:#999999; font-size:13px;"));
    card_layout->addWidget(m_account);

    content_layout->addWidget(card);

    m_status = new QLabel(content);
    m_status->setWordWrap(true);
    m_status->setVisible(false);
    content_layout->addWidget(m_status);
    content_layout->addStretch(1);

    m_delete = new QPushButton(QStringLiteral("删除好友"), content);
    m_delete->setCursor(Qt::PointingHandCursor);
    m_delete->setFixedHeight(42);
    m_delete->setStyleSheet(QStringLiteral(
        "QPushButton { border:none; border-radius:6px; background:#fff1f0;"
        "              color:#d93025; font-size:14px; font-weight:600; }"
        "QPushButton:hover { background:#ffe3e0; }"
        "QPushButton:disabled { background:#f5f5f5; color:#bbbbbb; }"));
    connect(m_delete, &QPushButton::clicked, this, [this]()
    {
        if (m_uid > 0)
            emit deleteRequested(m_uid);
    });
    content_layout->addWidget(m_delete);

    root->addWidget(content, 1);
}

void FriendDetailWidget::setFriend(qint64 uid, const QString &account,
                                   const QString &nickname, const QString &avatar)
{
    m_uid = uid;
    m_nickname = nickname.isEmpty() ? account : nickname;

    m_avatar->setPixmap(Avatar::pixmap(avatar, 76, m_nickname));
    m_name->setText(m_nickname);
    m_account->setText(account.isEmpty() ? QStringLiteral("账号未知")
                                         : QStringLiteral("账号：%1").arg(account));
    m_status->clear();
    m_status->setVisible(false);
    m_delete->setEnabled(uid > 0);
}

void FriendDetailWidget::showStatus(const QString &text, bool error)
{
    m_status->setText(text);
    m_status->setStyleSheet(error ? QStringLiteral("color:#d93025; font-size:12px;")
                                  : QStringLiteral("color:#2e7d32; font-size:12px;"));
    m_status->setVisible(!text.isEmpty());

    const int token = ++m_status_token;
    QTimer::singleShot(4000, this, [this, token]()
    {
        if (token == m_status_token)
            m_status->setVisible(false);
    });
}

void FriendDetailWidget::setDeleteEnabled(bool enabled)
{
    m_delete->setEnabled(enabled);
}

void FriendDetailWidget::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
}
