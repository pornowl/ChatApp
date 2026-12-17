#pragma once

#include <functional>
#include <utility>
#include <QObject>
#include <QTimer>
#include <QImage>

class QTextEdit;
class QPushButton;

class ChatComposer : public QObject
{
    Q_OBJECT
public:
    ChatComposer(QTextEdit *input, QPushButton *send, QPushButton *emoji,
                 QPushButton *image, QPushButton *file);
    void reset();
    using TextSender = std::function<bool(const QString &)>;
    void setTextSender(TextSender sender) { m_send = std::move(sender); }

signals:
    void textSubmitted(const QString &text);
    void imageSubmitted(const QImage &image, const QString &sourcePath);
    void fileSelected(const QString &path);
    void typingChanged(bool typing);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void submit();
    void chooseImage();
    void toggleEmojiPanel();
    void buildEmojiPanel();
    void applyTheme();

    TextSender m_send;
    QTextEdit *m_input;
    QPushButton *m_emoji;
    QWidget *m_emoji_panel = nullptr;
    QTimer m_idle;
    QTimer m_throttle;
};
