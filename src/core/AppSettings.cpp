#include "core/AppSettings.h"

#include "core/InputValidator.h"

#include <QRegularExpression>
#include <QSettings>
#include <QStandardPaths>

namespace {

QVariant read(const char *key, const QVariant &fallback = {})
{
    return QSettings(AppSettings::path(), QSettings::IniFormat).value(QLatin1String(key), fallback);
}

void write(const char *key, const QVariant &value)
{
    QSettings(AppSettings::path(), QSettings::IniFormat).setValue(QLatin1String(key), value);
}

} // namespace

namespace AppSettings {

QString path()
{
    return QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation) + QStringLiteral("/assay.ini");
}

Appearance appearance()
{
    const QString v = read("app/appearance").toString();
    return v == QLatin1String("light") ? Appearance::Light : v == QLatin1String("dark") ? Appearance::Dark : Appearance::System;
}

void setAppearance(Appearance appearance)
{
    write("app/appearance", appearance == Appearance::Light  ? QStringLiteral("light")
                            : appearance == Appearance::Dark ? QStringLiteral("dark")
                                                             : QStringLiteral("system"));
}

QString defaultPingTarget() { return QStringLiteral("1.1.1.1"); }

QString pingTarget()
{
    const QString v = read("app/pingTarget").toString();
    return InputValidator::isTarget(v) ? v : defaultPingTarget(); // the file may have been edited
}

void setPingTarget(const QString &target) { write("app/pingTarget", target.trimmed()); }

QString distro()
{
    // The name becomes an argument of wsl.exe: only what distribution names consist of.
    static const QRegularExpression valid(QStringLiteral("^[A-Za-z0-9][A-Za-z0-9._-]{0,63}$"));
    const QString v = read("app/distro").toString();
    return valid.match(v).hasMatch() ? v : QStringLiteral("Ubuntu");
}

void setDistro(const QString &distro) { write("app/distro", distro.trimmed()); }

QByteArray windowGeometry() { return read("window/geometry").toByteArray(); }
QByteArray splitterState() { return read("window/splitter").toByteArray(); }
QString lastPage() { return read("window/page").toString(); }

void setWindow(const QByteArray &geometry, const QByteArray &splitter, const QString &page)
{
    write("window/geometry", geometry);
    write("window/splitter", splitter);
    write("window/page", page);
}

} // namespace AppSettings
