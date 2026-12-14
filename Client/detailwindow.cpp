#include "detailwindow.h"

#include <QFrame>
#include <QScrollArea>
#include <QStackedWidget>
#include <QVBoxLayout>

DetailWindow::DetailWindow(QWidget *parent)
    : QWidget(parent, Qt::Tool | Qt::FramelessWindowHint)
{
    setObjectName(QStringLiteral("detailWindow"));
    setAttribute(Qt::WA_StyledBackground, true);
    setFixedWidth(DetailWidth);

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(1, 1, 1, 1);
    layout->setSpacing(0);

    m_stack = new QStackedWidget(this);
    m_stack->setObjectName(QStringLiteral("detailStack"));
    layout->addWidget(m_stack);
}

void DetailWindow::addPage(QWidget *content, bool wrapScroll)
{
    if (!content)
        return;

    if (wrapScroll)
    {
        auto *scroll = new QScrollArea(m_stack);
        scroll->setWidgetResizable(true);
        scroll->setFrameShape(QFrame::NoFrame);
        scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        scroll->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
        scroll->setStyleSheet(QStringLiteral(
            "QScrollArea { background:transparent; border:none; }"));
        scroll->viewport()->setStyleSheet(QStringLiteral("background:transparent;"));
        scroll->setWidget(content);
        m_pages.insert(content, scroll);
        m_stack->addWidget(scroll);
        return;
    }

    m_pages.insert(content, content);
    m_stack->addWidget(content);
}

void DetailWindow::setCurrentPage(QWidget *content)
{
    const auto it = m_pages.constFind(content);
    if (it != m_pages.constEnd())
        m_stack->setCurrentWidget(it.value());
}

void DetailWindow::showAt(QWidget *anchor)
{
    if (!anchor)
        return;

    QWidget *main_window = parentWidget() ? parentWidget()->window() : nullptr;
    const int top = anchor->mapToGlobal(QPoint(0, 0)).y();
    const int main_bottom = main_window
                                ? main_window->mapToGlobal(QPoint(0, main_window->height())).y()
                                : top + 600;
    const int available = qMax(120, main_bottom - top);
    QWidget *page = m_stack->currentWidget();
    const int desired = page ? page->sizeHint().height() + 2 : available;
    setFixedHeight(qMin(qMax(120, desired), available));

    const QPoint right_top = anchor->mapToGlobal(QPoint(anchor->width(), 0));
    move(right_top.x() - width(), right_top.y());
    show();
    raise();
    activateWindow();
}

void DetailWindow::reposition(QWidget *anchor)
{
    if (!anchor || !isVisible())
        return;

    QWidget *main_window = parentWidget() ? parentWidget()->window() : nullptr;
    const int top = anchor->mapToGlobal(QPoint(0, 0)).y();
    const int main_bottom = main_window
                                ? main_window->mapToGlobal(QPoint(0, main_window->height())).y()
                                : top + 600;
    const int available = qMax(120, main_bottom - top);
    QWidget *page = m_stack->currentWidget();
    const int desired = page ? page->sizeHint().height() + 2 : available;
    setFixedHeight(qMin(qMax(120, desired), available));

    const QPoint right_top = anchor->mapToGlobal(QPoint(anchor->width(), 0));
    move(right_top.x() - width(), right_top.y());
}
