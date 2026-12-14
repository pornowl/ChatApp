#include "baseprofile.h"
#include "theme.h"

#include <QApplication>
#include <QKeyEvent>

BaseProfile::BaseProfile(QWidget *parent)
    : QWidget{parent}
{
    m_avatar = new AvatarButton(this);
    m_avatar->setFixedSize(64, 64);

    QVBoxLayout *info_layout = new QVBoxLayout();
    info_layout->addLayout(createRow(m_nickname, QStringLiteral("昵称"), 16, "#222222"));
    info_layout->addLayout(createRow(m_account, QStringLiteral("账号"), 12, "#888888"));
    info_layout->setSpacing(2);
    info_layout->setContentsMargins(0, 0, 0, 0);

    QHBoxLayout *main_layout = new QHBoxLayout(this);
    main_layout->addWidget(m_avatar);
    main_layout->addLayout(info_layout);
    main_layout->addStretch();
    main_layout->setAlignment(Qt::AlignCenter);
    main_layout->setSpacing(15);
    main_layout->setContentsMargins(15, 15, 15, 15);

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
    for (EditableRow *row : { &m_nickname, &m_account })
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
    for (EditableRow *row : { &m_nickname, &m_account })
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
    for (EditableRow *row : { &m_nickname, &m_account })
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

bool BaseProfile::rowEditable(const EditableRow &row) const
{
    if (&row == &m_nickname)
        return m_nicknameEditable;
    return m_accountEditable;
}

QHBoxLayout *BaseProfile::createRow(EditableRow &row, const QString &text,
                                    int pixelSize, const QString &color)
{
    QFont font = this->font();
    font.setPixelSize(pixelSize);

    row.label = new QLabel(text, this);
    row.label->setFont(font);
    row.label->setWordWrap(pixelSize >= 16);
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

void BaseProfile::startEditing(EditableRow &row)
{
    if (!rowEditable(row) || row.edit->isVisible())
        return;

    for (EditableRow *other : { &m_nickname, &m_account })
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

void BaseProfile::finishEditing(EditableRow &row)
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
            for (EditableRow *row : { &m_nickname, &m_account })
            {
                if (!row->edit->isVisible())
                    continue;
                if (clicked == row->edit || row->edit->isAncestorOf(clicked))
                    continue;
                finishEditing(*row);
            }
        }
    }

    for (EditableRow *row : { &m_nickname, &m_account })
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
