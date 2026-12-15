#pragma once

#include <QString>

// Application identity in one place, so the window title, the status bar,
// reports and QSettings all agree.
namespace AppInfo {

// Product name.
inline QString displayName()
{
    return QStringLiteral("AssayNet");
}

// Name of the data folder (%LOCALAPPDATA%/NetmanQT/Assay). Stays as it was before
// the product was renamed, so saved hosts, speed tests and workspaces are kept.
inline QString storageName()
{
    return QStringLiteral("Assay");
}

// What the product is (the assignment's title).
inline QString descriptiveName()
{
    return QStringLiteral("Network Utility Manager");
}

inline QString windowTitle()
{
    // Ends with the application name, otherwise Qt would append it again.
    return descriptiveName() + QStringLiteral(" — ") + displayName();
}

inline QString organization()
{
    return QStringLiteral("NetmanQT");
}

// NETMAN_VERSION is defined by CMake from project(VERSION ...).
inline QString version()
{
    return QStringLiteral(NETMAN_VERSION);
}

} // namespace AppInfo
