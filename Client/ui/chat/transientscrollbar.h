#pragma once

#include <QTimer>

class QAbstractScrollArea;

// 只在滚动或鼠标进入时显示竖向滚动条。
class TransientScrollBar : public QObject
{
public:
    explicit TransientScrollBar(QAbstractScrollArea *area);
    void reveal();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    QAbstractScrollArea *m_area;
    QTimer m_hide;
};
