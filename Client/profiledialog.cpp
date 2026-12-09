#include "profiledialog.h"
#include "avatar.h"

#include <QDialogButtonBox>
#include <QFrame>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QListWidgetItem>
#include <QPushButton>
#include <QTextEdit>
#include <QVBoxLayout>

ProfileDialog::ProfileDialog(QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(QStringLiteral("个人资料"));
    setMinimumSize(420, 460);

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(18, 18, 18, 14);
    root->setSpacing(10);

    auto *top = new QHBoxLayout;
    top->setSpacing(14);

    m_preview = new QLabel(this);
    m_preview->setFixedSize(76, 76);
    m_preview->setAlignment(Qt::AlignCenter);
    top->addWidget(m_preview);

    auto *fields = new QVBoxLayout;
    fields->setSpacing(6);
    fields->addWidget(new QLabel(QStringLiteral("昵称"), this));
    m_nickname = new QLineEdit(this);
    m_nickname->setMaxLength(32);
    fields->addWidget(m_nickname);
    fields->addWidget(new QLabel(QStringLiteral("个性签名"), this));
    m_signature = new QTextEdit(this);
    m_signature->setFixedHeight(58);
    m_signature->setPlaceholderText(QStringLiteral("写点什么..."));
    fields->addWidget(m_signature);
    top->addLayout(fields, 1);
    root->addLayout(top);

    root->addWidget(new QLabel(QStringLiteral("选择头像"), this));
    m_avatars = new QListWidget(this);
    m_avatars->setViewMode(QListView::IconMode);
    m_avatars->setResizeMode(QListView::Adjust);
    m_avatars->setMovement(QListView::Static);
    m_avatars->setIconSize(QSize(44, 44));
    m_avatars->setGridSize(QSize(54, 54));
    m_avatars->setSpacing(2);
    m_avatars->setFrameShape(QFrame::NoFrame);
    m_avatars->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_avatars->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    for (int i = 1; i <= 20; ++i)
    {
        const QString name = QStringLiteral("%1.png").arg(i, 2, 10, QLatin1Char('0'));
        auto *item = new QListWidgetItem(QIcon(Avatar::pixmap(name, 44, QString())), QString(), m_avatars);
        item->setData(Qt::UserRole, name);
        item->setSizeHint(QSize(54, 54));
    }
    connect(m_avatars, &QListWidget::currentItemChanged, this, [this](QListWidgetItem *cur)
    {
        if (!cur)
            return;
        m_avatar = cur->data(Qt::UserRole).toString();
        m_preview->setPixmap(Avatar::pixmap(m_avatar, 76, nickname()));
    });
    root->addWidget(m_avatars, 1);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, this);
    connect(buttons, &QDialogButtonBox::accepted, this, [this]()
    {
        if (nickname().trimmed().isEmpty())
        {
            m_nickname->setFocus();
            return;
        }
        emit saveRequested();
    });
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    root->addWidget(buttons);
}

void ProfileDialog::setProfile(const QString &nickname, const QString &signature, const QString &avatar)
{
    m_nickname->setText(nickname);
    m_signature->setPlainText(signature);
    m_avatar = avatar;
    m_preview->setPixmap(Avatar::pixmap(avatar, 76, nickname));

    for (int i = 0; i < m_avatars->count(); ++i)
    {
        QListWidgetItem *item = m_avatars->item(i);
        if (item->data(Qt::UserRole).toString() == avatar)
        {
            m_avatars->setCurrentItem(item);
            break;
        }
    }
    if (!m_avatars->currentItem() && m_avatars->count() > 0)
        m_avatars->setCurrentRow(0);
}

QString ProfileDialog::nickname() const
{
    return m_nickname->text().trimmed();
}

QString ProfileDialog::signature() const
{
    return m_signature->toPlainText().trimmed();
}

QString ProfileDialog::avatar() const
{
    return m_avatar;
}
