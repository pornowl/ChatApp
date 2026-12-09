#ifndef CHATITEM_H
#define CHATITEM_H

#include <QWidget>
#include <QString>
#include <QPixmap>
#include <QResizeEvent>

class QPaintEvent;

namespace Ui {
class ChatItem;
}

class ChatItem : public QWidget
{
    Q_OBJECT

public:
    explicit ChatItem(QWidget *parent = nullptr);

    void updateInfo(const QString &name, const QString &last_msg, const QString &time);
    void setName(const QString &name);   // 只更新名字（好友改名时用）
    void setAvatar(const QString &name, const QString &fallback_text = QString());

    // 未读绿点：count <= 0 时隐藏
    void setUnread(int count);
    // void setAvatar(const QPixmap &pix);

    ~ChatItem();

protected:
    void resizeEvent(QResizeEvent *event) override;
    void paintEvent(QPaintEvent *event) override;
    void applyTheme();

private:
    void refreshLastMsg();

    Ui::ChatItem *ui;
    QString m_last_msg;   // 完整文本，label 上显示的是省略后的
};

#endif // CHATITEM_H
