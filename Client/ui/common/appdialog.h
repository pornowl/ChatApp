#pragma once

#include <QDialog>

class QFrame;
class QPushButton;
class QVBoxLayout;
class WindowTitleBar;

namespace DialogLayout {
constexpr int shadowMargin = 16;
QFrame *addCard(QDialog *dialog, const QString &name, int margin = shadowMargin);
void centerOnParent(QDialog *dialog);
}

// 固定大小的模态窗口。调用方提供内容尺寸，阴影留白由壳层计算。
class AppDialog : public QDialog
{
protected:
    enum class Action { Primary, Destructive };

    AppDialog(QWidget *parent, const QString &name, const QString &title,
              QSize size, const QString &cardName = {});
    QVBoxLayout *body() const { return m_body; }
    QPushButton *addActions(const QString &text, int width, Action action = Action::Primary,
                            QWidget *leading = nullptr);
    void finishSetup();

private:
    void refreshTheme();
    virtual void applyContentTheme() = 0;

    QWidget *m_surface;
    WindowTitleBar *m_titleBar;
    QVBoxLayout *m_body;
};
