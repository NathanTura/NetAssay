#include "services/PacketService.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QStandardPaths>
#include <QTimer>
#include <QXmlStreamReader>
#include <utility>

namespace {

QString str(const QJsonObject &o, const char *key)
{
    return o.value(QLatin1String(key)).toString();
}

std::optional<int> optInt(const QJsonObject &o, const char *key)
{
    const QJsonValue v = o.value(QLatin1String(key));
    return v.isDouble() ? std::optional<int>(v.toInt()) : std::nullopt;
}

ScriptResult rejected(const QString &message)
{
    ScriptResult r;
    r.outcome = ScriptResult::Outcome::Rejected;
    r.message = message;
    r.finishedAt = QDateTime::currentDateTimeUtc();
    return r;
}

void readFields(QXmlStreamReader &xml, QList<PacketField> &into)
{
    while (xml.readNextStartElement()) {
        const QXmlStreamAttributes a = xml.attributes();
        const QString name = a.value(QLatin1String("name")).toString();
        if (name == QLatin1String("geninfo") || a.value(QLatin1String("hide")) == QLatin1String("yes")) {
            xml.skipCurrentElement();
            continue;
        }
        PacketField f;
        f.text = a.value(QLatin1String("showname")).toString();
        if (f.text.isEmpty())
            f.text = a.value(QLatin1String("show")).toString();
        if (f.text.isEmpty())
            f.text = name;
        readFields(xml, f.children);
        if (!f.text.isEmpty())
            into << f;
        else
            into << f.children; // an unnamed wrapper: keep what is inside it
    }
}

} // namespace

// ---- Parsing --------------------------------------------------------------------

PacketSummary PacketSummary::fromJson(const QJsonObject &o)
{
    PacketSummary p;
    p.number = o.value(QStringLiteral("number")).toInt();
    p.timeEpoch = o.value(QStringLiteral("time_epoch")).toDouble();
    p.source = str(o, "source");
    p.destination = str(o, "destination");
    p.sourcePort = optInt(o, "source_port");
    p.destinationPort = optInt(o, "destination_port");
    p.protocol = str(o, "protocol");
    p.length = o.value(QStringLiteral("length")).toInt();
    p.tcpFlags = str(o, "tcp_flags");
    p.info = str(o, "info");
    if (const QString dns = str(o, "dns_name"); !dns.isEmpty())
        p.name = (o.value(QStringLiteral("dns_response")).toBool() ? QStringLiteral("DNS answer: ")
                                                                   : QStringLiteral("DNS query: ")) + dns;
    else if (const QString method = str(o, "http_method"); !method.isEmpty())
        p.name = QStringLiteral("HTTP %1 %2%3").arg(method, str(o, "http_host"), str(o, "http_uri"));
    else if (const auto status = optInt(o, "http_status"))
        p.name = QStringLiteral("HTTP status %1").arg(*status);
    else if (const QString sni = str(o, "tls_server_name"); !sni.isEmpty())
        p.name = QStringLiteral("TLS to %1").arg(sni);
    return p;
}

std::optional<PacketList> PacketList::fromEnvelope(const QJsonObject &envelope, QString *error)
{
    const QJsonObject d = envelope.value(QStringLiteral("data")).toObject();
    if (str(envelope, "script") != QLatin1String("packet_analysis/read") || !d.value(QStringLiteral("packets")).isArray()) {
        if (error)
            *error = QStringLiteral("envelope is not a packet list");
        return std::nullopt;
    }
    PacketList list;
    list.truncated = d.value(QStringLiteral("truncated")).toBool();
    list.displayFilter = str(d, "display_filter");
    const QJsonObject file = d.value(QStringLiteral("file")).toObject();
    list.filePackets = file.value(QStringLiteral("packets")).toInt();
    if (const QJsonValue v = file.value(QStringLiteral("duration_s")); v.isDouble())
        list.durationSeconds = v.toDouble();
    for (const QJsonValue &v : envelope.value(QStringLiteral("sources")).toArray())
        list.sources << v.toString();
    for (const QJsonValue &v : envelope.value(QStringLiteral("errors")).toArray())
        list.notes << str(v.toObject(), "message");

    for (const QJsonValue &v : d.value(QStringLiteral("packets")).toArray())
        list.packets << PacketSummary::fromJson(v.toObject());
    return list;
}

QList<PacketField> PacketField::fromPdml(const QString &pdml)
{
    QXmlStreamReader xml(pdml);
    QList<PacketField> tree;
    while (!xml.atEnd()) {
        if (xml.readNext() == QXmlStreamReader::StartElement && xml.name() == QLatin1String("packet")) {
            readFields(xml, tree);
            break;
        }
    }
    return tree;
}

// ---- Service ----------------------------------------------------------------------

PacketService::PacketService(WslRunner *runner, QObject *parent)
    : QObject(parent)
    , m_runner(runner)
{
}

QString PacketService::capturesDir()
{
    return QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation) + QStringLiteral("/Assay captures");
}

QString PacketService::wiresharkPath()
{
    const QStringList candidates{qEnvironmentVariable("ProgramFiles") + QStringLiteral("/Wireshark/Wireshark.exe"),
                                 QStandardPaths::findExecutable(QStringLiteral("Wireshark"))};
    for (const QString &c : candidates) {
        if (!c.isEmpty() && QFileInfo(c).isFile())
            return QDir::cleanPath(c);
    }
    return {};
}

void PacketService::listInterfaces()
{
    m_runner->run({QStringLiteral("packet_analysis/interfaces.sh"), {}, 30000}, [this](const ScriptResult &result) {
        if (!result.ok()) {
            emit interfacesFailed(result);
            return;
        }
        QList<CaptureInterface> list;
        const QJsonArray array = result.envelope.value(QStringLiteral("data")).toObject()
                                     .value(QStringLiteral("interfaces")).toArray();
        for (const QJsonValue &v : array)
            list << CaptureInterface{str(v.toObject(), "name"), str(v.toObject(), "description")};
        emit interfacesListed(list);
    });
}

QString PacketService::startCapture(const QString &interfaceName, int seconds, int maxPackets,
                                    const QString &captureFilter)
{
    if (isCapturing())
        return QStringLiteral("A capture is already running.");
    if (!QDir().mkpath(m_capturesDir))
        return QStringLiteral("The folder %1 could not be created.").arg(m_capturesDir);
    const QString name = QStringLiteral("capture-%1.pcapng")
                             .arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss-zzz")));
    m_captureFile = QDir(m_capturesDir).absoluteFilePath(name);
    const QString wslFile = WslPath::fromWindows(m_captureFile);
    if (wslFile.isEmpty())
        return QStringLiteral("Ubuntu cannot reach the folder %1. It must be on a normal Windows drive.").arg(m_capturesDir);

    QStringList args{interfaceName, QString::number(seconds), QString::number(maxPackets), wslFile};
    if (const QString f = captureFilter.trimmed(); !f.isEmpty())
        args << f;
    m_captureDone = false;
    m_captureId = m_runner->runStream(
        {QStringLiteral("packet_analysis/capture.sh"), args, (seconds + 45) * 1000},
        [this](const QJsonObject &line) { handleCaptureLine(line); },
        [this](const ScriptResult &result) {
            sendLivePackets();
            m_captureId = 0;
            m_liveFile.clear();
            QFile::remove(m_captureFile + QStringLiteral(".stop"));
            if (m_captureDone)
                return;
            ScriptResult r = result;
            if (r.ok()) {
                r.outcome = ScriptResult::Outcome::InvalidOutput;
                r.message = QStringLiteral("the capture ended without a result");
            }
            emit captureFailed(r);
        });
    return {};
}

void PacketService::stopCapture()
{
    if (!isCapturing())
        return;
    // Ask politely: capture.sh sees this file, ends dumpcap and keeps the packets.
    QFile stop(m_captureFile + QStringLiteral(".stop"));
    const bool asked = stop.open(QIODevice::WriteOnly);
    stop.close();
    const quint64 id = m_captureId;
    QTimer::singleShot(asked ? 10000 : 0, this, [this, id] {
        if (m_captureId == id)
            m_runner->cancel(id); // it did not react: end it the hard way
    });
}

void PacketService::handleCaptureLine(const QJsonObject &line)
{
    const QString type = str(line, "type");
    if (type == QLatin1String("started")) {
        m_file.clear(); // the packets on screen are now those of the capture
        m_liveFile = str(line, "work_file");
        m_live.clear();
        emit captureStarted();
    } else if (type == QLatin1String("packet")) {
        if (m_live.isEmpty()) // busy traffic arrives in groups, not one by one
            QTimer::singleShot(100, this, &PacketService::sendLivePackets);
        m_live << PacketSummary::fromJson(line.value(QStringLiteral("packet")).toObject());
    } else if (type == QLatin1String("progress")) {
        emit captureProgress(line.value(QStringLiteral("packets")).toInt(),
                             line.value(QStringLiteral("file_bytes")).toInteger(),
                             line.value(QStringLiteral("elapsed_ms")).toInteger());
    } else if (type == QLatin1String("finished")) {
        m_captureDone = true;
        sendLivePackets();
        CaptureSummary s;
        s.windowsFile = m_captureFile;
        s.interfaceName = str(line, "interface");
        s.packets = line.value(QStringLiteral("packets")).toInt();
        s.dropped = line.value(QStringLiteral("dropped")).toInt();
        s.seconds = line.value(QStringLiteral("duration_s")).toDouble();
        s.reason = str(line, "reason");
        emit captureFinished(s);
    }
}

void PacketService::sendTestTraffic(const QString &interfaceName)
{
    m_runner->run({QStringLiteral("packet_analysis/test_traffic.sh"), {interfaceName}, 40000}, [this](const ScriptResult &result) {
        const QJsonObject d = result.envelope.value(QStringLiteral("data")).toObject();
        if (result.ok())
            emit testTrafficDone(d.value(QStringLiteral("sent")).toInt(), d.value(QStringLiteral("answered")).toInt());
        else
            emit testTrafficFailed(result);
    });
}

void PacketService::sendLivePackets()
{
    if (m_live.isEmpty())
        return;
    const QList<PacketSummary> packets = std::exchange(m_live, {});
    emit packetsCaptured(packets);
}

void PacketService::openFile(const QString &windowsFile, const QString &displayFilter)
{
    const QString wslFile = WslPath::fromWindows(windowsFile);
    if (wslFile.isEmpty()) {
        emit loadFailed(rejected(QStringLiteral("Ubuntu cannot reach this file. Copy it to a normal Windows drive first.")));
        return;
    }
    QStringList args{wslFile, QString::number(kMaxRows)};
    if (const QString f = displayFilter.trimmed(); !f.isEmpty())
        args << f;
    const quint64 generation = ++m_openGeneration;
    ++m_detailGeneration; // details still on their way belong to the old list
    emit loading();
    m_runner->run({QStringLiteral("packet_analysis/read.sh"), args, 190000},
                  [this, generation, windowsFile](const ScriptResult &result) {
                      if (generation != m_openGeneration)
                          return; // a newer file or filter was requested meanwhile
                      if (!result.ok()) {
                          emit loadFailed(result);
                          return;
                      }
                      QString error;
                      const auto list = PacketList::fromEnvelope(result.envelope, &error);
                      if (!list) {
                          ScriptResult bad = result;
                          bad.outcome = ScriptResult::Outcome::InvalidOutput;
                          bad.message = error;
                          emit loadFailed(bad);
                          return;
                      }
                      m_file = windowsFile;
                      emit packetsLoaded(*list);
                  });
}

void PacketService::loadDetails(int frame)
{
    const QString wslFile = m_liveFile.isEmpty() ? WslPath::fromWindows(m_file) : m_liveFile;
    if (wslFile.isEmpty())
        return;
    const quint64 generation = ++m_detailGeneration;
    m_runner->run({QStringLiteral("packet_analysis/details.sh"), {wslFile, QString::number(frame)}, 130000},
                  [this, generation, frame](const ScriptResult &result) {
                      if (generation != m_detailGeneration)
                          return; // another packet was selected meanwhile
                      const QJsonObject d = result.envelope.value(QStringLiteral("data")).toObject();
                      const QList<PacketField> tree = PacketField::fromPdml(str(d, "pdml"));
                      if (!result.ok() || tree.isEmpty()) {
                          ScriptResult bad = result;
                          if (bad.ok())
                              bad.message = QStringLiteral("the protocol tree could not be read");
                          emit detailsFailed(bad);
                          return;
                      }
                      emit detailsLoaded(frame, tree, str(d, "hex"));
                  });
}
