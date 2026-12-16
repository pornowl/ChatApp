#pragma once

#include <QScrollArea>

class QVBoxLayout;

class DetailScrollArea : public QScrollArea
{
public:
    DetailScrollArea(QWidget *page, const QString &contentName, int bottomMargin);
    QVBoxLayout *contentLayout() const { return m_layout; }

private:
    QVBoxLayout *m_layout;
};
