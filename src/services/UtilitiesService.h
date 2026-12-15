#pragma once

#include "core/WslRunner.h"

#include <QList>
#include <QObject>
#include <optional>

// The Ubuntu system, as reported by uname, lscpu, free, df and uptime.
// A value that could not be read stays empty; it is never replaced by a guess.
struct SystemInfo
{
    struct Disk
    {
        QString path;
        qint64 total = 0, used = 0, available = 0;
    };
    QString os, kernel, hostname, cpuModel, architecture;
    std::optional<int> logicalCpus, cores;
    std::optional<qint64> memoryTotal, memoryUsed, memoryAvailable, swapTotal, swapUsed;
    QList<Disk> disks;
    QString upSince; // the system's own local time
    std::optional<qint64> uptimeSeconds;
    QDateTime collectedAt;
    QStringList sources;
    QStringList notes; // what could not be read

    static std::optional<SystemInfo> fromEnvelope(const QJsonObject &envelope, QString *error);
};

// One row of the side-by-side view.
struct DiffRow
{
    enum class Kind { Same, Modified, Removed, Added };
    Kind kind = Kind::Same;
    int lineA = 0, lineB = 0; // 0: no line on this side
    QString a, b;
};

struct FileComparison
{
    enum class Kind { Text, Binary, TooLarge };
    Kind kind = Kind::Text;
    bool identical = false;
    bool onlyLineEndings = false;
    qint64 sizeA = 0, sizeB = 0;
    std::optional<qint64> firstDifferenceByte; // counted from 1, as cmp does
    QList<DiffRow> rows;
    int modified = 0, removed = 0, added = 0;

    static std::optional<FileComparison> fromEnvelope(const QJsonObject &envelope, QString *error);
    // diff marks lines "=", "-" or "+". A removed line next to an added one counts as modified.
    static QList<DiffRow> pairLines(const QStringList &marked);
};

class UtilitiesService : public QObject
{
    Q_OBJECT

public:
    explicit UtilitiesService(WslRunner *runner, QObject *parent = nullptr);

    void readSystemInfo();
    void compare(const QString &windowsFileA, const QString &windowsFileB);

signals:
    void systemInfoReady(const SystemInfo &info);
    void systemInfoFailed(const ScriptResult &result);
    void compared(const FileComparison &comparison);
    void compareFailed(const ScriptResult &result);

private:
    WslRunner *m_runner;
    quint64 m_compareGeneration = 0;
};
