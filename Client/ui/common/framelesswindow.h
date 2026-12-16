#pragma once

#include <QWidget>

class QSizeGrip;
class WindowTitleBar;

// 供带自定义标题栏的顶层窗口使用。固定尺寸窗口不启用最大化和边缘缩放。
class FramelessWindow : public QWidget
{
    Q_OBJECT

protected:
    explicit FramelessWindow(QWidget *parent = nullptr);

    // 在 setupUi 和尺寸约束设置完成后调用一次。
    void setupFrame(const QString &title, bool showThemeButton = false);
    void resizeEvent(QResizeEvent *event) override;
    void changeEvent(QEvent *event) override;
    bool nativeEvent(const QByteArray &eventType, void *message, qintptr *result) override;

private:
    void enableResizing();
    void updateFrame();
    void applyFrameTheme();

    WindowTitleBar *m_bar = nullptr;
    QSizeGrip *m_grip = nullptr;
};
