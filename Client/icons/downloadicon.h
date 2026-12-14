#ifndef DOWNLOADICON_H
#define DOWNLOADICON_H

#include <QPushButton>

class DownloadIcon : public QPushButton
{
    Q_OBJECT

public:
    explicit DownloadIcon(QWidget *parent = nullptr);

protected:
    void paintEvent(QPaintEvent *event) override;
};

#endif