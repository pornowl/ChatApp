#pragma once

#include <QFrame>

class BaseProfile;

// 资料行默认只读，群主等特殊权限由页面在加载数据后设置。
class ProfileCard : public QFrame
{
public:
    ProfileCard(const QString &name, QWidget *parent);
    BaseProfile *profile() const { return m_profile; }

private:
    BaseProfile *m_profile;
};
