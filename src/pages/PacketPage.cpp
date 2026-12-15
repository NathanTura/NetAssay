#include "pages/PacketPage.h"

#include "app/PageRegistry.h"
#include "models/PacketModel.h"
#include "ui/Theme.h"
#include "widgets/PageHeader.h"
#include "widgets/TableStyle.h"
#include "widgets/StatePanel.h"

#include <QComboBox>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QItemSelectionModel>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QProcess>
#include <QPushButton>
#include <QScrollArea>
#include <QSpinBox>
#include <QSplitter>
#include <QTableView>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace {

const QString kFileFilter = QStringLiteral("Capture files (*.pcapng *.pcap *.cap);;All files (*)");

QPushButton *secondary(const QString &text, QWidget *parent)
{
    auto *b = new QPushButton(text, parent);
    b->setProperty("variant", QStringLiteral("secondary"));
    return b;
}

void addFields(QTreeWidgetItem *parent, const QList<PacketField> &fields)
{
    for (const PacketField &f : fields) {
        auto *item = new QTreeWidgetItem(parent, {f.text});
        item->setToolTip(0, f.text);
        addFields(item, f.children);
    }
}

} // namespace

PacketPage::PacketPage(PacketService *service, QWidget *parent)
    : QWidget(parent)
    , m_service(service)
{
    setObjectName(QStringLiteral("pageRoot"));
    setAttribute(Qt::WA_StyledBackground);
    const PageInfo &info = PageRegistry::pages().at(PageRegistry::indexOf(QStringLiteral("packets")));

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    auto *header = new PageHeader(info.title, info.description, this);
    layout->addWidget(header);

    auto *bars = new QVBoxLayout;
    bars->setContentsMargins(32, 14, 32, 8);
    bars->setSpacing(8);

    // Capture.
    auto *captureRow = new QHBoxLayout;
    captureRow->setSpacing(8);
    m_interface = new QComboBox(this);
    m_interface->setAccessibleName(QStringLiteral("Capture interface"));
    m_interface->setMinimumWidth(100);
    m_seconds = new QSpinBox(this);
    m_seconds->setRange(1, 300);
    m_seconds->setValue(10);
    m_seconds->setSuffix(QStringLiteral(" s"));
    m_seconds->setAccessibleName(QStringLiteral("Capture duration in seconds"));
    m_max = new QSpinBox(this);
    m_max->setRange(1, 100000);
    m_max->setValue(1000);
    m_max->setSuffix(QStringLiteral(" packets"));
    m_max->setToolTip(QStringLiteral("The capture stops at this many packets, or at the time limit"));
    m_max->setAccessibleName(QStringLiteral("Maximum packets"));
    m_captureFilter = new QLineEdit(this);
    m_captureFilter->setMinimumWidth(80);
    m_captureFilter->setPlaceholderText(QStringLiteral("Capture filter (optional), e.g. tcp port 443"));
    m_captureFilter->setToolTip(QStringLiteral("Decides which packets are saved. Uses BPF syntax: tcp port 443, icmp, host 1.1.1.1"));
    m_captureFilter->setAccessibleName(QStringLiteral("Capture filter"));
    m_capture = new QPushButton(QStringLiteral("Start capture"), this);
    captureRow->addWidget(m_interface);
    captureRow->addWidget(m_seconds);
    captureRow->addWidget(m_max);
    captureRow->addWidget(m_captureFilter, 1);
    captureRow->addWidget(m_capture);
    bars->addLayout(captureRow);

    // File.
    auto *fileRow = new QHBoxLayout;
    fileRow->setSpacing(8);
    m_open = secondary(QStringLiteral("Open file…"), this);
    m_export = secondary(QStringLiteral("Save a copy…"), this);
    m_wireshark = secondary(QStringLiteral("Open in Wireshark"), this);
    m_wireshark->setToolTip(QStringLiteral("Open this file in the Wireshark desktop program, if it is installed"));
    m_fileLabel = new QLabel(QStringLiteral("No file open"), this);
    m_fileLabel->setObjectName(QStringLiteral("sectionNote"));
    m_fileLabel->setWordWrap(true);
    fileRow->addWidget(m_open);
    fileRow->addWidget(m_export);
    fileRow->addWidget(m_wireshark);
    fileRow->addWidget(m_fileLabel, 1);
    bars->addLayout(fileRow);

    // Display filter.
    auto *filterRow = new QHBoxLayout;
    filterRow->setSpacing(8);
    m_displayFilter = new QLineEdit(this);
    m_displayFilter->setPlaceholderText(QStringLiteral("Display filter, e.g. dns, tcp.port == 443, ip.addr == 1.1.1.1"));
    m_displayFilter->setToolTip(QStringLiteral("Decides which packets of the file are shown. Uses Wireshark syntax; the file is not changed"));
    m_displayFilter->setClearButtonEnabled(true);
    m_displayFilter->setAccessibleName(QStringLiteral("Display filter"));
    m_apply = secondary(QStringLiteral("Apply filter"), this);
    filterRow->addWidget(m_displayFilter, 1);
    filterRow->addWidget(m_apply);
    bars->addLayout(filterRow);

    m_problem = new QLabel(this);
    m_problem->setObjectName(QStringLiteral("validationText"));
    m_problem->setWordWrap(true);
    m_problem->hide();
    bars->addWidget(m_problem);
    m_status = new QLabel(this);
    m_status->setObjectName(QStringLiteral("sectionNote"));
    m_status->setWordWrap(true);
    bars->addWidget(m_status);
    layout->addLayout(bars);

    // Shown until there are packets.
    auto *stateScroll = new QScrollArea(this);
    stateScroll->setWidgetResizable(true);
    stateScroll->setFrameShape(QFrame::NoFrame);
    auto *stateContents = new QWidget;
    stateContents->setObjectName(QStringLiteral("pageScrollContents"));
    stateScroll->setWidget(stateContents);
    m_stateHost = stateScroll;
    auto *sl = new QVBoxLayout(stateContents);
    sl->setContentsMargins(32, 10, 32, 22);
    m_state = new StatePanel(StatePanel::Kind::Empty, stateContents);
    m_state->setTitle(QStringLiteral("No packets yet"));
    m_state->setBody(QStringLiteral("Start a capture, or open a PCAP or PCAPNG file."));
    sl->addWidget(m_state);
    sl->addSpacing(14);
    auto *notes = new QLabel(
        QStringLiteral("What you can capture: the traffic of Ubuntu in WSL. Windows programs such as your browser do not "
                       "appear, because WSL has its own virtual network card. To look at other traffic, open a capture "
                       "file made elsewhere.\n\n"
                       "Two kinds of filter: a capture filter decides what is saved, and what it leaves out is gone. A "
                       "display filter only decides what is shown, and you can change it at any time. They use "
                       "different syntax: “tcp port 443” against “tcp.port == 443”.\n\n"
                       "Only capture on networks and devices you own or are allowed to analyse. Captures can contain "
                       "private data; they are saved on this PC only, in Documents\\Assay captures."),
        stateContents);
    notes->setObjectName(QStringLiteral("methodText"));
    notes->setWordWrap(true);
    notes->setMaximumWidth(820);
    sl->addWidget(notes);
    sl->addStretch(1);
    layout->addWidget(stateScroll, 1);

    // Packet list above, protocol tree and raw bytes below.
    m_split = new QSplitter(Qt::Vertical, this);
    m_split->setObjectName(QStringLiteral("contentSplitter"));
    m_split->setChildrenCollapsible(false);
    m_split->setContentsMargins(32, 0, 32, 16);
    m_model = new PacketModel(this);
    m_table = new QTableView(m_split);
    m_table->setModel(m_model);
    m_table->setAccessibleName(QStringLiteral("Packets"));
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);
    TableStyle::apply(m_table, 28);
    QHeaderView *h = m_table->horizontalHeader();
    h->setHighlightSections(false);
    h->setStretchLastSection(true);
    const QList<int> widths{52, 112, 132, 66, 132, 66, 88, 62, 104, 260};
    for (int c = 0; c < widths.size(); ++c)
        m_table->setColumnWidth(c, widths.at(c));

    auto *bottom = new QSplitter(Qt::Horizontal, m_split);
    bottom->setObjectName(QStringLiteral("contentSplitter"));
    bottom->setChildrenCollapsible(false);
    m_tree = new QTreeWidget(bottom);
    m_tree->setHeaderLabel(QStringLiteral("Protocol tree"));
    m_tree->setAccessibleName(QStringLiteral("Decoded protocol tree"));
    m_tree->header()->setStretchLastSection(true);
    m_hex = new QPlainTextEdit(bottom);
    m_hex->setReadOnly(true);
    m_hex->setLineWrapMode(QPlainTextEdit::NoWrap);
    m_hex->setFont(Theme::monoFont(12));
    m_hex->setPlaceholderText(QStringLiteral("Raw bytes of the selected packet"));
    m_hex->setAccessibleName(QStringLiteral("Raw bytes"));
    bottom->setSizes({560, 520});
    m_split->setSizes({360, 230});
    m_split->hide();
    layout->addWidget(m_split, 1);

    m_export->setEnabled(false);
    m_wireshark->setEnabled(false);
    m_apply->setEnabled(false);
    m_capture->setEnabled(false);

    if (!m_service) {
        m_open->setEnabled(false);
        m_state->setKind(StatePanel::Kind::Unavailable);
        m_state->setTitle(QStringLiteral("No backend in this window"));
        m_state->setBody(QStringLiteral("This window has no connection to WSL, so packets cannot be read."));
        return;
    }

    connect(m_capture, &QPushButton::clicked, this, &PacketPage::toggleCapture);
    connect(m_captureFilter, &QLineEdit::returnPressed, this, [this] {
        if (!m_service->isCapturing())
            toggleCapture();
    });
    connect(m_open, &QPushButton::clicked, this, &PacketPage::openFile);
    connect(m_export, &QPushButton::clicked, this, &PacketPage::exportFile);
    connect(m_wireshark, &QPushButton::clicked, this, &PacketPage::openInWireshark);
    connect(m_apply, &QPushButton::clicked, this, &PacketPage::applyFilter);
    connect(m_displayFilter, &QLineEdit::returnPressed, this, &PacketPage::applyFilter);
    connect(m_table->selectionModel(), &QItemSelectionModel::currentRowChanged, this, [this](const QModelIndex &current) {
        m_tree->clear();
        m_hex->clear();
        if (current.isValid())
            m_service->loadDetails(m_model->packetAt(current.row()).number);
    });

    connect(m_service, &PacketService::interfacesListed, this, &PacketPage::showInterfaces);
    connect(m_service, &PacketService::interfacesFailed, this, &PacketPage::showInterfacesFailure);
    connect(m_service, &PacketService::captureStarted, this,
            [this] { m_status->setText(QStringLiteral("Capturing on %1…").arg(m_interface->currentData().toString())); });
    connect(m_service, &PacketService::captureProgress, this, [this](int packets, qint64 bytes, qint64 ms) {
        m_status->setText(QStringLiteral("Capturing on %1: %2 packets in %3 s (%4 KB)")
                              .arg(m_interface->currentData().toString())
                              .arg(packets)
                              .arg(ms / 1000.0, 0, 'f', 1)
                              .arg(bytes / 1000.0, 0, 'f', 1));
    });
    connect(m_service, &PacketService::captureFinished, this, [this](const CaptureSummary &s) {
        setCapturing(false);
        m_captureNote = QStringLiteral("Captured on %1 for %2 s (%3), %4")
                            .arg(s.interfaceName)
                            .arg(s.seconds, 0, 'f', 1)
                            .arg(s.reason, s.dropped == 0 ? QStringLiteral("none dropped")
                                                          : QStringLiteral("%1 packets dropped").arg(s.dropped));
        m_displayFilter->clear();
        m_service->openFile(s.windowsFile);
    });
    connect(m_service, &PacketService::captureFailed, this, &PacketPage::showCaptureFailure);
    connect(m_service, &PacketService::loading, this,
            [this] { m_status->setText(QStringLiteral("Reading packets with tshark…")); });
    connect(m_service, &PacketService::packetsLoaded, this, &PacketPage::showPackets);
    connect(m_service, &PacketService::loadFailed, this, &PacketPage::showLoadFailure);
    connect(m_service, &PacketService::detailsLoaded, this, &PacketPage::showDetails);
    connect(m_service, &PacketService::detailsFailed, this, [this](const ScriptResult &r) {
        m_tree->clear();
        new QTreeWidgetItem(m_tree, {QStringLiteral("Could not decode this packet: %1").arg(r.message)});
    });
}

void PacketPage::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    if (m_service && !m_asked) {
        m_asked = true;
        m_status->setText(QStringLiteral("Looking for capture interfaces…"));
        m_service->listInterfaces();
    }
}

void PacketPage::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    const bool narrow = width() < 900;
    for (int c : {int(PacketModel::SourcePort), int(PacketModel::DestinationPort), int(PacketModel::Flags)})
        m_table->setColumnHidden(c, narrow);
}

void PacketPage::showInterfaces(const QList<CaptureInterface> &interfaces)
{
    m_interface->clear();
    for (const CaptureInterface &i : interfaces) {
        m_interface->addItem(i.name, i.name);
        m_interface->setItemData(m_interface->count() - 1, i.description, Qt::ToolTipRole);
    }
    m_canCapture = m_interface->count() > 0;
    setCapturing(false);
    if (m_model->rowCount() == 0)
        m_status->setText(m_canCapture ? QStringLiteral("Ready to capture.")
                                       : QStringLiteral("No network interface can be captured. You can still open files."));
}

void PacketPage::showInterfacesFailure(const ScriptResult &result)
{
    m_canCapture = false;
    setCapturing(false);
    m_asked = false; // try again the next time the page is opened
    m_status->setText(QStringLiteral("Live capture is not available. Opening files works if tshark is installed."));
    setProblem(result.message);
}

void PacketPage::setCapturing(bool capturing)
{
    m_capture->setText(capturing ? QStringLiteral("Stop") : QStringLiteral("Start capture"));
    m_capture->setEnabled(capturing || m_canCapture);
    for (QWidget *w : {static_cast<QWidget *>(m_interface), static_cast<QWidget *>(m_seconds),
                       static_cast<QWidget *>(m_max), static_cast<QWidget *>(m_captureFilter),
                       static_cast<QWidget *>(m_open)})
        w->setEnabled(!capturing);
}

void PacketPage::setProblem(const QString &text)
{
    m_problem->setText(text);
    m_problem->setVisible(!text.isEmpty());
}

void PacketPage::toggleCapture()
{
    setProblem({});
    if (m_service->isCapturing()) {
        m_capture->setEnabled(false);
        m_status->setText(QStringLiteral("Stopping and saving…"));
        m_service->stopCapture();
        return;
    }
    if (!m_canCapture)
        return;
    const QString problem = m_service->startCapture(m_interface->currentData().toString(), m_seconds->value(),
                                                    m_max->value(), m_captureFilter->text());
    if (!problem.isEmpty()) {
        setProblem(problem);
        return;
    }
    setCapturing(true);
    m_status->setText(QStringLiteral("Starting the capture…"));
}

void PacketPage::showCaptureFailure(const ScriptResult &result)
{
    setCapturing(false);
    m_status->setText(result.outcome == ScriptResult::Outcome::Cancelled
                          ? QStringLiteral("The capture was ended and nothing was saved.")
                          : QStringLiteral("Nothing was captured."));
    setProblem(result.outcome == ScriptResult::Outcome::Cancelled ? QString() : result.message);
}

void PacketPage::openFile()
{
    const QString start = QDir(PacketService::capturesDir()).exists() ? PacketService::capturesDir() : QString();
    const QString file = QFileDialog::getOpenFileName(this, QStringLiteral("Open a capture file"), start, kFileFilter);
    if (file.isEmpty())
        return;
    setProblem({});
    m_captureNote.clear();
    m_displayFilter->clear();
    m_service->openFile(file);
}

void PacketPage::exportFile()
{
    const QString source = m_service->currentFile();
    const QString target = QFileDialog::getSaveFileName(this, QStringLiteral("Save a copy of the whole capture"),
                                                        QFileInfo(source).fileName(), kFileFilter);
    if (target.isEmpty() || QFileInfo(target) == QFileInfo(source))
        return;
    // The dialog has already asked before replacing an existing file.
    if (QFile::exists(target) && !QFile::remove(target)) {
        setProblem(QStringLiteral("%1 could not be replaced.").arg(QDir::toNativeSeparators(target)));
        return;
    }
    QFile in(source);
    if (in.copy(target)) {
        setProblem({});
        m_status->setText(QStringLiteral("Saved a copy of all packets to %1").arg(QDir::toNativeSeparators(target)));
    } else {
        setProblem(QStringLiteral("The copy failed: %1").arg(in.errorString()));
    }
}

void PacketPage::openInWireshark()
{
    const QString exe = PacketService::wiresharkPath();
    if (exe.isEmpty()) {
        setProblem(QStringLiteral("Wireshark for Windows is not installed, so this file cannot be opened in it. You can "
                                  "get it from wireshark.org. Everything on this page works without it."));
        return;
    }
    if (!QProcess::startDetached(exe, {QDir::toNativeSeparators(m_service->currentFile())}))
        setProblem(QStringLiteral("Wireshark could not be started."));
}

void PacketPage::applyFilter()
{
    if (m_service->currentFile().isEmpty())
        return;
    setProblem({});
    m_service->openFile(m_service->currentFile(), m_displayFilter->text());
}

void PacketPage::showPackets(const PacketList &list)
{
    m_stateHost->hide();
    m_split->show();
    m_tree->clear();
    m_hex->clear();
    m_model->setPackets(list.packets);

    const QString file = m_service ? m_service->currentFile() : QString();
    m_fileLabel->setText(file.isEmpty() ? QString() : QFileInfo(file).fileName());
    m_fileLabel->setToolTip(QDir::toNativeSeparators(file));
    m_export->setEnabled(!file.isEmpty());
    m_apply->setEnabled(!file.isEmpty());
    m_wireshark->setEnabled(!file.isEmpty());

    QStringList parts;
    const int n = int(list.packets.size());
    if (list.truncated)
        parts << QStringLiteral("Showing the first %1 matching packets of %2 in the file; use a display filter to narrow it")
                     .arg(n).arg(list.filePackets);
    else if (!list.displayFilter.isEmpty())
        parts << QStringLiteral("%1 of %2 packets match “%3”").arg(n).arg(list.filePackets).arg(list.displayFilter);
    else
        parts << QStringLiteral("%1 packets").arg(list.filePackets);
    if (!m_captureNote.isEmpty())
        parts << m_captureNote;
    parts << list.notes;
    m_status->setText(parts.join(QStringLiteral(" · ")));
    if (n > 0)
        m_table->selectRow(0);
}

void PacketPage::showLoadFailure(const ScriptResult &result)
{
    // The packets already on screen stay: they are still what the file holds.
    setProblem(result.message);
    if (m_model->rowCount() > 0 || (m_service && !m_service->currentFile().isEmpty()))
        m_status->setText(QStringLiteral("The list below is unchanged."));
    else
        m_status->setText(QStringLiteral("The file was not opened."));
}

void PacketPage::showDetails(int frame, const QList<PacketField> &tree, const QString &hex)
{
    m_tree->clear();
    m_tree->setHeaderLabel(QStringLiteral("Packet %1").arg(frame));
    addFields(m_tree->invisibleRootItem(), tree);
    m_hex->setPlainText(hex);
}

QString PacketPage::statusText() const { return m_status->text(); }
QString PacketPage::problemText() const { return m_problem->isHidden() ? QString() : m_problem->text(); }
