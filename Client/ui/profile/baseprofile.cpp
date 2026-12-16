#include "baseprofile.h"
#include "ui/common/elidedlabel.h"
#include "ui/common/theme.h"

#include <QApplication>
#include <QKeyEvent>

BaseProfile::BaseProfile(QWidget *parent)
    : QWidget{parent}
{
    m_avatar = new AvatarButton(this);
    m_avatar->setFixedSize(64, 64);

    m_info_layout = new QVBoxLayout();
    m_info_layout->addLayout(createRow(m_nickname, QStringLiteral("昵称"), 16, "#222222"));
    m_info_layout->addLayout(createRow(m_account, QStringLiteral("账号"), 12, "#888888"));
    m_info_layout->setSpacing(2);
    m_info_layout->setContentsMargins(0, 0, 0, 0);

    m_main_layout = new QHBoxLayout(this);
    m_main_layout->addWidget(m_avatar);
    m_main_layout->addLayout(m_info_layout);
    m_main_layout->addStretch();
    m_main_layout->setAlignment(Qt::AlignCenter);
    m_main_layout->setSpacing(15);
    m_main_layout->setContentsMargins(15, 15, 15, 15);

    m_nickname.label->setHoverScrollEnabled(true);
    applyMetrics();

    qApp->installEventFilter(this);
    applyTheme();
    connect(&AppTheme::instance(), &AppTheme::modeChanged, this, [this](AppTheme::Mode)
    {
        applyTheme();
    });
}

BaseProfile::~BaseProfile()
{
    qApp->removeEventFilter(this);
}

void BaseProfile::applyTheme()
{
    const AppTheme &t = AppTheme::instance();
    const QString primary = t.css(t.textPrimary());
    const QString secondary = t.css(t.textSecondary());
    const QString accent = t.css(t.accent());

    m_nickname.label->setStyleSheet(QStringLiteral("background:transparent; color:%1;").arg(primary));
    m_account.label->setStyleSheet(QStringLiteral("background:transparent; color:%1;").arg(secondary));
    for (ProfileField *row : { &m_nickname, &m_account })
    {
        const QString color = (row == &m_nickname) ? primary : secondary;
        row->edit->setStyleSheet(QStringLiteral(
            "QLineEdit { color:%1; background:transparent; border:none;"
            " border-bottom:1px solid %2; padding:0px; }")
            .arg(color, accent));
    }
}

void BaseProfile::setInfo(const QString &avatar, const QString &nickname,
                          const QString &account)
{
    for (ProfileField *row : { &m_nickname, &m_account })
        finishEditing(*row);
    m_nickname.label->setText(nickname);
    m_account.label->setText(account);
    m_avatar->setAvatarString(avatar,
                              nickname.isEmpty() ? QStringLiteral("?") : nickname);
}

void BaseProfile::setEditable(bool editable)
{
    setPermissions(editable, editable, editable);
}

void BaseProfile::setEditMaxLengths(int nicknameMaxLength, int accountMaxLength)
{
    m_nickname.edit->setMaxLength(nicknameMaxLength > 0 ? nicknameMaxLength : 32767);
    m_account.edit->setMaxLength(accountMaxLength > 0 ? accountMaxLength : 32767);
}

void BaseProfile::setCompact(bool compact)
{
    if (m_compact == compact)
        return;
    m_compact = compact;
    applyMetrics();
    updateGeometry();
}

void BaseProfile::applyMetrics()
{
    const int avatar_size = m_compact ? 38 : 64;
    const int margin = m_compact ? 9 : 15;
    const int spacing = m_compact ? 9 : 15;
    const int info_spacing = m_compact ? 1 : 2;
    const int nickname_pixel_size = m_compact ? 10 : 16;
    const int account_pixel_size = m_compact ? 8 : 12;

    m_avatar->setAvatarSize(avatar_size);
    m_main_layout->setContentsMargins(margin, margin, margin, margin);
    m_main_layout->setSpacing(spacing);
    m_info_layout->setSpacing(info_spacing);

    QFont nickname_font = font();
    nickname_font.setPixelSize(nickname_pixel_size);
    m_nickname.label->setFont(nickname_font);
    m_nickname.edit->setFont(nickname_font);
    m_nickname.icon->setLabelFont(nickname_font);

    QFont account_font = font();
    account_font.setPixelSize(account_pixel_size);
    m_account.label->setFont(account_font);
    m_account.edit->setFont(account_font);
    m_account.icon->setLabelFont(account_font);
}

void BaseProfile::setPermissions(bool avatarEditable, bool nicknameEditable,
                                 bool accountEditable)
{
    if (!nicknameEditable && m_nickname.edit->isVisible())
        finishEditing(m_nickname);
    if (!accountEditable && m_account.edit->isVisible())
        finishEditing(m_account);

    m_avatarEditable = avatarEditable;
    m_nicknameEditable = nicknameEditable;
    m_accountEditable = accountEditable;

    m_nickname.icon->setVisible(nicknameEditable);
    m_account.icon->setVisible(accountEditable);
    m_avatar->setEditable(avatarEditable);
}

bool BaseProfile::isEditable() const
{
    return m_avatarEditable || m_nicknameEditable || m_accountEditable;
}

void BaseProfile::commitEditing()
{
    for (ProfileField *row : { &m_nickname, &m_account })
        finishEditing(*row);
}

QString BaseProfile::nickname() const
{
    if (m_nickname.edit->isVisible())
        return m_nickname.edit->text().trimmed();
    return m_nickname.label->text().trimmed();
}

QString BaseProfile::account() const
{
    if (m_account.edit->isVisible())
        return m_account.edit->text().trimmed();
    return m_account.label->text().trimmed();
}

bool BaseProfile::rowEditable(const ProfileField &row) const
{
    if (&row == &m_nickname)
        return m_nicknameEditable;
    return m_accountEditable;
}

QHBoxLayout *BaseProfile::createRow(ProfileField &row, const QString &text,
                                    int pixelSize, const QString &color)
{
    QFont font = this->font();
    font.setPixelSize(pixelSize);

    row.label = new ElidedLabel(text, this);
    row.label->setFont(font);
    row.label->setStyleSheet(QString("color: %1;").arg(color));

    row.edit = new QLineEdit(text, this);
    row.edit->setFont(font);
    row.edit->setStyleSheet(QString("QLineEdit { color: %1; background: transparent; "
                                    "border: none; border-bottom: 1px solid #5B9BD5; "
                                    "padding: 0px; }").arg(color));
    row.edit->setMinimumWidth(80);
    row.edit->hide();
    row.edit->installEventFilter(this);

    row.icon = new EditIcon(this);
    row.icon->setLabelFont(font);
    connect(row.icon, &QPushButton::clicked, this, [this, &row]()
    {
        startEditing(row);
    });
    connect(row.edit, &QLineEdit::returnPressed, this, [this, &row]()
    {
        finishEditing(row);
    });

    QHBoxLayout *layout = new QHBoxLayout();
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(4);
    layout->addWidget(row.label);
    layout->addWidget(row.edit);
    layout->addWidget(row.icon, 0, Qt::AlignVCenter);
    layout->addStretch();
    return layout;
}

void BaseProfile::startEditing(ProfileField &row)
{
    if (!rowEditable(row) || row.edit->isVisible())
        return;

    for (ProfileField *other : { &m_nickname, &m_account })
    {
        if (other != &row && other->edit->isVisible())
            finishEditing(*other);
    }

    row.edit->setText(row.label->text());
    row.label->hide();
    row.icon->hide();
    row.edit->show();
    row.edit->setFocus();
    row.edit->setCursorPosition(row.edit->text().length());
}

void BaseProfile::finishEditing(ProfileField &row)
{
    if (m_endingEdit || !row.edit->isVisible())
        return;

    m_endingEdit = true;
    const QString text = row.edit->text().trimmed();
    if (!text.isEmpty() && text != row.label->text())
    {
        row.label->setText(text);
        if (&row == &m_nickname)
            emit nicknameChanged(text);
        else
            emit accountChanged(text);
    }

    row.edit->hide();
    row.label->show();
    row.icon->setVisible(rowEditable(row));
    m_endingEdit = false;
}

bool BaseProfile::eventFilter(QObject *watched, QEvent *event)
{
    if (!m_nicknameEditable && !m_accountEditable)
        return QWidget::eventFilter(watched, event);

    if (event->type() == QEvent::MouseButtonPress)
    {
        if (QWidget *clicked = qobject_cast<QWidget *>(watched))
        {
            for (ProfileField *row : { &m_nickname, &m_account })
            {
                if (!row->edit->isVisible())
                    continue;
                if (clicked == row->edit || row->edit->isAncestorOf(clicked))
                    continue;
                finishEditing(*row);
            }
        }
    }

    for (ProfileField *row : { &m_nickname, &m_account })
    {
        if (watched != row->edit)
            continue;

        if (event->type() == QEvent::FocusOut)
            finishEditing(*row);

        if (event->type() == QEvent::KeyPress)
        {
            auto *key = static_cast<QKeyEvent *>(event);
            if (key->key() == Qt::Key_Escape)
            {
                finishEditing(*row);
                return true;
            }
        }

        if (event->type() == QEvent::ShortcutOverride)
        {
            auto *key = static_cast<QKeyEvent *>(event);
            if (key->key() == Qt::Key_Escape)
            {
                event->accept();
                return true;
            }
        }
    }

    return QWidget::eventFilter(watched, event);
}
