#ifndef EDITICON_H
#define EDITICON_H

#include <QFont>
#include <QPushButton>

// 可编辑图标：继承 QPushButton，点击时直接用 QPushButton 自带的 clicked() 信号
class EditIcon : public QPushButton
{
    Q_OBJECT

public:
    explicit EditIcon(QWidget *parent = nullptr);

    // 根据对应 label 的字体大小调整尺寸（图标比文字略小）
    void setLabelFont(const QFont &font);

protected:
    void paintEvent(QPaintEvent *event) override;
    void enterEvent(QEnterEvent *event) override;
    void leaveEvent(QEvent *event) override;
};

#endif
