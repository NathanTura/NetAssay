#pragma once

#include <QByteArray>
#include <QString>

// The user's choices, kept in one INI file in the app's configuration folder.
namespace AppSettings {

enum class Appearance { System, Light, Dark };
enum class Animations { System, On, Off }; // System: the setting "Animation effects" of Windows

QString path(); // also used by the host monitor and the recent targets

Appearance appearance();
void setAppearance(Appearance appearance);

Animations animations();
void setAnimations(Animations animations);

// The address behind "Internet reachability" on the Dashboard.
QString defaultPingTarget();
QString pingTarget();
void setPingTarget(const QString &target);

// The WSL distribution the scripts run in; used from the next start on.
QString distro();
void setDistro(const QString &distro);

QByteArray windowGeometry();
QByteArray splitterState();
QString lastPage();
void setWindow(const QByteArray &geometry, const QByteArray &splitter, const QString &page);

} // namespace AppSettings
