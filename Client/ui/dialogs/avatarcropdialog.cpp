#include "avatarcropdialog.h"

#include <QDialogButtonBox>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <QtMath>

namespace {

constexpr int kCropSize = 300;      // 裁剪框边长，同时也决定了预览窗口的大小
constexpr double kMaxZoom = 8.0;

} // namespace

AvatarCropView::AvatarCropView(const QImage &image, QWidget *parent)
    : QWidget{parent}
    , m_image{image}
{
    setFixedSize(kCropSize, kCropSize);
    setCursor(Qt::OpenHandCursor);

    const double w = m_image.width();
    const double h = m_image.height();

    // 短边铺满裁剪框，保证一开始看不到空白
    m_cover_scale = kCropSize / qMin(w, h);
    m_center = QPointF(w / 2.0, h / 2.0);
}

double AvatarCropView::scale() const
{
    return m_cover_scale * m_zoom;
}

void AvatarCropView::clampCenter()
{
    const double half = kCropSize / (2.0 * scale());   // 裁剪框半宽对应的图像像素
    const double iw = m_image.width();
    const double ih = m_image.height();

    m_center.setX(qBound(half, m_center.x(), iw - half));
    m_center.setY(qBound(half, m_center.y(), ih - half));
}

void AvatarCropView::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHints(QPainter::SmoothPixmapTransform | QPainter::Antialiasing);

    p.fillRect(rect(), QColor(24, 26, 32));

    // 图片：平移到裁剪框中心，再按当前比例缩放
    const double s = scale();
    p.save();
    p.translate(width() / 2.0, height() / 2.0);
    p.scale(s, s);
    p.translate(-m_center.x(), -m_center.y());
    p.drawImage(QPointF(0, 0), m_image);
    p.restore();

    // 圆形参考线：提示最终圆形头像会裁掉哪部分
    p.setPen(QPen(QColor(255, 255, 255, 150), 1.0, Qt::DashLine));
    p.setBrush(Qt::NoBrush);
    p.drawEllipse(rect().adjusted(1, 1, -1, -1));

    // 外框
    p.setPen(QPen(QColor(255, 255, 255, 220), 2.0));
    p.setBrush(Qt::NoBrush);
    p.drawRect(rect().adjusted(1, 1, -1, -1));
}

void AvatarCropView::mousePressEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton) {
        m_dragging = true;
        m_drag_pos = event->position();
        m_drag_center = m_center;
        setCursor(Qt::ClosedHandCursor);
    }
}

void AvatarCropView::mouseMoveEvent(QMouseEvent *event)
{
    if (!m_dragging)
        return;

    // 鼠标往右拖，图片跟着往右走，所以裁剪框中心在图像里往左移
    const QPointF delta = event->position() - m_drag_pos;
    m_center = m_drag_center - delta / scale();
    clampCenter();
    update();
}

void AvatarCropView::mouseReleaseEvent(QMouseEvent *)
{
    m_dragging = false;
    setCursor(Qt::OpenHandCursor);
}

void AvatarCropView::wheelEvent(QWheelEvent *event)
{
    const int steps = event->angleDelta().y() / 120;
    if (steps == 0)
        return;

    m_zoom = qBound(1.0, m_zoom * qPow(1.15, steps), kMaxZoom);
    clampCenter();
    update();
}

QImage AvatarCropView::croppedImage(int size) const
{
    if (m_image.isNull() || size <= 0)
        return QImage();

    // 裁剪框里现在看到的图像区域（图像坐标）
    const double side = kCropSize / scale();
    const QRectF source(m_center.x() - side / 2.0, m_center.y() - side / 2.0, side, side);

    QRect sourceRect = source.toRect();
    if (!m_image.rect().contains(sourceRect))   // 取整可能会多出 1 像素
        sourceRect = sourceRect.intersected(m_image.rect());

    return m_image.copy(sourceRect)
        .scaled(size, size, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
}

AvatarCropDialog::AvatarCropDialog(const QImage &image, QWidget *parent)
    : QDialog{parent}
{
    setWindowTitle("裁剪头像");

    m_view = new AvatarCropView(image, this);

    QLabel *hint = new QLabel("拖动图片调整位置，滚轮缩放", this);
    hint->setAlignment(Qt::AlignCenter);
    hint->setStyleSheet("color: #888888; font-size: 12px;");

    QDialogButtonBox *buttons =
        new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    buttons->button(QDialogButtonBox::Ok)->setText("确定");
    buttons->button(QDialogButtonBox::Cancel)->setText("取消");

    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    QVBoxLayout *layout = new QVBoxLayout(this);
    layout->addWidget(m_view);
    layout->addWidget(hint);
    layout->addWidget(buttons);
    layout->setSizeConstraint(QLayout::SetFixedSize);
}

QImage AvatarCropDialog::croppedImage(int size) const
{
    return m_view ? m_view->croppedImage(size) : QImage();
}

QPixmap AvatarCropDialog::croppedPixmap(int size) const
{
    return QPixmap::fromImage(croppedImage(size));
}
