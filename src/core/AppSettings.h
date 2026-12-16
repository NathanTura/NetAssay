#pragma once

#include <QByteArray>
#include <QHash>
#include <QPointF>
#include <QSize>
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
QHash<QString, double> dashboardShares(); // where the dividers of the Dashboard are
void setDashboardShares(const QHash<QString, double> &shares);
qint64 bestChallenge(int level); // in ms, 0 when there is none
void setBestChallenge(int level, qint64 ms);
QSize assaySize(); // of the assistant's card; invalid until it was resized
void setAssaySize(const QSize &size);
QPointF assayPlace(); // of her button: 0,0 is the upper left corner, 1,1 the lower right one
void setAssayPlace(const QPointF &place);
void setWindow(const QByteArray &geometry, const QByteArray &splitter, const QString &page);

} // namespace AppSettings
