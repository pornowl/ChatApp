#include "profilecard.h"
#include "baseprofile.h"
#include "ui/common/theme.h"

#include <QVBoxLayout>

ProfileCard::ProfileCard(const QString &name, QWidget *parent)
    : QFrame(parent), m_profile(new BaseProfile(this))
{
    setObjectName(name);
    setAttribute(Qt::WA_StyledBackground);
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    m_profile->setPermissions(false, false, false);
    layout->addWidget(m_profile);

    auto refresh = [this] {
        const auto &t = AppTheme::instance();
        setStyleSheet(QStringLiteral("QFrame#%1 { background:%2; border:1px solid %3; border-radius:10px; }")
                          .arg(objectName(), t.css(t.cardBg()), t.css(t.borderColor())));
    };
    connect(&AppTheme::instance(), &AppTheme::modeChanged, this, refresh);
    refresh();
}
