#pragma once

#include <QWidget>

class QLabel;
class QLineEdit;
class QPushButton;

// 可点击展开的编辑行：平时像一条设置项，点开后变成
// “标题 + 保存/取消 + 输入框 + 行内提示”。
// 昵称重复这类错误直接显示在输入框下面，不弹窗。
class EditableRow : public QWidget
{
    Q_OBJECT

public:
    explicit EditableRow(const QString &title, QWidget *parent = nullptr);

    void setValue(const QString &value);
    QString value() const;

    void beginEdit(const QString &initial);
    void endEdit();
    bool isEditing() const { return m_editing; }

    void setError(const QString &message);
    void setHint(const QString &message);
    void clearMessage();
    void applyTheme();
    void setTransparentBackground(bool transparent);

signals:
    void editRequested();
    void submitted(const QString &text);

protected:
    void mouseReleaseEvent(QMouseEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void setMessage(const QString &message, const QColor &color);

    QLabel *m_title = nullptr;
    QLabel *m_value = nullptr;
    QLabel *m_arrow = nullptr;
    QWidget *m_display = nullptr;
    QWidget *m_editor = nullptr;
    QLineEdit *m_edit = nullptr;
    QLabel *m_message = nullptr;
    QPushButton *m_save = nullptr;
    QPushButton *m_cancel = nullptr;

    QString m_fullValue;
    bool m_editing = false;
    bool m_transparentBackground = false;
};
