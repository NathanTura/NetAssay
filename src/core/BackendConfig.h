#pragma once

#include <QString>

// Where and how the Bash backend runs.
struct BackendConfig
{
    QString wslExecutable = QStringLiteral("wsl.exe");
    QString distro = QStringLiteral("Ubuntu"); // never rely on the WSL default distro
    QString backendDir;                         // Windows path of the backend/ folder

    // Finds the backend/ folder: $NETMAN_BACKEND_DIR, then next to the
    // executable, then the source tree this build came from. Empty if none
    // contains lib/common.sh.
    static QString locateBackendDir();

    // A config with the located backend folder and default distro.
    static BackendConfig defaults();
};

namespace WslPath {

// Converts a Windows path to the path Ubuntu sees:
//   C:\Users\me\x.sh                   -> /mnt/c/Users/me/x.sh
//   \\wsl.localhost\Ubuntu\home\me\x.sh -> /home/me/x.sh   (also \\wsl$\...)
// Returns an empty string for anything else (network shares, relative paths).
QString fromWindows(const QString &windowsPath);

} // namespace WslPath
