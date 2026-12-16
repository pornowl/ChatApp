#include "detailscrollarea.h"
#include "ui/common/theme.h"

#include <QScrollBar>
#include <QVBoxLayout>

DetailScrollArea::DetailScrollArea(QWidget *page, const QString &contentName, int bottomMargin)
    : QScrollArea(page)
{
    auto *root = new QVBoxLayout(page);
    root->setContentsMargins(0, 0, 0, 0);
    root->addWidget(this);
    setWidgetResizable(true);
    setFrameShape(QFrame::NoFrame);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);

    auto *content = new QWidget;
    content->setObjectName(contentName);
    content->setAttribute(Qt::WA_StyledBackground);
    m_layout = new QVBoxLayout(content);
    m_layout->setContentsMargins(12, 12, 12, bottomMargin);
    m_layout->setSpacing(12);
    m_layout->setAlignment(Qt::AlignTop);
    setWidget(content);

    auto refresh = [this] {
        const auto &t = AppTheme::instance();
        const auto bg = t.css(t.windowBg());
        setStyleSheet(QStringLiteral("QScrollArea { background:%1; border:none; }").arg(bg));
        widget()->setStyleSheet(QStringLiteral("QWidget#%1 { background:%2; }").arg(widget()->objectName(), bg));
        verticalScrollBar()->setStyleSheet(t.scrollBarStyle());
    };
    connect(&AppTheme::instance(), &AppTheme::modeChanged, this, refresh);
    refresh();
}
