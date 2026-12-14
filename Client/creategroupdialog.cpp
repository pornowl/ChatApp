#include "creategroupdialog.h"
#include "avatarcropdialog.h"
#include "avatar.h"
#include "icons/cameraicon.h"
#include "theme.h"
#include "windowtitlebar.h"
#include "windoweffects.h"

#include <QBuffer>
#include <QCursor>
#include <QFileDialog>
#include <QFrame>
#include <QHBoxLayout>
#include <QImage>
#include <QIcon>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPixmap>
#include <QPushButton>
#include <QResizeEvent>
#include <QScreen>
#include <QTimer>
#include <QVBoxLayout>

namespace {
void centerDialogOnScreen(QDialog *dialog)
{
    if (!dialog)
        return;
    QScreen *screen = QGuiApplication::screenAt(QCursor::pos());
    if (!screen)
        screen = QGuiApplication::primaryScreen();
    if (!screen)
        return;
    const QRect area = screen->availableGeometry();
    dialog->move(area.center().x() - dialog->width() / 2,
                 area.center().y() - dialog->height() / 2);
}
}

CreateGroupDialog::CreateGroupDialog(QWidget *parent)
    : QDialog(parent)
{
    setObjectName(QStringLiteral("createGroupDialog"));
    setWindowFlag(Qt::FramelessWindowHint, true);
    setWindowModality(Qt::WindowModal);
    setWindowTitle(QStringLiteral("创建群聊"));
    setWindowIcon(QIcon(QStringLiteral(":/app.ico")));
    setFixedSize(400, 312);

    m_title_bar = new WindowTitleBar(QStringLiteral("创建群聊"), this);
    m_title_bar->setMaximizeVisible(false);
    m_title_bar->setDark(AppTheme::instance().isDark());
    m_title_bar->setGeometry(1, 1, width() - 2, 36);
    m_title_bar->raise();
    connect(m_title_bar, &WindowTitleBar::minimizeRequested, this, &QWidget::showMinimized);
    connect(m_title_bar, &WindowTitleBar::closeRequested, this, &QWidget::close);
    connect(m_title_bar, &WindowTitleBar::themeToggleRequested, this, []()
    {
        AppTheme::instance().toggle();
    });
    connect(&AppTheme::instance(), &AppTheme::modeChanged, this, [this](AppTheme::Mode mode)
    {
        m_title_bar->setDark(mode == AppTheme::Mode::Dark);
        WindowEffects::apply(this, mode == AppTheme::Mode::Dark);
        applyTheme();
    });

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(20, 50, 20, 16);
    root->setSpacing(12);

    auto *avatar_row = new QHBoxLayout;
    avatar_row->addStretch();
    auto *avatar_wrap = new QWidget(this);
    avatar_wrap->setFixedSize(84, 84);
    m_preview = new QLabel(avatar_wrap);
    m_preview->setGeometry(0, 0, 84, 84);
    m_preview->setAlignment(Qt::AlignCenter);
    m_preview->setPixmap(Avatar::pixmap(QString(), 84, QStringLiteral("群")));
    m_camera = new CameraIcon(avatar_wrap);
    m_camera->setGeometry(56, 56, 28, 28);
    m_camera->setToolTip(QStringLiteral("上传群头像"));
    m_camera->raise();
    avatar_row->addWidget(avatar_wrap);
    avatar_row->addStretch();
    root->addLayout(avatar_row);

    auto *name_row = new QHBoxLayout;
    auto *name_label = new QLabel(QStringLiteral("群名称"), this);
    m_name_label = name_label;
    m_name = new QLineEdit(this);
    m_name->setMaxLength(20);
    m_name->setPlaceholderText(QStringLiteral("请输入群名称（最多 20 字）"));
    name_row->addWidget(name_label);
    name_row->addWidget(m_name, 1);
    root->addLayout(name_row);

    m_status = new QLabel(this);
    m_status->setWordWrap(true);
    m_status->hide();
    root->addWidget(m_status);
    root->addStretch(1);

    auto *buttons = new QHBoxLayout;
    buttons->addStretch(1);
    m_cancel = new QPushButton(QStringLiteral("取消"), this);
    m_create = new QPushButton(QStringLiteral("创建"), this);
    m_cancel->setFixedSize(78, 34);
    m_create->setFixedSize(78, 34);
    buttons->addWidget(m_cancel);
    buttons->addWidget(m_create);
    root->addLayout(buttons);

    m_create->setEnabled(false);
    connect(m_camera, &QPushButton::clicked, this, &CreateGroupDialog::chooseAvatar);
    connect(m_name, &QLineEdit::textChanged, this, [this](const QString &)
    {
        updateCreateEnabled();
        if (m_avatarData.isEmpty())
            m_preview->setPixmap(Avatar::pixmap(QString(), 84,
                                               m_name->text().trimmed().isEmpty()
                                                   ? QStringLiteral("群")
                                                   : m_name->text().trimmed()));
    });
    connect(m_name, &QLineEdit::returnPressed, this, [this]()
    {
        if (m_create->isEnabled())
            accept();
    });
    connect(m_cancel, &QPushButton::clicked, this, &QDialog::reject);
    connect(m_create, &QPushButton::clicked, this, [this]()
    {
        if (m_avatarData.isEmpty())
        {
            setStatus(QStringLiteral("请先上传群头像"), true);
            return;
        }
        if (m_name->text().trimmed().isEmpty())
        {
            setStatus(QStringLiteral("请输入群名称"), true);
            return;
        }
        accept();
    });

    WindowEffects::apply(this, AppTheme::instance().isDark());
    applyTheme();

    if (parentWidget())
    {
        const QRect g = parentWidget()->window()->frameGeometry();
        move(g.center() - rect().center());
    }
    m_name->setFocus();
}

QString CreateGroupDialog::groupName() const
{
    return m_name ? m_name->text().trimmed() : QString();
}

void CreateGroupDialog::resizeEvent(QResizeEvent *event)
{
    QDialog::resizeEvent(event);
    if (m_title_bar)
        m_title_bar->setGeometry(1, 1, width() - 2, 36);
}

void CreateGroupDialog::applyTheme()
{
    const AppTheme &t = AppTheme::instance();
    setStyleSheet(QStringLiteral("QDialog#createGroupDialog { background:%1; }")
                      .arg(t.css(t.windowBg())));
    if (m_name_label)
        m_name_label->setStyleSheet(QStringLiteral("color:%1;")
                                        .arg(t.css(t.textPrimary())));
    if (m_status)
        m_status->setStyleSheet(QStringLiteral("color:%1; font-size:12px;")
                                    .arg(t.css(t.textSecondary())));
    if (m_name)
        m_name->setStyleSheet(QStringLiteral(
            "QLineEdit { background:%1; color:%2; border:1px solid %3;"
            " border-radius:6px; padding:5px 8px; }"
            "QLineEdit:focus { border-color:%4; }")
            .arg(t.css(t.cardBg()), t.css(t.textPrimary()),
                 t.css(t.borderColor()), t.css(t.accent())));
    if (m_cancel)
        m_cancel->setStyleSheet(QStringLiteral(
            "QPushButton { border:1px solid %1; border-radius:6px; background:%2; color:%3; }")
            .arg(t.css(t.borderColor()), t.css(t.panelBg()), t.css(t.textPrimary())));
    if (m_create)
        m_create->setStyleSheet(QStringLiteral(
            "QPushButton { border:none; border-radius:6px; background:%1; color:white;"
            " font-weight:600; }"
            "QPushButton:hover { background:%2; }"
            "QPushButton:disabled { background:%3; color:%4; }")
            .arg(t.css(t.accent()), t.css(t.accent().lighter(115)),
                 t.css(t.hoverBg()), t.css(t.mutedText())));
}

void CreateGroupDialog::setStatus(const QString &text, bool error)
{
    m_status->setText(text);
    m_status->setStyleSheet(QStringLiteral("font-size:12px; color:%1;")
                                .arg(AppTheme::instance().css(
                                    error ? AppTheme::instance().danger()
                                          : AppTheme::instance().textSecondary())));
    m_status->setVisible(!text.isEmpty());
}

void CreateGroupDialog::updateCreateEnabled()
{
    m_create->setEnabled(!m_avatarData.isEmpty() && !m_name->text().trimmed().isEmpty());
    if (m_status->isVisible())
        m_status->hide();
}

void CreateGroupDialog::chooseAvatar()
{
    QFileDialog dialog(this, QStringLiteral("选择群头像"), QString(),
                       QStringLiteral("图片 (*.png *.jpg *.jpeg *.bmp)"));
    dialog.setOption(QFileDialog::DontUseNativeDialog);
    dialog.setFileMode(QFileDialog::ExistingFile);
    dialog.setWindowModality(Qt::ApplicationModal);
    QTimer::singleShot(0, &dialog, [&dialog]() { centerDialogOnScreen(&dialog); });
    if (dialog.exec() != QDialog::Accepted)
        return;
    const QString fileName = dialog.selectedFiles().value(0);
    if (fileName.isEmpty())
        return;

    QImage image(fileName);
    if (image.isNull())
    {
        QMessageBox::warning(this, QStringLiteral("选择群头像"),
                             QStringLiteral("这个文件无法作为图片打开。"));
        return;
    }

    AvatarCropDialog crop(image, this);
    crop.setWindowModality(Qt::ApplicationModal);
    QTimer::singleShot(0, &crop, [&crop]() { centerDialogOnScreen(&crop); });
    if (crop.exec() != QDialog::Accepted)
        return;

    const QPixmap pixmap = crop.croppedPixmap(128);
    if (pixmap.isNull())
        return;
    QByteArray bytes;
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::WriteOnly);
    if (!pixmap.save(&buffer, "PNG"))
        return;

    m_avatarData = QStringLiteral("data:image/png;base64,") +
                   QString::fromLatin1(bytes.toBase64());
    m_preview->setPixmap(Avatar::pixmap(m_avatarData, 84, groupName()));
    updateCreateEnabled();
}
