#include "memberprofiledialog.h"
#include "baseprofile.h"
#include "theme.h"

#include <QFrame>
#include <QGraphicsDropShadowEffect>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>

MemberProfileDialog::MemberProfileDialog(const Protocol::GroupMemberInfo &member,
                                         bool canRemove, bool canTransfer,
                                         QWidget *parent)
    : QDialog(parent, Qt::Popup | Qt::FramelessWindowHint)
{
    setObjectName(QStringLiteral("memberProfileDialog"));
    setWindowTitle(QStringLiteral("成员资料"));
    setWindowIcon(QIcon(QStringLiteral(":/app.ico")));
    setAttribute(Qt::WA_TranslucentBackground, true);
    setFixedWidth(400 + 32);

    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(16, 16, 16, 16);
    outer->setSpacing(0);

    m_card = new QFrame(this);
    m_card->setObjectName(QStringLiteral("memberProfileCard"));
    m_card->setAttribute(Qt::WA_StyledBackground, true);
    m_shadow = new QGraphicsDropShadowEffect(m_card);
    m_shadow->setBlurRadius(24);
    m_shadow->setOffset(0, 4);
    m_shadow->setColor(QColor(0, 0, 0, 120));
    m_card->setGraphicsEffect(m_shadow);
    outer->addWidget(m_card);

    auto *root = new QVBoxLayout(m_card);
    root->setContentsMargins(16, 16, 16, 16);
    root->setSpacing(10);

    auto *profile_card = new QWidget(m_card);
    profile_card->setObjectName(QStringLiteral("memberProfileBaseCard"));
    profile_card->setAttribute(Qt::WA_StyledBackground, true);
    auto *profile_layout = new QVBoxLayout(profile_card);
    profile_layout->setContentsMargins(0, 0, 0, 0);
    profile_layout->setSpacing(0);
    m_profile = new BaseProfile(profile_card);
    m_profile->setPermissions(false, false, false);
    const QString display = member.nickname.isEmpty() ? member.account : member.nickname;
    m_profile->setInfo(member.avatar, display,
                       member.account.isEmpty() ? QStringLiteral("账号未知")
                                                : QStringLiteral("账号：%1").arg(member.account));
    profile_layout->addWidget(m_profile);
    root->addWidget(profile_card);

    auto *nickname_card = new QFrame(m_card);
    nickname_card->setObjectName(QStringLiteral("memberNicknameRow"));
    nickname_card->setAttribute(Qt::WA_StyledBackground, true);
    auto *nickname_layout = new QHBoxLayout(nickname_card);
    nickname_layout->setContentsMargins(14, 12, 14, 12);
    nickname_layout->setSpacing(12);
    auto *nickname_title = new QLabel(QStringLiteral("群昵称"), nickname_card);
    nickname_title->setObjectName(QStringLiteral("memberNicknameTitle"));
    m_group_nickname = new QLabel(member.group_nickname.isEmpty() ? display : member.group_nickname,
                                  nickname_card);
    m_group_nickname->setObjectName(QStringLiteral("memberNicknameValue"));
    m_group_nickname->setWordWrap(true);
    m_group_nickname->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    nickname_layout->addWidget(nickname_title);
    nickname_layout->addWidget(m_group_nickname, 1);
    root->addWidget(nickname_card);

    if (canTransfer)
    {
        m_transfer = new QPushButton(QStringLiteral("转移群主"), m_card);
        m_transfer->setObjectName(QStringLiteral("memberTransferButton"));
        m_transfer->setFixedHeight(34);
        root->addWidget(m_transfer);
        connect(m_transfer, &QPushButton::clicked, this, [this]()
        {
            m_transferRequested = true;
            accept();
        });
    }

    if (canRemove)
    {
        m_remove = new QPushButton(QStringLiteral("移出群聊"), m_card);
        m_remove->setObjectName(QStringLiteral("memberRemoveButton"));
        m_remove->setFixedHeight(34);
        root->addWidget(m_remove);
        connect(m_remove, &QPushButton::clicked, this, [this]()
        {
            m_removeRequested = true;
            accept();
        });
    }

    applyTheme();

    // 高度由内部内容决定：有操作按钮时多出对应高度，普通成员不会留下空白。
    setFixedWidth(400 + 32);
    setFixedHeight(32 + root->sizeHint().height() + 2);

    if (parentWidget())
    {
        const QRect g = parentWidget()->window()->frameGeometry();
        move(g.center() - rect().center());
    }
}

void MemberProfileDialog::applyTheme()
{
    const AppTheme &t = AppTheme::instance();
    const QString primary = t.css(t.textPrimary());
    const QString secondary = t.css(t.textSecondary());

    setStyleSheet(QStringLiteral(
        "QDialog#memberProfileDialog { background:transparent; }"));
    if (m_card)
        m_card->setStyleSheet(QStringLiteral(
            "QFrame#memberProfileCard { background:%1; border:1px solid %2; border-radius:14px; }")
            .arg(t.css(t.windowBg()), t.css(t.borderColor())));
    if (m_shadow)
        m_shadow->setColor(QColor(0, 0, 0, t.isDark() ? 170 : 110));
    if (auto *base = m_card ? m_card->findChild<QWidget *>(QStringLiteral("memberProfileBaseCard")) : nullptr)
        base->setStyleSheet(QStringLiteral(
            "QWidget#memberProfileBaseCard { background:%1; border:1px solid %2; border-radius:10px; }")
            .arg(t.css(t.cardBg()), t.css(t.borderColor())));
    if (auto *row = m_card ? m_card->findChild<QWidget *>(QStringLiteral("memberNicknameRow")) : nullptr)
        row->setStyleSheet(QStringLiteral(
            "QFrame#memberNicknameRow { background:%1; border:1px solid %2; border-radius:10px; }")
            .arg(t.css(t.cardBg()), t.css(t.borderColor())));
    if (auto *title = m_card ? m_card->findChild<QLabel *>(QStringLiteral("memberNicknameTitle")) : nullptr)
        title->setStyleSheet(QStringLiteral("background:transparent; color:%1; font-size:12px;")
                                 .arg(secondary));
    if (m_group_nickname)
        m_group_nickname->setStyleSheet(QStringLiteral("background:transparent; color:%1; font-size:13px;")
                                            .arg(primary));
    if (m_transfer)
        m_transfer->setStyleSheet(QStringLiteral(
            "QPushButton { border:none; border-radius:6px; background:%1; color:white;"
            " font-weight:600; }"
            "QPushButton:hover { background:%2; }")
            .arg(t.css(t.accent()), t.css(t.accent().darker(112))));
    if (m_remove)
        m_remove->setStyleSheet(QStringLiteral(
            "QPushButton { border:none; border-radius:6px; background:%1; color:white;"
            " font-weight:600; }"
            "QPushButton:hover { background:%2; }")
            .arg(t.css(t.danger()), t.css(t.danger().lighter(115))));
}
