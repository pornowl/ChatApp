#include "frienddetail.h"
#include "baseprofile.h"
#include "avatar.h"
#include "groupdetail.h"
#include "theme.h"

#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QTimer>
#include <QVBoxLayout>

FriendDetailWidget::FriendDetailWidget(QWidget *parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("friendDetail"));
    setAttribute(Qt::WA_StyledBackground, true);

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    auto *scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    m_scroll = scroll;
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    scroll->setStyleSheet(QStringLiteral("QScrollArea { background:transparent; border:none; }"));
    scroll->viewport()->setStyleSheet(QStringLiteral("background:transparent;"));

    m_content = new QWidget;
    m_content->setObjectName(QStringLiteral("friendDetailContent"));
    m_content->setAttribute(Qt::WA_StyledBackground, true);
    auto *content_layout = new QVBoxLayout(m_content);
    content_layout->setContentsMargins(12, 12, 12, 12);
    content_layout->setSpacing(12);
    content_layout->setAlignment(Qt::AlignTop);

    // 第一栏：仿 ChatItem，左头像、右昵称/账号
    m_profile_row = new QWidget(m_content);
    m_profile_row->setObjectName(QStringLiteral("friendProfileRow"));
    m_profile_row->setAttribute(Qt::WA_StyledBackground, true);
    auto *profile_layout = new QVBoxLayout(m_profile_row);
    profile_layout->setContentsMargins(0, 0, 0, 0);
    profile_layout->setSpacing(0);
    m_profile = new BaseProfile(m_profile_row);
    m_profile->setPermissions(false, false, false);
    profile_layout->addWidget(m_profile);
    content_layout->addWidget(m_profile_row);

    // 第二栏：好友个性签名
    m_signature_card = new QWidget(m_content);
    m_signature_card->setObjectName(QStringLiteral("friendSignatureCard"));
    m_signature_card->setAttribute(Qt::WA_StyledBackground, true);
    auto *signature_layout = new QVBoxLayout(m_signature_card);
    signature_layout->setContentsMargins(14, 10, 14, 12);
    signature_layout->setSpacing(4);
    auto *signature_title = new QLabel(QStringLiteral("个性签名"), m_signature_card);
    signature_title->setObjectName(QStringLiteral("friendSignatureTitle"));
    m_signature_text = new QLabel(QStringLiteral("未设置"), m_signature_card);
    m_signature_text->setObjectName(QStringLiteral("friendSignatureText"));
    m_signature_text->setWordWrap(true);
    signature_layout->addWidget(signature_title);
    signature_layout->addWidget(m_signature_text);
    content_layout->addWidget(m_signature_card);

    // 第三栏：备注，放在独立白色卡片里，布局参考群详情设置行
    m_remark_card = new QWidget(m_content);
    m_remark_card->setObjectName(QStringLiteral("friendRemarkCard"));
    m_remark_card->setAttribute(Qt::WA_StyledBackground, true);
    auto *remark_layout = new QVBoxLayout(m_remark_card);
    remark_layout->setContentsMargins(1, 1, 1, 1);
    remark_layout->setSpacing(0);

    m_remark_row = new EditableRow(QStringLiteral("备注"), m_remark_card);
    m_remark_row->setObjectName(QStringLiteral("friendRemarkRow"));
    m_remark_row->setTransparentBackground(true);
    m_remark_row->setValue(QStringLiteral("未设置"));
    remark_layout->addWidget(m_remark_row);
    connect(m_remark_row, &EditableRow::editRequested, this, [this]()
    {
        m_remark_row->beginEdit(m_remark_value);
    });
    connect(m_remark_row, &EditableRow::submitted, this, [this](const QString &text)
    {
        const QString remark = text.trimmed();
        if (remark.isEmpty())
        {
            m_remark_row->setError(QStringLiteral("备注不能为空"));
            return;
        }
        m_remark_value = remark;
        m_remark_row->endEdit();
        m_remark_row->setValue(remark);
        if (m_uid > 0)
        {
            emit settingsRequested(m_uid, remark, m_muted_value, m_blocked_value);
            showStatus(QStringLiteral("正在保存..."));
        }
    });
    content_layout->addWidget(m_remark_card);

    m_status = new QLabel(m_content);
    m_status->setWordWrap(true);
    m_status->hide();
    content_layout->addWidget(m_status);

    // 第三栏：删除好友
    m_delete = new QPushButton(QStringLiteral("删除好友"), m_content);
    m_delete->setCursor(Qt::PointingHandCursor);
    m_delete->setFixedHeight(42);
    connect(m_delete, &QPushButton::clicked, this, [this]()
    {
        if (m_uid > 0)
            emit deleteRequested(m_uid);
    });
    content_layout->addWidget(m_delete);

    scroll->setWidget(m_content);
    root->addWidget(scroll, 1);

    applyTheme();
    connect(&AppTheme::instance(), &AppTheme::modeChanged, this, [this](AppTheme::Mode)
    {
        applyTheme();
    });
}

void FriendDetailWidget::applyTheme()
{
    const AppTheme &t = AppTheme::instance();
    const QString window = t.css(t.windowBg());
    const QString card = t.css(t.cardBg());
    const QString border = t.css(t.borderColor());

    setStyleSheet(QStringLiteral("QWidget#friendDetail { background:%1; }").arg(window));
    if (m_content)
        m_content->setStyleSheet(QStringLiteral("QWidget#friendDetailContent { background:%1; }")
                                     .arg(window));
    if (m_scroll)
    {
        m_scroll->setStyleSheet(QStringLiteral(
            "QScrollArea { background:%1; border:none; }").arg(window));
        m_scroll->viewport()->setStyleSheet(QStringLiteral("background:%1;").arg(window));
    }
    if (m_profile_row)
        m_profile_row->setStyleSheet(QStringLiteral(
            "QWidget#friendProfileRow { background:%1; border:1px solid %2; border-radius:10px; }")
            .arg(card, border));
    if (m_signature_card)
        m_signature_card->setStyleSheet(QStringLiteral(
            "QWidget#friendSignatureCard { background:%1; border:1px solid %2; border-radius:10px; }")
            .arg(card, border));
    if (auto *sig_title = m_signature_card
                              ? m_signature_card->findChild<QLabel *>(QStringLiteral("friendSignatureTitle"))
                              : nullptr)
        sig_title->setStyleSheet(QStringLiteral("background:transparent; color:%1; font-size:12px;")
                                     .arg(t.css(t.textSecondary())));
    if (m_signature_text)
        m_signature_text->setStyleSheet(QStringLiteral("background:transparent; color:%1; font-size:13px;")
                                            .arg(t.css(t.textPrimary())));
    if (m_remark_row)
        m_remark_row->applyTheme();
    if (m_remark_card)
    {
        QPalette p = m_remark_card->palette();
        p.setColor(QPalette::Window, t.cardBg());
        m_remark_card->setPalette(p);
        m_remark_card->setAutoFillBackground(true);
        m_remark_card->setStyleSheet(QStringLiteral(
            "QWidget#friendRemarkCard { background:%1; border:1px solid %2; border-radius:10px; }")
            .arg(card, border));
    }
    if (m_scroll)
        m_scroll->verticalScrollBar()->setStyleSheet(t.scrollBarStyle());
    if (m_delete)
        m_delete->setStyleSheet(QStringLiteral(
            "QPushButton { border:none; border-radius:6px; background:%1;"
            " color:%2; font-size:14px; font-weight:600; }"
            "QPushButton:hover { background:%3; }"
            "QPushButton:disabled { background:%4; color:%5; }")
            .arg(t.css(t.danger().lighter(180)), t.css(t.danger()),
                 t.css(t.danger().lighter(160)), t.css(t.hoverBg()),
                 t.css(t.mutedText())));
}

void FriendDetailWidget::setFriend(qint64 uid, const QString &account,
                                   const QString &nickname, const QString &avatar)
{
    m_uid = uid;
    m_nickname = nickname.isEmpty() ? account : nickname;
    m_signature_value.clear();
    m_remark_value.clear();
    m_muted_value = false;
    m_blocked_value = false;

    m_profile->setInfo(avatar, m_nickname,
                       account.isEmpty() ? QStringLiteral("账号未知")
                                         : QStringLiteral("账号：%1").arg(account));
    m_signature_text->setText(QStringLiteral("未设置"));
    m_remark_row->setValue(QStringLiteral("未设置"));
    m_status->clear();
    m_status->hide();
    m_delete->setEnabled(uid > 0);
}

void FriendDetailWidget::setProfileDetails(const QString &signature, const QString &remark,
                                           bool muted, bool blocked)
{
    m_signature_value = signature.trimmed();
    m_remark_value = remark.trimmed();
    m_muted_value = muted;
    m_blocked_value = blocked;
    m_signature_text->setText(m_signature_value.isEmpty() ? QStringLiteral("未设置")
                                                           : m_signature_value);
    m_remark_row->setValue(m_remark_value.isEmpty() ? QStringLiteral("未设置") : m_remark_value);
}

QString FriendDetailWidget::remark() const
{
    return m_remark_value;
}

bool FriendDetailWidget::muted() const
{
    return m_muted_value;
}

bool FriendDetailWidget::blocked() const
{
    return m_blocked_value;
}

void FriendDetailWidget::showStatus(const QString &text, bool error)
{
    m_status->setText(text);
    m_status->setStyleSheet(QStringLiteral("font-size:12px; color:%1;")
                                .arg(AppTheme::instance().css(
                                    error ? AppTheme::instance().danger()
                                          : AppTheme::instance().success())));
    m_status->setVisible(!text.isEmpty());
}

void FriendDetailWidget::setDeleteEnabled(bool enabled)
{
    m_delete->setEnabled(enabled);
}
