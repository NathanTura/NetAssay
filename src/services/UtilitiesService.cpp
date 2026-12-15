#include "services/UtilitiesService.h"

#include <QJsonArray>

namespace {

QString str(const QJsonObject &o, const char *key) { return o.value(QLatin1String(key)).toString(); }

std::optional<qint64> number(const QJsonObject &o, const char *key)
{
    const QJsonValue v = o.value(QLatin1String(key));
    return v.isDouble() ? std::optional<qint64>(v.toInteger()) : std::nullopt;
}

std::optional<int> smallNumber(const QJsonObject &o, const char *key)
{
    const auto n = number(o, key);
    return n ? std::optional<int>(int(*n)) : std::nullopt;
}

} // namespace

std::optional<SystemInfo> SystemInfo::fromEnvelope(const QJsonObject &envelope, QString *error)
{
    const QJsonObject d = envelope.value(QStringLiteral("data")).toObject();
    if (str(envelope, "script") != QLatin1String("utilities/system_info") || d.isEmpty()) {
        if (error)
            *error = QStringLiteral("envelope is not a system information result");
        return std::nullopt;
    }
    SystemInfo s;
    s.os = str(d, "os");
    s.kernel = str(d, "kernel");
    s.hostname = str(d, "hostname");
    const QJsonObject cpu = d.value(QStringLiteral("cpu")).toObject();
    s.cpuModel = str(cpu, "model");
    s.architecture = str(cpu, "architecture");
    s.logicalCpus = smallNumber(cpu, "logical");
    s.cores = smallNumber(cpu, "cores");
    const QJsonObject memory = d.value(QStringLiteral("memory")).toObject();
    s.memoryTotal = number(memory, "total");
    s.memoryUsed = number(memory, "used");
    s.memoryAvailable = number(memory, "available");
    s.swapTotal = number(memory, "swap_total");
    s.swapUsed = number(memory, "swap_used");
    for (const QJsonValue &v : d.value(QStringLiteral("disks")).toArray()) {
        const QJsonObject o = v.toObject();
        s.disks << Disk{str(o, "path"), number(o, "total").value_or(0), number(o, "used").value_or(0),
                        number(o, "available").value_or(0)};
    }
    s.upSince = str(d, "up_since");
    s.uptimeSeconds = number(d, "uptime_s");
    s.collectedAt = QDateTime::fromString(str(envelope, "collected_at"), Qt::ISODate);
    for (const QJsonValue &v : envelope.value(QStringLiteral("sources")).toArray())
        s.sources << v.toString();
    for (const QJsonValue &v : envelope.value(QStringLiteral("errors")).toArray())
        s.notes << str(v.toObject(), "message");
    return s;
}

QList<DiffRow> FileComparison::pairLines(const QStringList &marked)
{
    using K = DiffRow::Kind;
    QList<DiffRow> rows;
    QStringList removed, added;
    int lineA = 0, lineB = 0;
    const auto flush = [&] {
        for (int i = 0; i < qMax(removed.size(), added.size()); ++i) {
            DiffRow r;
            const bool inA = i < removed.size();
            const bool inB = i < added.size();
            r.kind = inA && inB ? K::Modified : inA ? K::Removed : K::Added;
            if (inA) {
                r.lineA = ++lineA;
                r.a = removed.at(i);
            }
            if (inB) {
                r.lineB = ++lineB;
                r.b = added.at(i);
            }
            rows << r;
        }
        removed.clear();
        added.clear();
    };
    for (const QString &line : marked) {
        const QChar mark = line.isEmpty() ? QChar() : line.front();
        if (mark == QLatin1Char('-')) {
            if (!added.isEmpty())
                flush(); // a new change begins
            removed << line.mid(1);
        } else if (mark == QLatin1Char('+')) {
            added << line.mid(1);
        } else {
            flush();
            rows << DiffRow{K::Same, ++lineA, ++lineB, line.mid(1), line.mid(1)};
        }
    }
    flush();
    return rows;
}

std::optional<FileComparison> FileComparison::fromEnvelope(const QJsonObject &envelope, QString *error)
{
    const QJsonObject d = envelope.value(QStringLiteral("data")).toObject();
    if (str(envelope, "script") != QLatin1String("utilities/compare") || !d.value(QStringLiteral("identical")).isBool()) {
        if (error)
            *error = QStringLiteral("envelope is not a file comparison");
        return std::nullopt;
    }
    FileComparison c;
    c.identical = d.value(QStringLiteral("identical")).toBool();
    c.onlyLineEndings = d.value(QStringLiteral("only_line_endings")).toBool();
    const QString kind = str(d, "kind");
    c.kind = kind == QLatin1String("binary") ? Kind::Binary : kind == QLatin1String("too_large") ? Kind::TooLarge : Kind::Text;
    c.sizeA = number(d, "size_a").value_or(0);
    c.sizeB = number(d, "size_b").value_or(0);
    c.firstDifferenceByte = number(d, "first_difference_byte");
    QStringList marked;
    for (const QJsonValue &v : d.value(QStringLiteral("lines")).toArray())
        marked << v.toString();
    c.rows = pairLines(marked);
    for (const DiffRow &r : std::as_const(c.rows)) {
        c.modified += r.kind == DiffRow::Kind::Modified;
        c.removed += r.kind == DiffRow::Kind::Removed;
        c.added += r.kind == DiffRow::Kind::Added;
    }
    return c;
}

// ---- Service -------------------------------------------------------------------------

UtilitiesService::UtilitiesService(WslRunner *runner, QObject *parent)
    : QObject(parent)
    , m_runner(runner)
{
}

void UtilitiesService::readSystemInfo()
{
    m_runner->run({QStringLiteral("utilities/system_info.sh"), {}, 30000}, [this](const ScriptResult &result) {
        QString error;
        const auto info = result.ok() ? SystemInfo::fromEnvelope(result.envelope, &error) : std::nullopt;
        if (info) {
            emit systemInfoReady(*info);
            return;
        }
        ScriptResult bad = result;
        if (result.ok()) {
            bad.outcome = ScriptResult::Outcome::InvalidOutput;
            bad.message = error;
        }
        emit systemInfoFailed(bad);
    });
}

void UtilitiesService::compare(const QString &windowsFileA, const QString &windowsFileB)
{
    const quint64 generation = ++m_compareGeneration;
    const QString a = WslPath::fromWindows(windowsFileA);
    const QString b = WslPath::fromWindows(windowsFileB);
    if (a.isEmpty() || b.isEmpty()) {
        ScriptResult r;
        r.outcome = ScriptResult::Outcome::Rejected;
        r.message = QStringLiteral("Ubuntu cannot reach this file. Give the full path of a file on a normal Windows drive.");
        r.finishedAt = QDateTime::currentDateTimeUtc();
        emit compareFailed(r);
        return;
    }
    m_runner->run({QStringLiteral("utilities/compare.sh"), {a, b}, 60000}, [this, generation](const ScriptResult &result) {
        if (generation != m_compareGeneration)
            return; // other files were chosen meanwhile
        QString error;
        const auto comparison = result.ok() ? FileComparison::fromEnvelope(result.envelope, &error) : std::nullopt;
        if (comparison) {
            emit compared(*comparison);
            return;
        }
        ScriptResult bad = result;
        if (result.ok()) {
            bad.outcome = ScriptResult::Outcome::InvalidOutput;
            bad.message = error;
        }
        emit compareFailed(bad);
    });
}
