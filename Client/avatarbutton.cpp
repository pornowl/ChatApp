#include "avatarbutton.h"
#include "avatarcropdialog.h"
#include "avatar.h"

#include <QSignalBlocker>

#include <QVBoxLayout>
#include <QMouseEvent>
#include <QApplication>
#include <QFileDialog>
#include <QMessageBox>
#include <QPainter>
#include <QPainterPath>
#include <QImage>
#include <QCursor>
#include <QScreen>
#include <QTimer>
#include <QRegion>

namespace {

// 把头像裁成圆形：在透明画布上画图，用圆形路径做裁剪，四个角就变透明了。
// dpr 用于高分屏，保证边缘清晰。
QPixmap circularAvatar(const QPixmap &source, int size, qreal dpr)
{
    const int px = qRound(size * dpr);

    QImage canvas(px, px, QImage::Format_ARGB32_Premultiplied);
    canvas.fill(Qt::transparent);

    QPainter painter(&canvas);
    painter.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);

    // 圆形裁剪区
    QPainterPath clip;
    clip.addEllipse(QRectF(0, 0, px, px));
    painter.setClipPath(clip);

    // 等比缩放填满整个圆，超出部分自然被裁掉；不是正方形就居中显示
    const QImage scaled = source.toImage().scaled(
        px, px, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
    painter.drawImage((px - scaled.width()) / 2, (px - scaled.height()) / 2, scaled);
    painter.end();

    QPixmap result = QPixmap::fromImage(canvas);
    result.setDevicePixelRatio(dpr);
    return result;
}

} // namespace

AvatarButton::AvatarButton(QWidget *parent)
    : QWidget{parent}
{
    setFixedSize(64, 64);

    // 头像
    m_avatar = new QLabel(this);
    m_avatar->setGeometry(rect());
    m_avatar->setAlignment(Qt::AlignCenter);
    // 头像最终必须只保留圆形区域，清理裁剪矩形四角可能残留的背景/阴影。
    m_avatar->setAttribute(Qt::WA_TranslucentBackground, true);
    m_avatar->setAutoFillBackground(false);
    m_avatar->setStyleSheet(QStringLiteral("background:transparent; border:none;"));
    m_avatar->setMask(QRegion(m_avatar->rect(), QRegion::Ellipse));

    setAvatarString(QStringLiteral("01.png"), QStringLiteral("?"));

    // 照相机按钮（圆形底和相机图标都由 CameraIcon 自己绘制）
    m_camera_btn = new CameraIcon(this);
    m_camera_btn->setGeometry(rect());

    m_camera_btn->hide();

    // 点击头像进入编辑状态
    m_avatar->installEventFilter(this);

    // 点击相机按钮打开编辑窗口
    connect(m_camera_btn, &QPushButton::clicked,
            this, &AvatarButton::openAvatarEditor);

    // 监听应用程序范围内的鼠标点击
    qApp->installEventFilter(this);

}

AvatarButton::~AvatarButton()
{
    qApp->removeEventFilter(this);
}

bool AvatarButton::eventFilter(
    QObject *watched, QEvent *event)
{
    if (!m_editable)
        return QWidget::eventFilter(watched, event);

    if (event->type() == QEvent::MouseButtonPress)
    {
        QWidget *widget = qobject_cast<QWidget *>(watched);

        // 点击到本窗口的其他地方时退出编辑状态
        // （对话框属于别的窗口，这里要放过，否则打开对话框时状态会被重置）
        if (m_editing &&
            widget &&
            widget != this &&
            widget->window() == window() &&
            !isAncestorOf(widget))
        {
            setEditing(false);
        }

        // 点击头像进入编辑状态
        if (watched == m_avatar)
        {
            setEditing(true);
            return true;
        }
    }

    return QWidget::eventFilter(watched, event);
}


void AvatarButton::setAvatarString(const QString &avatar, const QString &fallback)
{
    m_fallback = fallback;
    m_avatar_name = avatar;
    m_custom_avatar = false;
    m_pixmap = Avatar::rawPixmap(avatar);
    refreshDisplayPixmap();
}

void AvatarButton::setAvatarSize(int size)
{
    m_size = qMax(16, size);
    const QRect target(0, 0, m_size, m_size);
    setFixedSize(m_size, m_size);
    m_avatar->setGeometry(target);
    m_avatar->setMask(QRegion(target, QRegion::Ellipse));
    m_camera_btn->setGeometry(target);
    refreshDisplayPixmap();
}

void AvatarButton::refreshDisplayPixmap()
{
    if (m_custom_avatar)
        m_avatar->setPixmap(circularAvatar(m_pixmap, m_size, m_avatar->devicePixelRatioF()));
    else
        m_avatar->setPixmap(Avatar::pixmap(m_avatar_name, m_size, m_fallback));
}

void AvatarButton::setEditable(bool editable)
{
    m_editable = editable;
    if (!editable)
        m_editing = false;
    m_camera_btn->setVisible(m_editable && m_editing);
    m_avatar->setVisible(!(m_editable && m_editing));
}

void AvatarButton::setEditing(bool editing)
{
    m_editing = editing && m_editable;

    m_avatar->setVisible(!m_editing);
    m_camera_btn->setVisible(m_editing);
}


void AvatarButton::setAvatar(const QPixmap &pixmap)
{
    m_pixmap = pixmap;
    m_avatar_name.clear();
    m_custom_avatar = true;

    // 显示成圆形：四角透明（由 circularAvatar 用圆形裁剪得到），高分屏下边缘也清晰
    refreshDisplayPixmap();

    emit avatarChanged(pixmap);
}


namespace {

// 打开对话框期间先把弹出窗口藏起来，结束后再显示回来。
// 原因：Qt::Popup 的窗口只要失去激活（对话框一出来就会抢走激活）就会被 Qt 自动关闭。
// 与其等它被关掉，不如我们自己先 hide()，等对话框结束再 show()，位置和状态都还在。
class PopupSuspend
{
public:
    explicit PopupSuspend(QWidget *popup)
        : m_popup(popup)
        , m_wasVisible(popup && popup->isVisible())
    {
        if (m_wasVisible)
            m_popup->hide();
    }

    ~PopupSuspend()
    {
        if (m_wasVisible && m_popup) {
            m_popup->show();
            m_popup->raise();
            m_popup->activateWindow();
        }
    }

    PopupSuspend(const PopupSuspend &) = delete;
    PopupSuspend &operator=(const PopupSuspend &) = delete;

private:
    QWidget *m_popup;
    bool m_wasVisible;
};

} // namespace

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
    const QSize size = dialog->size();
    dialog->move(area.center().x() - size.width() / 2,
                 area.center().y() - size.height() / 2);
}

void AvatarButton::openAvatarEditor()
{
    if (!m_editable)
        return;

    // 资料卡现在是主窗口内的子控件，不再需要隐藏/恢复顶层 Popup。
    QFileDialog dialog(this, "选择头像", QString(), "图片 (*.png *.jpg *.jpeg *.bmp)");
    dialog.setOption(QFileDialog::DontUseNativeDialog);
    dialog.setFileMode(QFileDialog::ExistingFile);
    dialog.setWindowModality(Qt::ApplicationModal);
    QTimer::singleShot(0, &dialog, [&dialog]()
    {
        centerDialogOnScreen(&dialog);
    });

    if (dialog.exec() != QDialog::Accepted) {
        setEditing(false);
        return;
    }

    const QString fileName = dialog.selectedFiles().value(0);
    if (fileName.isEmpty()) {
        setEditing(false);
        return;
    }

    QImage image(fileName);
    if (image.isNull()) {
        QMessageBox::warning(this, "选择头像", "这个文件无法作为图片打开。");
        setEditing(false);
        return;
    }

    // 打开裁剪窗口，确定后拿到 64x64 的裁剪结果
    AvatarCropDialog crop(image, this);
    crop.setWindowModality(Qt::ApplicationModal);
    QTimer::singleShot(0, &crop, [&crop]()
    {
        centerDialogOnScreen(&crop);
    });
    if (crop.exec() != QDialog::Accepted) {
        setEditing(false);
        return;
    }

    setAvatar(crop.croppedPixmap(128));
    setEditing(false);
}