#include "userbaseinfowidget.h"
#include "theme.h"

#include <QApplication>
#include <QKeyEvent>

UserBaseInfoWidget::UserBaseInfoWidget(QWidget *parent)
    : QWidget{parent}
{
    // 头像区域（圆形、相机图标都由 AvatarButton 自己绘制）
    m_avatar = new AvatarButton(this);
    m_avatar->setFixedSize(64, 64);

    // 昵称-账号垂直布局（每行都是 文字 + 编辑图标）
    QVBoxLayout *info_layout = new QVBoxLayout();
    info_layout->addLayout(createRow(m_nickname, "张三", 16, "#222222"));
    info_layout->addLayout(createRow(m_account, "MaryJane", 12, "#888888"));
    info_layout->setSpacing(2);
    info_layout->setContentsMargins(0, 0, 0, 0);

    // 头像-用户信息水平布局
    QHBoxLayout *main_layout = new QHBoxLayout(this);
    main_layout->addWidget(m_avatar);
    main_layout->addLayout(info_layout);
    main_layout->addStretch();
    main_layout->setAlignment(Qt::AlignCenter);
    main_layout->setSpacing(15);
    main_layout->setContentsMargins(15, 15, 15, 15);

    // 监听整个应用的鼠标点击：点当前输入框以外的任何地方都结束编辑
    qApp->installEventFilter(this);
    applyTheme();
    connect(&AppTheme::instance(), &AppTheme::modeChanged, this, [this](AppTheme::Mode)
    {
        applyTheme();
    });
}

UserBaseInfoWidget::~UserBaseInfoWidget()
{
    qApp->removeEventFilter(this);
}

void UserBaseInfoWidget::applyTheme()
{
    const AppTheme &t = AppTheme::instance();
    const QString primary = t.css(t.textPrimary());
    const QString secondary = t.css(t.textSecondary());
    const QString accent = t.css(t.accent());

    m_nickname.label->setStyleSheet(QStringLiteral("background:transparent; color:%1;").arg(primary));
    m_account.label->setStyleSheet(QStringLiteral("background:transparent; color:%1;").arg(secondary));
    for (EditableRow *row : { &m_nickname, &m_account })
    {
        const QString color = (row == &m_nickname) ? primary : secondary;
        row->edit->setStyleSheet(QStringLiteral(
            "QLineEdit { color:%1; background:transparent; border:none;"
            " border-bottom:1px solid %2; padding:0px; }")
            .arg(color, accent));
    }
}

void UserBaseInfoWidget::setInfo(const QString &avatar, const QString &nickname,
                                 const QString &account)
{
    for (EditableRow *row : { &m_nickname, &m_account })
        finishEditing(*row);
    m_nickname.label->setText(nickname);
    m_account.label->setText(account);
    m_avatar->setAvatarString(avatar,
                              nickname.isEmpty() ? QStringLiteral("?") : nickname);
}

void UserBaseInfoWidget::setEditable(bool editable)
{
    if (!editable)
    {
        for (EditableRow *row : { &m_nickname, &m_account })
            finishEditing(*row);
    }
    m_editable = editable;
    m_nickname.icon->setVisible(editable);
    m_account.icon->setVisible(editable);
    m_avatar->setEditable(editable);
}

void UserBaseInfoWidget::commitEditing()
{
    for (EditableRow *row : { &m_nickname, &m_account })
        finishEditing(*row);
}

QString UserBaseInfoWidget::nickname() const
{
    if (m_nickname.edit->isVisible())
        return m_nickname.edit->text().trimmed();
    return m_nickname.label->text().trimmed();
}

QString UserBaseInfoWidget::account() const
{
    if (m_account.edit->isVisible())
        return m_account.edit->text().trimmed();
    return m_account.label->text().trimmed();
}

// 创建一行：标签 + 编辑图标 + 输入框（输入框平时隐藏）
QHBoxLayout *UserBaseInfoWidget::createRow(EditableRow &row, const QString &text,
                                           int pixelSize, const QString &color)
{
    // 这一行用多大的字
    QFont font = this->font();
    font.setPixelSize(pixelSize);

    row.label = new QLabel(text, this);
    row.label->setFont(font);
    row.label->setStyleSheet(QString("color: %1;").arg(color));

    row.edit = new QLineEdit(text, this);
    row.edit->setFont(font);
    row.edit->setStyleSheet(QString("QLineEdit { color: %1; background: transparent; "
                                    "border: none; border-bottom: 1px solid #5B9BD5; "
                                    "padding: 0px; }").arg(color));
    row.edit->setMinimumWidth(80);
    row.edit->hide();
    row.edit->installEventFilter(this);   // 捕获失去焦点、Esc

    row.icon = new EditIcon(this);
    row.icon->setLabelFont(font);         // 图标尺寸跟着这一行的字号走

    // 点编辑图标开始改这一行
    connect(row.icon, &QPushButton::clicked, this, [this, &row]() {
        startEditing(row);
    });

    // 回车：结束编辑（非空保存，空则放弃）
    connect(row.edit, &QLineEdit::returnPressed, this, [this, &row]() {
        finishEditing(row);
    });

    QHBoxLayout *layout = new QHBoxLayout();
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(4);
    layout->addWidget(row.label);
    layout->addWidget(row.edit);
    layout->addWidget(row.icon, 0, Qt::AlignVCenter);
    layout->addStretch();
    return layout;
}

void UserBaseInfoWidget::startEditing(EditableRow &row)
{
    if (!m_editable || row.edit->isVisible())
        return;

    // 另一行还在编辑就按"失焦"处理：非空保存，空则放弃
    for (EditableRow *other : { &m_nickname, &m_account }) {
        if (other != &row && other->edit->isVisible())
            finishEditing(*other);
    }

    row.edit->setText(row.label->text());
    row.label->hide();
    row.icon->hide();
    row.edit->show();
    row.edit->setFocus();
    // 光标放到最后一个字符后面，不要全选（setCursorPosition 会同时取消选中）
    row.edit->setCursorPosition(row.edit->text().length());
}

void UserBaseInfoWidget::finishEditing(EditableRow &row)
{
    if (m_endingEdit || !row.edit->isVisible())
        return;

    m_endingEdit = true;

    const QString text = row.edit->text().trimmed();

    if (!text.isEmpty() && text != row.label->text()) {
        row.label->setText(text);

        if (&row == &m_nickname)
            emit nicknameChanged(text);
        else
            emit accountChanged(text);
    }

    // 隐藏输入框会让它失去焦点并再次进入这里，m_endingEdit 防止重入
    row.edit->hide();
    row.label->show();
    row.icon->setVisible(m_editable);

    m_endingEdit = false;
}

bool UserBaseInfoWidget::eventFilter(QObject *watched, QEvent *event)
{
    if (!m_editable)
        return QWidget::eventFilter(watched, event);

    // 点击当前输入框以外的任何地方：结束编辑（非空保存，空则放弃）。
    // 输入框通常先失去焦点触发 FocusOut，但点到不可获得焦点的控件（如 QLabel、空白区域）
    // 时焦点不会变，所以这里再按鼠标点击判断一次。
    if (event->type() == QEvent::MouseButtonPress) {
        if (QWidget *clicked = qobject_cast<QWidget *>(watched)) {
            for (EditableRow *row : { &m_nickname, &m_account }) {
                if (!row->edit->isVisible())
                    continue;
                if (clicked == row->edit || row->edit->isAncestorOf(clicked))
                    continue;                      // 点的是当前输入框，不结束
                finishEditing(*row);
            }
        }
    }

    for (EditableRow *row : { &m_nickname, &m_account }) {
        if (watched != row->edit)
            continue;

        // 输入框失去焦点：非空保存，空则放弃
        if (event->type() == QEvent::FocusOut) {
            finishEditing(*row);
        }

        // Esc：结束编辑（非空保存，空则放弃），而不是直接关闭整个弹窗
        if (event->type() == QEvent::KeyPress) {
            auto *key = static_cast<QKeyEvent *>(event);
            if (key->key() == Qt::Key_Escape) {
                finishEditing(*row);
                return true;
            }
        }

        // 编辑时按 Esc 是结束这一行的编辑，不要让窗口的 Esc 快捷键把弹窗关掉
        if (event->type() == QEvent::ShortcutOverride) {
            auto *key = static_cast<QKeyEvent *>(event);
            if (key->key() == Qt::Key_Escape) {
                event->accept();
                return true;
            }
        }
    }

    return QWidget::eventFilter(watched, event);
}
