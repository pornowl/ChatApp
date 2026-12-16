#include "editablerow.h"
#include "theme.h"

#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPushButton>
#include <QVBoxLayout>

EditableRow::EditableRow(const QString &title, QWidget *parent)
    : QWidget(parent)
{
    setAttribute(Qt::WA_StyledBackground, true);
    setCursor(Qt::PointingHandCursor);
    setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    // ---- 展示态：标题 + 值 + 箭头 ----
    m_display = new QWidget(this);
    m_display->setFixedHeight(46);
    m_display->setAttribute(Qt::WA_StyledBackground, true);
    m_display->setStyleSheet(QStringLiteral("background:transparent;"));
    // 让点击穿透到 EditableRow 自己，整行都能点开
    m_display->setAttribute(Qt::WA_TransparentForMouseEvents, true);

    auto *display_layout = new QHBoxLayout(m_display);
    display_layout->setContentsMargins(14, 0, 12, 0);
    display_layout->setSpacing(8);

    m_title = new QLabel(title, m_display);

    m_value = new QLabel(m_display);
    m_value->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    m_value->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    m_value->setMinimumWidth(0);

    m_arrow = new QLabel(QStringLiteral("›"), m_display);

    display_layout->addWidget(m_title);
    display_layout->addWidget(m_value, 1);
    display_layout->addWidget(m_arrow);
    root->addWidget(m_display);

    // ---- 编辑态：标题 + 保存/取消，下面是输入框和行内提示 ----
    m_editor = new QWidget(this);
    m_editor->setStyleSheet(QStringLiteral("background:transparent;"));
    auto *editor_layout = new QVBoxLayout(m_editor);
    editor_layout->setContentsMargins(14, 10, 12, 10);
    editor_layout->setSpacing(8);

    auto *editor_top = new QHBoxLayout;
    editor_top->setSpacing(6);

    auto *editor_title = new QLabel(title, m_editor);
    editor_title->setObjectName(QStringLiteral("editableEditorTitle"));

    m_cancel = new QPushButton(QStringLiteral("取消"), m_editor);
    m_cancel->setCursor(Qt::PointingHandCursor);

    m_save = new QPushButton(QStringLiteral("保存"), m_editor);
    m_save->setCursor(Qt::PointingHandCursor);

    editor_top->addWidget(editor_title);
    editor_top->addStretch(1);
    editor_top->addWidget(m_cancel);
    editor_top->addWidget(m_save);

    m_edit = new QLineEdit(m_editor);
    m_edit->setMaxLength(20);
    m_edit->setPlaceholderText(QStringLiteral("最多 20 个字"));

    m_message = new QLabel(m_editor);
    m_message->setWordWrap(true);
    m_message->setVisible(false);

    editor_layout->addLayout(editor_top);
    editor_layout->addWidget(m_edit);
    editor_layout->addWidget(m_message);

    m_editor->setVisible(false);
    root->addWidget(m_editor);

    auto submit = [this] { emit submitted(m_edit->text()); };
    connect(m_save, &QPushButton::clicked, this, submit);
    connect(m_edit, &QLineEdit::returnPressed, this, submit);
    connect(m_cancel, &QPushButton::clicked, this, &EditableRow::endEdit);
    connect(m_edit, &QLineEdit::textEdited, this, &EditableRow::clearMessage);

    m_edit->installEventFilter(this);
    applyTheme();
    connect(&AppTheme::instance(), &AppTheme::modeChanged, this, [this](AppTheme::Mode)
    {
        applyTheme();
    });
}

void EditableRow::applyTheme()
{
    const AppTheme &t = AppTheme::instance();
    const QString bg = m_transparentBackground ? QStringLiteral("transparent")
                                               : t.css(t.cardBg());
    const QString hover = m_transparentBackground ? QStringLiteral("transparent")
                                                  : t.css(t.hoverBg());
    setStyleSheet(QStringLiteral(
        "EditableRow { background:%1; }"
        "EditableRow:hover { background:%2; }")
        .arg(bg, hover));
    m_title->setStyleSheet(QStringLiteral("color:%1; font-size:13px;")
                              .arg(t.css(t.textPrimary())));
    m_value->setStyleSheet(QStringLiteral("color:%1; font-size:13px;")
                              .arg(t.css(t.textSecondary())));
    m_arrow->setStyleSheet(QStringLiteral("color:%1; font-size:16px;")
                              .arg(t.css(t.mutedText())));
    m_cancel->setStyleSheet(QStringLiteral(
        "QPushButton { border:none; background:%1; color:%2; padding:5px 12px; border-radius:4px; }"
        "QPushButton:hover { background:%3; }")
        .arg(t.css(t.panelBg()), t.css(t.textSecondary()), t.css(t.hoverBg())));
    m_save->setStyleSheet(QStringLiteral(
        "QPushButton { border:none; background:%1; color:#ffffff; padding:5px 12px; border-radius:4px; }"
        "QPushButton:hover { background:%2; }")
        .arg(t.css(t.accent()), t.css(t.accent().darker(115))));
    m_edit->setStyleSheet(QStringLiteral(
        "QLineEdit { border:1px solid %1; border-radius:6px; padding:6px 8px;"
        " font-size:13px; background:%2; color:%3; }"
        "QLineEdit:focus { border-color:%4; }")
        .arg(t.css(t.borderColor()), t.css(t.panelBg()),
             t.css(t.textPrimary()), t.css(t.accent())));
}

void EditableRow::setValue(const QString &value)
{
    m_fullValue = value;
    m_value->setToolTip(value);
    m_value->setText(value);
}

void EditableRow::setTransparentBackground(bool transparent)
{
    m_transparentBackground = transparent;
    applyTheme();
}

QString EditableRow::value() const
{
    return m_fullValue;
}

void EditableRow::beginEdit(const QString &initial)
{
    m_editing = true;
    m_edit->setText(initial);
    m_edit->selectAll();
    clearMessage();

    m_display->setVisible(false);
    m_editor->setVisible(true);
    setCursor(Qt::ArrowCursor);
    updateGeometry();
    m_edit->setFocus();
}

void EditableRow::endEdit()
{
    if (!m_editing)
        return;

    m_editing = false;
    m_editor->setVisible(false);
    m_display->setVisible(true);
    clearMessage();
    setCursor(Qt::PointingHandCursor);
    updateGeometry();
}

void EditableRow::setError(const QString &message)
{
    setMessage(message, AppTheme::instance().danger());
}

void EditableRow::setHint(const QString &message)
{
    setMessage(message, AppTheme::instance().textSecondary());
}

void EditableRow::clearMessage()
{
    m_message->clear();
    m_message->setVisible(false);
    updateGeometry();
}

void EditableRow::setMessage(const QString &message, const QColor &color)
{
    m_message->setText(message);
    m_message->setStyleSheet(QStringLiteral("color:%1; font-size:12px;").arg(color.name()));
    m_message->setVisible(!message.isEmpty());
    updateGeometry();
}

void EditableRow::mouseReleaseEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton && !m_editing)
        emit editRequested();
    QWidget::mouseReleaseEvent(event);
}

bool EditableRow::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_edit && event->type() == QEvent::KeyPress)
    {
        auto *key = static_cast<QKeyEvent *>(event);
        if (key->key() == Qt::Key_Escape)
        {
            endEdit();
            return true;
        }
    }

    return QWidget::eventFilter(watched, event);
}
