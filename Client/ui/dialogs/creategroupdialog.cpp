#include "creategroupdialog.h"
#include "ui/profile/avatarpicker.h"
#include "ui/profile/avatar.h"
#include "icons/cameraicon.h"
#include "ui/common/theme.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPixmap>
#include <QPushButton>
#include <QVBoxLayout>

CreateGroupDialog::CreateGroupDialog(QWidget *parent)
    : AppDialog(parent, "createGroupDialog", QStringLiteral("创建群聊"), {400, 312})
{
    auto *root = body();
    root->setContentsMargins(19, 13, 19, 15);
    root->setSpacing(12);

    auto *avatar_row = new QHBoxLayout;
    avatar_row->addStretch();
    auto *avatar_wrap = new QWidget(this);
    avatar_wrap->setFixedSize(84, 84);
    m_preview = new QLabel(avatar_wrap);
    m_preview->setGeometry(0, 0, 84, 84);
    m_preview->setAlignment(Qt::AlignCenter);
    m_preview->setPixmap(Avatar::pixmap(QString(), 84, QStringLiteral("群"), m_preview->devicePixelRatioF()));
    m_camera = new CameraIcon(avatar_wrap);
    m_camera->setGeometry(56, 56, 28, 28);
    m_camera->setToolTip(QStringLiteral("上传群头像"));
    m_camera->raise();
    avatar_row->addWidget(avatar_wrap);
    avatar_row->addStretch();
    root->addLayout(avatar_row);

    auto *name_row = new QHBoxLayout;
    auto *name_label = new QLabel(QStringLiteral("群名称"), this);
    m_name_label = name_label;
    m_name = new QLineEdit(this);
    m_name->setMaxLength(20);
    m_name->setPlaceholderText(QStringLiteral("请输入群名称（最多 20 字）"));
    name_row->addWidget(name_label);
    name_row->addWidget(m_name, 1);
    root->addLayout(name_row);

    m_status = new QLabel(this);
    m_status->setWordWrap(true);
    m_status->hide();
    root->addWidget(m_status);
    root->addStretch(1);

    m_create = addActions(QStringLiteral("创建"), 78);

    m_create->setEnabled(false);
    connect(m_camera, &QPushButton::clicked, this, &CreateGroupDialog::chooseAvatar);
    connect(m_name, &QLineEdit::textChanged, this, [this](const QString &)
    {
        updateCreateEnabled();
        if (m_avatarData.isEmpty())
            m_preview->setPixmap(Avatar::pixmap(QString(), 84,
                                               m_name->text().trimmed().isEmpty()
                                                   ? QStringLiteral("群")
                                                   : m_name->text().trimmed(), m_preview->devicePixelRatioF()));
    });
    connect(m_name, &QLineEdit::returnPressed, this, [this]()
    {
        if (m_create->isEnabled())
            accept();
    });
    connect(m_create, &QPushButton::clicked, this, [this]()
    {
        if (m_avatarData.isEmpty())
        {
            setStatus(QStringLiteral("请先上传群头像"), true);
            return;
        }
        if (m_name->text().trimmed().isEmpty())
        {
            setStatus(QStringLiteral("请输入群名称"), true);
            return;
        }
        accept();
    });

    finishSetup();
    m_name->setFocus();
}

QString CreateGroupDialog::groupName() const
{
    return m_name ? m_name->text().trimmed() : QString();
}

void CreateGroupDialog::applyContentTheme()
{
    const AppTheme &t = AppTheme::instance();
    if (m_name_label)
        m_name_label->setStyleSheet(QStringLiteral("color:%1;")
                                        .arg(t.css(t.textPrimary())));
    if (m_status)
        m_status->setStyleSheet(QStringLiteral("color:%1; font-size:12px;")
                                    .arg(t.css(t.textSecondary())));
    if (m_name)
        m_name->setStyleSheet(QStringLiteral(
            "QLineEdit { background:%1; color:%2; border:1px solid %3;"
            " border-radius:6px; padding:5px 8px; }"
            "QLineEdit:focus { border-color:%4; }")
            .arg(t.css(t.cardBg()), t.css(t.textPrimary()),
                 t.css(t.borderColor()), t.css(t.accent())));
}

void CreateGroupDialog::setStatus(const QString &text, bool error)
{
    m_status->setText(text);
    m_status->setStyleSheet(QStringLiteral("font-size:12px; color:%1;")
                                .arg(AppTheme::instance().css(
                                    error ? AppTheme::instance().danger()
                                          : AppTheme::instance().textSecondary())));
    m_status->setVisible(!text.isEmpty());
}

void CreateGroupDialog::updateCreateEnabled()
{
    m_create->setEnabled(!m_avatarData.isEmpty() && !m_name->text().trimmed().isEmpty());
    if (m_status->isVisible())
        m_status->hide();
}

void CreateGroupDialog::chooseAvatar()
{
    const auto avatar = Avatar::choose(this, QStringLiteral("选择群头像"));
    const auto data = Avatar::encode(avatar);
    if (data.isEmpty())
        return;
    m_avatarData = data;
    m_preview->setPixmap(Avatar::pixmap(m_avatarData, 84, groupName(), m_preview->devicePixelRatioF()));
    updateCreateEnabled();
}
