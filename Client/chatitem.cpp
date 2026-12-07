#include "chatitem.h"
#include "ui_chatitem.h"
#include "avatar.h"

#include <QFontMetrics>

ChatItem::ChatItem(QWidget *parent)
    : QWidget(parent)
    , ui(new Ui::ChatItem)
{
    ui->setupUi(this);

    // labelAvatar 里是 Designer 留下的占位文字，先清掉；等有图标资源后再 setPixmap
    ui->labelAvatar->setText(QString());
}

ChatItem::~ChatItem()
{
    delete ui;
}

void ChatItem::updateInfo(const QString &name, const QString &last_msg, const QString &time)
{
    ui->labelName->setText(name);
    m_last_msg = last_msg;
    refreshLastMsg();
    ui->labelTime->setText(time);
}

void ChatItem::refreshLastMsg()
{
    if (!ui->labelLastMsg)
        return;

    // 用当前实际宽度算省略，宽度不够就 "..." 收尾
    const int avail = ui->labelLastMsg->width();
    const QString shown = avail > 0
        ? QFontMetrics(ui->labelLastMsg->font()).elidedText(m_last_msg, Qt::ElideRight, avail)
        : m_last_msg;

    if (ui->labelLastMsg->text() != shown)
        ui->labelLastMsg->setText(shown);

    ui->labelLastMsg->setToolTip(m_last_msg);   // 悬停能看到全文
}

void ChatItem::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    refreshLastMsg();
}

void ChatItem::setName(const QString &name)
{
    ui->labelName->setText(name);
}

void ChatItem::setAvatar(const QString &name, const QString &fallback_text)
{
    ui->labelAvatar->setText(QString());
    ui->labelAvatar->setPixmap(Avatar::pixmap(name, ui->labelAvatar->width(), fallback_text));
}

void ChatItem::setUnread(int count)
{
    if (count <= 0)
    {
        ui->labelBadge->clear();
        ui->labelBadge->setVisible(false);
        return;
    }

    ui->labelBadge->setText(count > 99 ? QStringLiteral("99+") : QString::number(count));
    ui->labelBadge->setVisible(true);
}