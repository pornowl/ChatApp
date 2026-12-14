#ifndef TEXTBUBBLE_H
#define TEXTBUBBLE_H

#include <QWidget>
#include <QString>
#include <QDateTime>
#include <QLabel>
#include <QBoxLayout>
#include <QImage>

namespace Ui {
class TextBubble;
}

class FileMessageWidget;
class QTextEdit;

class TextBubble : public QWidget
{
    Q_OBJECT

public:
    explicit TextBubble(QWidget *parent = nullptr);
    ~TextBubble();

    void setMessage(const QString &from, const QString &text,
                    const QDateTime &time, bool is_self, int max_bubble_width = 280,
                    int kind = 0);

    // 搜索跳转命中后短暂高亮气泡，提示目标位置
    void flashHighlight();

    // 自己发的消息显示状态：发送中 / 已发送 / 已送达 / 已读（显示在时间后面）
    void setStatus(const QString &status);
    void setFileDownloaded();
    QString fileId() const { return m_fileId; }

    // 聊天区域宽度变化时，动态更新内容最大宽度，让长文本重新换行。
    void setMaxContentWidth(int maxw);

    // 文件服务下载完的图片：直接把气泡从"文件"换成图片
    void setImageBytes(const QByteArray &raw);

    // 设置头像（服务端给的文件名，如 "03.png"）
    void setAvatar(const QString &name, const QString &fallback_text = QString());

    // 群消息用：记录发送者，资料缓存更新后重新设置昵称/头像
    void setSenderId(qint64 user_id) { m_sender_id = user_id; }
    qint64 senderId() const { return m_sender_id; }
    void setSenderProfile(const QString &name, const QString &avatar);

signals:
    // kind=2 的文件气泡被点了：去下载
    void fileClicked(const QString &fileId, const QString &fileName);

private:
    void refreshTimeLabel();
    void applyTheme();
    // kind=1：text 是 base64 图片，解码后按比例显示
    void showImage(const QString &base64, int maxw);
    // 点图片：弹窗看大图
    void showFullImage();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    Ui::TextBubble *ui;
    QLabel *m_avatar = nullptr;
    QLabel *m_name = nullptr;
    QTextEdit *m_text = nullptr;
    QLabel *m_image = nullptr;
    FileMessageWidget *m_file = nullptr;
    QString m_fileId;
    QString m_fileName;
    QLabel *m_time = nullptr;
    QImage m_fullImage;      // 原图，点开看大图用
    QHBoxLayout *m_row = nullptr;
    QVBoxLayout *m_col = nullptr;

    QString m_status;     // 发送中 / 已发送 / 已送达 / 已读
    QString m_timeText;   // "18:20"
    qint64  m_sender_id = 0;
    bool    m_is_self = false;
    int     m_maxContentWidth = 0;
    int     m_flashGeneration = 0;
};

#endif // TEXTBUBBLE_H
