#include "transientscrollbar.h"
#include "ui/common/theme.h"
#include <QAbstractScrollArea>
#include <QEvent>
#include <QScrollBar>

TransientScrollBar::TransientScrollBar(QAbstractScrollArea *area)
    : QObject(area), m_area(area)
{
    m_hide.setSingleShot(true);
    auto *bar = area->verticalScrollBar();
    auto refresh = [bar] { bar->setStyleSheet(AppTheme::instance().scrollBarStyle()); };
    connect(&AppTheme::instance(), &AppTheme::modeChanged, bar, refresh);
    refresh();
    connect(bar, &QScrollBar::rangeChanged, this, &TransientScrollBar::reveal);
    connect(bar, &QScrollBar::valueChanged, this, &TransientScrollBar::reveal);
    connect(&m_hide, &QTimer::timeout, this, [this, bar] {
        if (bar->isSliderDown() || bar->underMouse())
            m_hide.start(800);
        else
            bar->hide();
    });
    area->installEventFilter(this);
    area->viewport()->installEventFilter(this);
}

void TransientScrollBar::reveal()
{
    auto *bar = m_area->verticalScrollBar();
    if (!m_area->isVisible() || bar->maximum() <= 0) {
        m_hide.stop();
        bar->hide();
        return;
    }
    bar->show();
    m_hide.start(1400);
}

bool TransientScrollBar::eventFilter(QObject *watched, QEvent *event)
{
    if (event->type() == QEvent::Wheel || event->type() == QEvent::Enter || event->type() == QEvent::Show)
        reveal();
    return QObject::eventFilter(watched, event);
}
