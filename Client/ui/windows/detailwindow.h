#ifndef DETAILWINDOW_H
#define DETAILWINDOW_H

#include <QWidget>
#include <QHash>

class QStackedWidget;
class QWidget;

// 右侧无边框详情浮层：固定宽度，高度跟随聊天区；内容超出时滚动。
class DetailWindow : public QWidget
{
public:
    static constexpr int DetailWidth = 368;

    explicit DetailWindow(QWidget *parent = nullptr);

    void addPage(QWidget *content, bool wrapScroll = false);
    void setCurrentPage(QWidget *content);
    void showAt(QWidget *anchor);
    void reposition(QWidget *anchor);

private:
    void updatePlacement(QWidget *anchor);

    QStackedWidget *m_stack = nullptr;
    QHash<QWidget *, QWidget *> m_pages;
};

#endif // DETAILWINDOW_H
