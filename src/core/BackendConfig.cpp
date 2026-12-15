#include "core/BackendConfig.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QRegularExpression>

namespace {

bool isBackendDir(const QString &dir)
{
    return !dir.isEmpty() && QFileInfo::exists(dir + QStringLiteral("/lib/common.sh"));
}

} // namespace

QString BackendConfig::locateBackendDir()
{
    QStringList candidates;
    const QString fromEnv = qEnvironmentVariable("NETMAN_BACKEND_DIR");
    if (!fromEnv.isEmpty())
        candidates << fromEnv;
    if (QCoreApplication::instance()) {
        const QString appDir = QCoreApplication::applicationDirPath();
        candidates << appDir + QStringLiteral("/backend") << appDir + QStringLiteral("/../backend");
    }
#ifdef NETMAN_BACKEND_SOURCE_DIR
    candidates << QStringLiteral(NETMAN_BACKEND_SOURCE_DIR);
#endif
    for (const QString &c : std::as_const(candidates)) {
        const QString clean = QDir::cleanPath(QDir::fromNativeSeparators(c));
        if (isBackendDir(clean))
            return clean;
    }
    return {};
}

BackendConfig BackendConfig::defaults()
{
    BackendConfig config;
    config.backendDir = locateBackendDir();
    return config;
}

namespace WslPath {

QString fromWindows(const QString &windowsPath)
{
    const QString p = QDir::fromNativeSeparators(windowsPath);

    // Drive path: C:/Users/... -> /mnt/c/Users/...
    static const QRegularExpression drive(QStringLiteral("^([A-Za-z]):(/.*)?$"));
    if (const auto m = drive.match(p); m.hasMatch()) {
        QString rest = m.captured(2);
        if (rest.isEmpty())
            rest = QStringLiteral("/");
        return QStringLiteral("/mnt/") + m.captured(1).toLower() + QDir::cleanPath(rest);
    }

    // Linux filesystem through the WSL share: //wsl.localhost/Ubuntu/home/... -> /home/...
    static const QRegularExpression share(
        QStringLiteral("^//(?:wsl\\.localhost|wsl\\$)/[^/]+(/.*)?$"), QRegularExpression::CaseInsensitiveOption);
    if (const auto m = share.match(p); m.hasMatch()) {
        const QString rest = m.captured(1);
        return rest.isEmpty() ? QStringLiteral("/") : QDir::cleanPath(rest);
    }
    return {};
}

} // namespace WslPath
