#ifndef APP_THEME_H
#define APP_THEME_H

#include <QObject>
#include <QString>
#include <QColor>

class QApplication;

// 全局浅色/深色主题。运行时切换只能通过代码实现；
// Qt Designer 负责 objectName、布局和局部静态样式。
class AppTheme : public QObject
{
    Q_OBJECT

public:
    enum class Mode { Light, Dark };

    static AppTheme &instance();

    Mode mode() const { return m_mode; }
    bool isDark() const { return m_mode == Mode::Dark; }

    void initialize(QApplication *app);
    void setMode(Mode mode);
    void toggle();

    // 主题感知的语义色：内联样式的组件统一从这里取色
    QColor windowBg() const;
    QColor panelBg() const;
    QColor cardBg() const;
    QColor textPrimary() const;
    QColor textSecondary() const;
    QColor borderColor() const;
    QColor accent() const;
    QColor hoverBg() const;
    QColor bubbleSelf() const;
    QColor bubbleOther() const;
    QColor bubbleText() const;
    QColor danger() const;
    QColor success() const;
    QColor mutedText() const;

    QString css(const QColor &color) const;   // "#rrggbb"
    QString scrollBarStyle() const;           // 聊天区/详情页共用的竖向滚动条样式

signals:
    void modeChanged(AppTheme::Mode mode);

private:
    explicit AppTheme(QObject *parent = nullptr);
    QString styleSheet(Mode mode) const;
    void applyPalette(QApplication *app, Mode mode);

    Mode m_mode = Mode::Light;
};

#endif // APP_THEME_H
