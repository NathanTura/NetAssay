#include "pages/PacketPage.h"

#include "app/PageRegistry.h"
#include "models/PacketModel.h"
#include "ui/Motion.h"
#include "ui/Theme.h"
#include "widgets/PacketTimeline.h"
#include "widgets/PageHeader.h"
#include "widgets/ReadingWidth.h"
#include "widgets/TableStyle.h"
#include "widgets/StatePanel.h"
#include "widgets/TrafficMap.h"

#include <QButtonGroup>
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
#include <QMenu>
#include <QPlainTextEdit>
#include <QProcess>
#include <QPushButton>
#include <QRegularExpression>
#include <QScrollArea>
#include <QScrollBar>
#include <QSpinBox>
#include <QSplitter>
#include <QTableView>
#include <QTreeWidget>
#include <QVBoxLayout>
#include <tuple>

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

    // One row: capture on the left, files on the right.
    auto *mainRow = new QHBoxLayout;
    mainRow->setSpacing(8);
    m_interface = new QComboBox(this);
    m_interface->setAccessibleName(QStringLiteral("Capture interface"));
    m_interface->setMinimumWidth(100);
    m_capture = new QPushButton(QStringLiteral("Start capture"), this);
    m_options = secondary(QStringLiteral("Options"), this);
    m_options->setCheckable(true);
    m_options->setToolTip(QStringLiteral("Duration, number of packets and capture filter"));
    m_traffic = secondary(QStringLiteral("Send test traffic"), this);
    m_traffic->setToolTip(QStringLiteral("Ubuntu pings 1.1.1.1, looks up example.com and opens it with HTTP and HTTPS.\n"
                                         "Real packets to look at, a few kilobytes in all"));
    m_traffic->hide(); // only during a capture
    m_fileLabel = new QLabel(this);
    m_fileLabel->setObjectName(QStringLiteral("sectionNote"));
    m_fileLabel->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    m_fileLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    m_open = secondary(QStringLiteral("Open file\u2026"), this);
    m_file = secondary(QStringLiteral("File"), this);
    m_file->setProperty("hasMenu", true);
    auto *fileMenu = new QMenu(m_file);
    m_export = fileMenu->addAction(QStringLiteral("Save a copy\u2026"));
    m_wireshark = fileMenu->addAction(QStringLiteral("Open in Wireshark"));
    m_file->setMenu(fileMenu);
    mainRow->addWidget(m_interface);
    mainRow->addWidget(m_capture);
    mainRow->addWidget(m_options);
    mainRow->addWidget(m_traffic);
    mainRow->addWidget(m_fileLabel, 1);
    mainRow->addWidget(m_open);
    mainRow->addWidget(m_file);
    bars->addLayout(mainRow);

    // Opened with "Options".
    m_optionRow = new QWidget(this);
    auto *optionRow = new QHBoxLayout(m_optionRow);
    optionRow->setContentsMargins(0, 0, 0, 0);
    optionRow->setSpacing(8);
    const auto key = [this](const QString &text) {
        auto *l = new QLabel(text, m_optionRow);
        l->setObjectName(QStringLiteral("methodKey"));
        return l;
    };
    m_seconds = new QSpinBox(m_optionRow);
    m_seconds->setRange(1, 300);
    m_seconds->setValue(60); // long enough to watch; Stop ends it earlier
    m_seconds->setSuffix(QStringLiteral(" s"));
    m_seconds->setAccessibleName(QStringLiteral("Capture duration in seconds"));
    m_max = new QSpinBox(m_optionRow);
    m_max->setRange(1, 100000);
    m_max->setValue(1000);
    m_max->setSuffix(QStringLiteral(" packets"));
    m_max->setAccessibleName(QStringLiteral("Maximum packets"));
    m_captureFilter = new QLineEdit(m_optionRow);
    m_captureFilter->setMinimumWidth(80);
    m_captureFilter->setPlaceholderText(QStringLiteral("Save only, e.g. tcp port 443"));
    m_captureFilter->setToolTip(QStringLiteral("Decides which packets are saved. Uses BPF syntax: tcp port 443, icmp, host 1.1.1.1"));
    m_captureFilter->setAccessibleName(QStringLiteral("Capture filter"));
    optionRow->addWidget(key(QStringLiteral("Stop after")));
    optionRow->addWidget(m_seconds);
    optionRow->addWidget(key(QStringLiteral("or")));
    optionRow->addWidget(m_max);
    optionRow->addWidget(m_captureFilter, 1);
    m_optionRow->hide();
    bars->addWidget(m_optionRow);
    connect(m_options, &QPushButton::toggled, m_optionRow, &QWidget::setVisible);

    // Only with a file on screen: what to show of it.
    m_filterRow = new QWidget(this);
    auto *filterRow = new QHBoxLayout(m_filterRow);
    filterRow->setContentsMargins(0, 0, 0, 0);
    filterRow->setSpacing(6);
    m_displayFilter = new QLineEdit(m_filterRow);
    m_displayFilter->setMinimumWidth(120);
    m_displayFilter->setPlaceholderText(QStringLiteral("Show only, e.g. ip.addr == 1.1.1.1"));
    m_displayFilter->setToolTip(QStringLiteral("Decides which packets of the file are shown. Uses Wireshark syntax; the file is not changed"));
    m_displayFilter->setClearButtonEnabled(true);
    m_displayFilter->setAccessibleName(QStringLiteral("Display filter"));
    m_apply = secondary(QStringLiteral("Apply"), m_filterRow);
    filterRow->addWidget(m_displayFilter, 1);
    filterRow->addWidget(m_apply);
    filterRow->addSpacing(6);
    for (const auto &[name, filter, tip] : {std::tuple{"All", "", "Every packet"}, std::tuple{"DNS", "dns", "Name lookups"},
                                            std::tuple{"HTTP", "http", "Unencrypted web traffic"}, std::tuple{"TLS", "tls", "Encrypted connections"},
                                            std::tuple{"TCP problems", "tcp.analysis.flags", "Retransmissions, lost packets and similar"}}) {
        QPushButton *b = secondary(QString::fromLatin1(name), m_filterRow);
        b->setProperty("density", QStringLiteral("compact"));
        b->setToolTip(QString::fromLatin1(tip));
        connect(b, &QPushButton::clicked, this, [this, text = QString::fromLatin1(filter)] {
            m_displayFilter->setText(text);
            applyFilter();
        });
        filterRow->addWidget(b);
    }
    m_filterRow->hide();
    bars->addWidget(m_filterRow);

    m_problem = new QLabel(this);
    m_problem->setObjectName(QStringLiteral("validationText"));
    m_problem->setWordWrap(true);
    m_problem->hide();
    bars->addWidget(m_problem);
    m_status = new QLabel(this);
    m_status->setObjectName(QStringLiteral("sectionNote"));
    m_status->setWordWrap(true);
    // Beside it, as soon as there are packets: how to look at them.
    m_views = new QWidget(this);
    auto *views = new QHBoxLayout(m_views);
    views->setContentsMargins(0, 0, 0, 0);
    views->setSpacing(0);
    m_listButton = secondary(QStringLiteral("List"), m_views);
    m_listButton->setProperty("segment", QStringLiteral("first"));
    m_listButton->setToolTip(QStringLiteral("Every packet in a row of its own"));
    m_mapButton = secondary(QStringLiteral("Map"), m_views);
    m_mapButton->setProperty("segment", QStringLiteral("last"));
    m_mapButton->setToolTip(QStringLiteral("The same packets, flying between the addresses that sent them"));
    auto *viewGroup = new QButtonGroup(this);
    for (QPushButton *b : {m_listButton, m_mapButton}) {
        b->setProperty("density", QStringLiteral("compact"));
        b->setCheckable(true);
        viewGroup->addButton(b);
        views->addWidget(b);
    }
    m_listButton->setChecked(true);
    connect(m_mapButton, &QPushButton::toggled, this, &PacketPage::showView);
    m_views->hide();
    auto *statusRow = new QHBoxLayout;
    statusRow->setSpacing(16);
    statusRow->addWidget(m_status, 1);
    statusRow->addWidget(m_views);
    bars->addLayout(statusRow);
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
    showNothingYet();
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
    addWithReadingWidth(sl, notes);
    sl->addStretch(1);
    layout->addWidget(stateScroll, 1);

    m_timeline = new PacketTimeline(this);
    auto *timelineRow = new QHBoxLayout;
    timelineRow->setContentsMargins(32, 2, 32, 6);
    timelineRow->addWidget(m_timeline);
    layout->addLayout(timelineRow);
    m_timeline->hide();
    connect(m_timeline, &PacketTimeline::packetChosen, this, [this](int row) {
        m_table->selectRow(row);
        m_table->scrollTo(m_model->index(row, 0), QAbstractItemView::PositionAtCenter);
    });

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

    m_map = new TrafficMap(this);
    layout->addWidget(m_map, 1);
    m_map->hide();
    connect(m_map, &TrafficMap::addressChosen, this, &PacketPage::showPacketsOf);

    m_file->setEnabled(false);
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
    connect(m_traffic, &QPushButton::clicked, this, [this] {
        setProblem({});
        m_traffic->setEnabled(false);
        Motion::setBusy(m_traffic, true);
        m_service->sendTestTraffic(m_interface->currentData().toString());
    });
    const auto trafficOver = [this] {
        m_traffic->setEnabled(true);
        Motion::setBusy(m_traffic, false);
    };
    connect(m_service, &PacketService::testTrafficDone, this, trafficOver);
    connect(m_service, &PacketService::testTrafficFailed, this, [this, trafficOver](const ScriptResult &r) {
        trafficOver();
        setProblem(QStringLiteral("The test traffic could not be sent: %1").arg(r.message));
    });
    connect(m_open, &QPushButton::clicked, this, &PacketPage::openFile);
    connect(m_export, &QAction::triggered, this, &PacketPage::exportFile);
    connect(m_wireshark, &QAction::triggered, this, &PacketPage::openInWireshark);
    connect(m_apply, &QPushButton::clicked, this, &PacketPage::applyFilter);
    connect(m_displayFilter, &QLineEdit::returnPressed, this, &PacketPage::applyFilter);
    connect(m_table->selectionModel(), &QItemSelectionModel::currentRowChanged, this, [this](const QModelIndex &current) {
        m_tree->clear();
        m_hex->clear();
        m_timeline->setCurrent(current.row());
        if (current.isValid())
            m_service->loadDetails(m_model->packetAt(current.row()).number);
    });

    connect(m_service, &PacketService::interfacesListed, this, &PacketPage::showInterfaces);
    connect(m_service, &PacketService::interfacesFailed, this, &PacketPage::showInterfacesFailure);
    connect(m_service, &PacketService::captureStarted, this,
            [this] {
                Motion::setBusy(m_capture, false);
                beginLiveList(m_interface->currentData().toString());
            });
    connect(m_service, &PacketService::packetsCaptured, this, &PacketPage::addLivePackets);
    connect(m_service, &PacketService::captureProgress, this, [this](int packets, qint64 bytes, qint64 ms) {
        QString text = QStringLiteral("Capturing on %1: %2 packets in %3 s (%4 KB)")
                           .arg(m_interface->currentData().toString())
                           .arg(packets)
                           .arg(ms / 1000.0, 0, 'f', 1)
                           .arg(bytes / 1000.0, 0, 'f', 1);
        if (m_model->rowCount() >= PacketService::kMaxRows)
            text += QStringLiteral(" · the list shows the first %1").arg(PacketService::kMaxRows);
        m_status->setText(text);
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
    if (m_stateHost->isVisibleTo(this))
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
    if (!capturing)
        Motion::setBusy(m_capture, false);
    m_capture->setText(capturing ? QStringLiteral("Stop") : QStringLiteral("Start capture"));
    m_capture->setEnabled(capturing || m_canCapture);
    m_traffic->setVisible(capturing);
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
        Motion::setBusy(m_capture, true);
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
    Motion::setBusy(m_capture, true); // until dumpcap really listens
    m_status->setText(QStringLiteral("Starting the capture…"));
}

void PacketPage::showNothingYet()
{
    m_state->setKind(StatePanel::Kind::Empty);
    m_state->setTitle(QStringLiteral("No packets yet"));
    m_state->setBody(QStringLiteral("Start a capture, or open a PCAP or PCAPNG file."));
}

void PacketPage::showView()
{
    const bool map = m_mapButton->isChecked();
    m_views->setVisible(m_hasPackets);
    // First what goes, then what comes: the two never need room at the same time.
    if (map)
        m_split->hide();
    m_map->setVisible(m_hasPackets && map);
    m_split->setVisible(m_hasPackets && !map);
    // The map has a time line of its own.
    m_timeline->setVisible(m_hasPackets && !map && !m_timeline->bars().isEmpty());
}

void PacketPage::showPacketsOf(const QString &address)
{
    static const QRegularExpression v4(QStringLiteral("^\\d{1,3}(\\.\\d{1,3}){3}$"));
    static const QRegularExpression v6(QStringLiteral("^(?=.*:.*:)[0-9A-Fa-f:.]+$"));
    static const QRegularExpression mac(QStringLiteral("^([0-9A-Fa-f]{2}:){5}[0-9A-Fa-f]{2}$"));
    const bool four = v4.match(address).hasMatch();
    const bool six = v6.match(address).hasMatch() && !mac.match(address).hasMatch();
    m_listButton->setChecked(true);
    if (!m_live && (four || six)) {
        m_displayFilter->setText((four ? QStringLiteral("ip.addr == %1") : QStringLiteral("ipv6.addr == %1")).arg(address));
        applyFilter();
        return;
    }
    // A running capture has no file to filter yet, and for a hardware address no
    // filter means only these packets: go to the newest one instead.
    for (int row = m_model->rowCount() - 1; row >= 0; --row) {
        const PacketSummary &p = m_model->packetAt(row);
        if (p.source != address && p.destination != address)
            continue;
        m_table->selectRow(row);
        m_table->scrollTo(m_model->index(row, 0), QAbstractItemView::PositionAtCenter);
        return;
    }
}

bool PacketPage::mapOffered() const { return !m_views->isHidden(); }

void PacketPage::beginLiveList(const QString &interfaceName)
{
    m_live = true;
    m_hasPackets = false;
    m_applied.clear();
    m_model->setPackets({});
    m_timeline->setPackets({});
    m_map->beginLive();
    m_tree->clear();
    m_tree->setHeaderLabel(QStringLiteral("Protocol tree"));
    m_hex->clear();
    m_fileLabel->clear();
    m_fileLabel->setToolTip({});
    m_file->setEnabled(false); // there is no finished file yet
    m_filterRow->hide();
    showView();
    m_state->setKind(StatePanel::Kind::Loading);
    m_state->setTitle(QStringLiteral("Waiting for the first packet"));
    m_state->setBody(QStringLiteral("Ubuntu has sent and received nothing on %1 since the capture started, which is "
                                    "normal when it is idle. Press Send test traffic to see packets arrive.").arg(interfaceName));
    m_stateHost->show();
    m_status->setText(QStringLiteral("Capturing on %1…").arg(interfaceName));
}

void PacketPage::addLivePackets(const QList<PacketSummary> &packets)
{
    if (!m_live || packets.isEmpty())
        return;
    m_stateHost->hide();
    m_hasPackets = true;
    showView();
    // Follow the newest packet, unless the user has scrolled up or picked one.
    const QScrollBar *bar = m_table->verticalScrollBar();
    const bool follow = bar->value() >= bar->maximum() && !m_table->currentIndex().isValid();
    m_model->appendPackets(packets);
    m_timeline->setPackets(m_model->packets());
    m_timeline->setCurrent(m_table->currentIndex().row());
    m_map->addPackets(packets);
    showView(); // the time line has something to show now
    if (follow)
        m_table->scrollToBottom();
}

void PacketPage::showCaptureFailure(const ScriptResult &result)
{
    setCapturing(false);
    if (m_live) { // what was on screen was not saved
        m_live = false;
        m_model->setPackets({});
        m_timeline->setPackets({});
        m_map->setPackets({});
        m_hasPackets = false;
        showView();
        showNothingYet();
        m_stateHost->show();
    }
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
        Motion::confirm(m_file);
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
    if (!m_service || m_service->currentFile().isEmpty())
        return;
    setProblem({});
    m_service->openFile(m_service->currentFile(), m_displayFilter->text());
}

void PacketPage::showPackets(const PacketList &list)
{
    // After a live capture the same packets come again, now from the saved file.
    // The view stays where it was: on the chosen packet, or at the newest one.
    const bool wasLive = m_live && m_model->rowCount() > 0;
    const int chosen = !wasLive ? 0 : m_table->currentIndex().isValid() ? m_table->currentIndex().row() : m_model->rowCount() - 1;
    m_live = false;
    m_stateHost->hide();
    m_tree->clear();
    m_hex->clear();
    m_model->setPackets(list.packets);
    m_applied = list.displayFilter;

    const QString file = m_service ? m_service->currentFile() : QString();
    m_fileLabel->setText(file.isEmpty() ? QString() : QFileInfo(file).fileName());
    m_fileLabel->setToolTip(QDir::toNativeSeparators(file));
    m_file->setEnabled(!file.isEmpty());
    m_filterRow->show();
    m_timeline->setPackets(list.packets);
    m_map->setPackets(list.packets);
    m_hasPackets = true;
    if (list.packets.isEmpty() && list.filePackets == 0) // an empty file: nothing to map
        m_listButton->setChecked(true);
    showView();
    m_views->setVisible(!list.packets.isEmpty() || list.filePackets > 0);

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
        m_table->selectRow(qMin(chosen, n - 1));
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

bool PacketPage::filterShown() const { return !m_filterRow->isHidden(); }
QString PacketPage::statusText() const { return m_status->text(); }
QString PacketPage::problemText() const { return m_problem->isHidden() ? QString() : m_problem->text(); }
