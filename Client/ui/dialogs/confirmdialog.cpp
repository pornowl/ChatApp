#include "confirmdialog.h"
#include "ui/common/theme.h"

#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>

ConfirmDialog::ConfirmDialog(const QString &title, const QString &message,
                             const QString &confirmText, QWidget *parent)
    : AppDialog(parent, "confirmDialog", title, {380, 190}, "confirmCard")
{
    auto *root = body();
    root->setContentsMargins(23, 13, 23, 17);
    root->setSpacing(10);
    m_message = new QLabel(message, this);
    m_message->setWordWrap(true);
    root->addWidget(m_message);
    root->addStretch(1);

    auto *confirm = addActions(confirmText, 90, Action::Destructive);
    connect(confirm, &QPushButton::clicked, this, &QDialog::accept);
    finishSetup();
}

void ConfirmDialog::applyContentTheme()
{
    const AppTheme &t = AppTheme::instance();
    if (m_message)
        m_message->setStyleSheet(QStringLiteral("color:%1; font-size:13px;")
                                     .arg(t.css(t.textPrimary())));
}
