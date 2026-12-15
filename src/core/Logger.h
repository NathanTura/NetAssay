#pragma once

#include <QString>

// File logging for the whole app. Every qDebug/qInfo/qWarning/qCritical line
// (including each backend command the runner executes and its outcome) goes to
//   %LOCALAPPDATA%\NetmanQT\Assay\logs\assay.log
// as well as to stderr. The file is rotated to assay.log.1 at 1 MB.
namespace Logger {

// Installs the message handler. Returns the log file path, or empty if the
// file could not be opened (logging then continues on stderr only).
QString install();

QString logFilePath();

} // namespace Logger
