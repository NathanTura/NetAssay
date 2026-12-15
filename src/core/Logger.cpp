#include "core/Logger.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QMutex>
#include <QStandardPaths>
#include <QTextStream>

#include <cstdio>

namespace {

QMutex g_mutex;
QFile *g_file = nullptr;
QString g_path;
constexpr qint64 kRotateBytes = 1024 * 1024;

const char *levelName(QtMsgType type)
{
    switch (type) {
    case QtDebugMsg:    return "debug";
    case QtInfoMsg:     return "info";
    case QtWarningMsg:  return "warning";
    case QtCriticalMsg: return "critical";
    case QtFatalMsg:    return "fatal";
    }
    return "?";
}

void rotateIfNeeded()
{
    if (!g_file || g_file->size() < kRotateBytes)
        return;
    g_file->close();
    QFile::remove(g_path + QStringLiteral(".1"));
    QFile::rename(g_path, g_path + QStringLiteral(".1"));
    g_file->open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text);
}

void handler(QtMsgType type, const QMessageLogContext &context, const QString &message)
{
    const QString line = QStringLiteral("%1 %2 %3: %4\n")
                             .arg(QDateTime::currentDateTime().toString(Qt::ISODateWithMs),
                                  QString::fromLatin1(levelName(type)),
                                  QString::fromLatin1(context.category ? context.category : "default"),
                                  message);
    const QByteArray utf8 = line.toUtf8();
    {
        QMutexLocker lock(&g_mutex);
        if (g_file && g_file->isOpen()) {
            g_file->write(utf8);
            g_file->flush();
            rotateIfNeeded();
        }
    }
    std::fputs(utf8.constData(), stderr);
    if (type == QtFatalMsg)
        std::abort();
}

} // namespace

namespace Logger {

QString install()
{
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation)
                        + QStringLiteral("/logs");
    QDir().mkpath(dir);
    g_path = dir + QStringLiteral("/assay.log");
    g_file = new QFile(g_path);
    if (!g_file->open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text)) {
        delete g_file;
        g_file = nullptr;
        g_path.clear();
    }
    qInstallMessageHandler(handler);
    return g_path;
}

QString logFilePath()
{
    return g_path;
}

} // namespace Logger
