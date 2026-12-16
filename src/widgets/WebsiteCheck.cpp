#include "widgets/WebsiteCheck.h"

#include "core/InputValidator.h"
#include "services/DiagnosticsService.h"
#include "ui/Theme.h"
#include "widgets/StatusStamp.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
#include <QPushButton>
#include <QStyle>
#include <QUrl>
#include <QVBoxLayout>

namespace {

QString ms(double value) { return QStringLiteral("%1 ms").arg(value, 0, 'f', value < 10 ? 1 : 0); }

} // namespace

WebsiteCheck::WebsiteCheck(QWidget *parent)
    : QWidget(parent)
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(14);

    auto *row = new QHBoxLayout;
    row->setSpacing(8);
    m_input = new QLineEdit(this);
    m_input->setPlaceholderText(QStringLiteral("Type a website, for example google.com"));
    m_input->setAccessibleName(QStringLiteral("Website to check"));
    m_input->setMaxLength(300);
    m_input->setMinimumWidth(160);
    m_input->setMaximumWidth(380);
    m_button = new QPushButton(QStringLiteral("Check"), this);
    m_verdict = new QLabel(this);
    m_verdict->setObjectName(QStringLiteral("checkVerdict"));
    m_verdict->setWordWrap(true);
    m_verdict->setTextInteractionFlags(Qt::TextSelectableByMouse);
    row->addWidget(m_input, 3);
    row->addWidget(m_button);
    row->addSpacing(8);
    row->addWidget(m_verdict, 4);
    layout->addLayout(row);

    auto *steps = new QHBoxLayout;
    steps->setSpacing(18);
    const QString titles[] = {QStringLiteral("Name"), QStringLiteral("Ping"), QStringLiteral("Website")};
    for (int i = 0; i < StepCount; ++i) {
        auto *cell = new QHBoxLayout;
        cell->setSpacing(9);
        m_symbols[i] = new QLabel(this);
        m_symbols[i]->setFixedSize(18, 20);
        auto *words = new QVBoxLayout;
        words->setSpacing(1);
        auto *title = new QLabel(titles[i], this);
        title->setObjectName(QStringLiteral("sectionTitle"));
        m_texts[i] = new QLabel(this);
        m_texts[i]->setObjectName(QStringLiteral("sectionNote"));
        m_texts[i]->setWordWrap(true);
        m_texts[i]->setAlignment(Qt::AlignLeft | Qt::AlignTop);
        m_texts[i]->setMinimumHeight(2 * QFontMetrics(Theme::uiFont(13)).lineSpacing()); // two lines never move the page
        m_texts[i]->setTextInteractionFlags(Qt::TextSelectableByMouse);
        words->addWidget(title);
        words->addWidget(m_texts[i]);
        cell->addWidget(m_symbols[i], 0, Qt::AlignTop);
        cell->addLayout(words, 1);
        steps->addLayout(cell, 1);
    }
    layout->addLayout(steps);

    setStep(Name, MeasurementState::NotTested, QStringLiteral("Does the name exist?"));
    setStep(Ping, MeasurementState::NotTested, QStringLiteral("Does it answer, and how fast?"));
    setStep(Web, MeasurementState::NotTested, QStringLiteral("Does it accept visitors?"));

    connect(m_button, &QPushButton::clicked, this, &WebsiteCheck::submit);
    connect(m_input, &QLineEdit::returnPressed, this, &WebsiteCheck::submit);
    connect(Theme::notifier(), &Theme::Notifier::changed, this, &WebsiteCheck::drawSymbols);
}

QString WebsiteCheck::hostIn(const QString &text)
{
    const QString s = text.trimmed();
    return s.contains(QLatin1String("://")) ? QUrl(s).host() : s.section(QLatin1Char('/'), 0, 0);
}

void WebsiteCheck::submit()
{
    if (!m_button->isEnabled())
        return;
    const QString host = hostIn(m_input->text());
    const QString problem = InputValidator::targetProblem(host);
    if (!problem.isEmpty()) {
        setVerdict(problem, true);
        return;
    }
    m_host = host;
    m_isAddress = InputValidator::isIpv4(host) || InputValidator::isIpv6(host);
    m_button->setEnabled(false);
    setVerdict(QStringLiteral("Checking %1…").arg(host), false);
    const QString waiting = QStringLiteral("Waiting for the name");
    if (m_isAddress)
        setStep(Name, MeasurementState::NotTested, QStringLiteral("Not needed, this is an address"));
    else
        setStep(Name, MeasurementState::Pending, QStringLiteral("Looking it up…"));
    setStep(Ping, MeasurementState::Pending, m_isAddress ? QStringLiteral("Sending 3 pings…") : waiting);
    setStep(Web, MeasurementState::Pending, m_isAddress ? QStringLiteral("Connecting…") : waiting);
    emit checkRequested(host, m_isAddress);
}

void WebsiteCheck::applyName(const ScriptResult &dns)
{
    const auto r = dns.ok() ? DnsResult::fromEnvelope(dns.envelope, nullptr) : std::nullopt;
    const QStringList addresses = !r ? QStringList() : !r->addresses.isEmpty() ? r->addresses : r->systemResolver;
    if (!addresses.isEmpty()) {
        setStep(Name, MeasurementState::Ok, QStringLiteral("Found at %1").arg(addresses.first()));
        setStep(Ping, MeasurementState::Pending, QStringLiteral("Sending 3 pings…"));
        setStep(Web, MeasurementState::Pending, QStringLiteral("Connecting…"));
        return;
    }
    setStep(Name, MeasurementState::Failed, !r ? dns.message : r->nxdomain ? QStringLiteral("This name does not exist") : QStringLiteral("No address was found"));
    setStep(Ping, MeasurementState::NotTested, QStringLiteral("Not tested without an address"));
    setStep(Web, MeasurementState::NotTested, QStringLiteral("Not tested without an address"));
    finishIfDone();
}

void WebsiteCheck::applyPing(const ScriptResult &ping)
{
    const auto r = ping.ok() ? PingResult::fromEnvelope(ping.envelope, nullptr) : std::nullopt;
    if (!r)
        setStep(Ping, MeasurementState::Failed, ping.message.isEmpty() ? QStringLiteral("The result could not be read") : ping.message);
    else if (!r->reachable)
        setStep(Ping, MeasurementState::Failed, QStringLiteral("No answer. Many websites ignore pings"));
    else
        setStep(Ping, MeasurementState::Ok,
                (r->avgMs ? QStringLiteral("Answers in %1").arg(ms(*r->avgMs)) : QStringLiteral("Answers"))
                    + (r->received < r->transmitted ? QStringLiteral(", %1 of %2 times").arg(r->received).arg(r->transmitted) : QString()));
    finishIfDone();
}

void WebsiteCheck::applyWeb(const ScriptResult &port)
{
    const auto r = port.ok() ? PortResult::fromEnvelope(port.envelope, nullptr) : std::nullopt;
    if (!r)
        setStep(Web, MeasurementState::Failed, port.message.isEmpty() ? QStringLiteral("The result could not be read") : port.message);
    else if (r->connectMs)
        setStep(Web, MeasurementState::Ok, QStringLiteral("Accepts connections, %1").arg(ms(*r->connectMs)));
    else
        setStep(Web, MeasurementState::Failed, r->result == QLatin1String("closed") ? QStringLiteral("No website here (port 443 is closed)")
                                                                                     : QStringLiteral("No answer on port 443"));
    finishIfDone();
}

void WebsiteCheck::finishIfDone()
{
    for (const MeasurementState s : m_states) {
        if (s == MeasurementState::Pending)
            return;
    }
    m_button->setEnabled(true);
    if (!nameIsKnown())
        setVerdict(QStringLiteral("%1 was not found").arg(m_host), true);
    else if (m_states[Web] == MeasurementState::Ok)
        setVerdict(QStringLiteral("%1 is up").arg(m_host), false);
    else if (m_states[Ping] == MeasurementState::Ok)
        setVerdict(QStringLiteral("%1 is on, but has no website that answers").arg(m_host), false);
    else
        setVerdict(QStringLiteral("%1 did not answer").arg(m_host), true);
}

void WebsiteCheck::setStep(Step step, MeasurementState state, const QString &text)
{
    m_states[step] = state;
    m_texts[step]->setText(text);
    m_texts[step]->setToolTip(text);
    drawSymbols();
}

void WebsiteCheck::drawSymbols()
{
    const qreal ratio = devicePixelRatioF();
    for (int i = 0; i < StepCount; ++i) {
        QPixmap mark(QSize(18, 20) * ratio);
        mark.setDevicePixelRatio(ratio);
        mark.fill(Qt::transparent);
        {
            QPainter p(&mark);
            p.translate(9, 10);
            p.scale(1.3, 1.3);
            Stamp::paintSymbol(&p, {0, 0}, m_states[i]);
        }
        m_symbols[i]->setPixmap(mark);
    }
}

void WebsiteCheck::setVerdict(const QString &text, bool isProblem)
{
    m_verdict->setText(text);
    if (m_verdict->property("problem").toBool() != isProblem) {
        m_verdict->setProperty("problem", isProblem);
        m_verdict->style()->unpolish(m_verdict);
        m_verdict->style()->polish(m_verdict);
    }
}

QString WebsiteCheck::stepText(Step step) const { return m_texts[step]->text(); }
QString WebsiteCheck::verdict() const { return m_verdict->text(); }
