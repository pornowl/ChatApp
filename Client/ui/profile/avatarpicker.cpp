#include "avatarpicker.h"
#include "ui/dialogs/avatarcropdialog.h"

#include <QCursor>
#include <QFileDialog>
#include <QGuiApplication>
#include <QMessageBox>
#include <QScreen>
#include <QTimer>

static bool runCentered(QDialog &dialog)
{
    dialog.setWindowModality(Qt::ApplicationModal);
    QTimer::singleShot(0, &dialog, [&dialog] {
        auto *screen = QGuiApplication::screenAt(QCursor::pos());
        if (!screen)
            screen = QGuiApplication::primaryScreen();
        if (screen)
            dialog.move(screen->availableGeometry().center() - dialog.rect().center());
    });
    return dialog.exec() == QDialog::Accepted;
}

QPixmap Avatar::choose(QWidget *parent, const QString &title)
{
    QFileDialog dialog(parent, title, QString(), QStringLiteral("图片 (*.png *.jpg *.jpeg *.bmp)"));
    dialog.setOption(QFileDialog::DontUseNativeDialog);
    dialog.setFileMode(QFileDialog::ExistingFile);
    if (!runCentered(dialog))
        return {};

    const auto path = dialog.selectedFiles().value(0);
    if (path.isEmpty())
        return {};
    const QImage image(path);
    if (image.isNull()) {
        QMessageBox::warning(parent, title, QStringLiteral("这个文件无法作为图片打开。"));
        return {};
    }

    AvatarCropDialog crop(image, parent);
    return runCentered(crop) ? crop.croppedPixmap(128) : QPixmap();
}
