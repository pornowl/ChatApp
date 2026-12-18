#ifndef WINDOWTITLEBAR_H
#define WINDOWTITLEBAR_H

#include <QWidget>

class QLabel;
class QToolButton;
class QMouseEvent;

// 无边框主窗口的自定义标题栏：标题 + 最小化/最大化/关闭，支持拖动和双击
class WindowTitleBar : public QWidget
{
    Q_OBJECT

public:
    enum class Kind { Window, Dialog };
    WindowTitleBar(const QString &title, Kind kind, QWidget *parent = nullptr);

    void setTitle(const QString &title);
    void setMaximized(bool maximized);
    void setMaximizeVisible(bool visible);
    void setThemeVisible(bool visible);
    void setDark(bool dark);

signals:
    void minimizeRequested();
    void maximizeRequested();
    void closeRequested();
    void themeToggleRequested();

protected:
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;

private:
    QLabel *m_title = nullptr;
    QToolButton *m_theme = nullptr;
    QToolButton *m_max = nullptr;
    bool m_dragging = false;
    bool m_allow_maximize = true;
    QPoint m_drag_offset;
};

#endif // WINDOWTITLEBAR_H
