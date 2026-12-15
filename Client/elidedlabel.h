#ifndef ELIDEDLABEL_H
#define ELIDEDLABEL_H

#include <QLabel>
#include <QTimer>

class QEnterEvent;
class QHideEvent;

// 单行标签：保留完整文本，按当前宽度展示能放下的最大前缀（不显示省略号）。
// 昵称可额外启用“悬停滚动”：鼠标进入后循环滚动完整文本，鼠标离开后恢复为前缀。
class ElidedLabel : public QLabel
{
public:
    explicit ElidedLabel(QWidget *parent = nullptr);
    explicit ElidedLabel(const QString &text, QWidget *parent = nullptr);

    void setFullText(const QString &text);
    QString fullText() const { return m_fullText; }

    // 遮蔽 QLabel 的同名非虚函数；通过 ElidedLabel* 访问时拿到的是完整文本/会触发重新排版
    void setText(const QString &text);
    QString text() const { return m_fullText; }

    void setHoverScrollEnabled(bool enabled);
    bool hoverScrollEnabled() const { return m_hoverScrollEnabled; }

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

protected:
    void resizeEvent(QResizeEvent *event) override;
    void changeEvent(QEvent *event) override;
    void enterEvent(QEnterEvent *event) override;
    void leaveEvent(QEvent *event) override;
    void hideEvent(QHideEvent *event) override;

private:
    void updateElided();
    void updateScrollingText();
    void stopScrolling();
    QString fittedPrefix(const QString &text, int width) const;

    QString m_fullText;
    QTimer m_scrollTimer;
    bool m_hoverScrollEnabled = false;
    bool m_scrolling = false;
    int m_scrollPos = 0;
};

#endif // ELIDEDLABEL_H
