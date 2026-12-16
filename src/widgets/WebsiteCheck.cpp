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
        m_texts[i]->setTextFormat(Qt::PlainText); // page titles are written by strangers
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
    setStep(Web, MeasurementState::NotTested, QStringLiteral("Does its page open?"));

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
    m_status = 0;
    m_button->setEnabled(false);
    setVerdict(QStringLiteral("Checking %1…").arg(host), false);
    const QString waiting = QStringLiteral("Waiting for the name");
    if (m_isAddress)
        setStep(Name, MeasurementState::NotTested, QStringLiteral("Not needed, this is an address"));
    else
        setStep(Name, MeasurementState::Pending, QStringLiteral("Looking it up…"));
    setStep(Ping, MeasurementState::Pending, m_isAddress ? QStringLiteral("Sending 3 pings…") : waiting);
    setStep(Web, MeasurementState::Pending, m_isAddress ? QStringLiteral("Opening the page…") : waiting);
    emit checkRequested(host, m_isAddress);
}

void WebsiteCheck::applyName(const ScriptResult &dns)
{
    const auto r = dns.ok() ? DnsResult::fromEnvelope(dns.envelope, nullptr) : std::nullopt;
    const QStringList addresses = !r ? QStringList() : !r->addresses.isEmpty() ? r->addresses : r->systemResolver;
    if (!addresses.isEmpty()) {
        setStep(Name, MeasurementState::Ok, QStringLiteral("Found at %1").arg(addresses.first()),
                QStringLiteral("This is the address of the server. Open the website by its name:\none server often holds many websites, "
                               "and its bare address can show an error page."));
        setStep(Ping, MeasurementState::Pending, QStringLiteral("Sending 3 pings…"));
        setStep(Web, MeasurementState::Pending, QStringLiteral("Opening the page…"));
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
        setStep(Ping, MeasurementState::Unavailable, QStringLiteral("No answer. Many servers ignore pings")); // no error by itself
    else
        setStep(Ping, MeasurementState::Ok,
                (r->avgMs ? QStringLiteral("Answers in %1").arg(ms(*r->avgMs)) : QStringLiteral("Answers"))
                    + (r->received < r->transmitted ? QStringLiteral(", %1 of %2 times").arg(r->received).arg(r->transmitted) : QString()));
    finishIfDone();
}

void WebsiteCheck::applyWeb(const ScriptResult &web)
{
    const auto r = web.ok() ? WebResult::fromEnvelope(web.envelope, nullptr) : std::nullopt;
    m_status = r ? r->status : 0;
    const QString time = r && r->timeMs ? *r->timeMs < 1000 ? ms(*r->timeMs) : QStringLiteral("%1 s").arg(*r->timeMs / 1000, 0, 'f', 1) : QString();
    if (!r) {
        setStep(Web, MeasurementState::Failed, web.message.isEmpty() ? QStringLiteral("The result could not be read") : web.message);
    } else if (r->status == 0) {
        setStep(Web, MeasurementState::Failed, QStringLiteral("No page: %1").arg(r->reason));
    } else if (r->status >= 400) {
        const QString meaning = r->status == 404   ? QStringLiteral("page not found")
                                : r->status == 403 ? QStringLiteral("access refused")
                                : r->status >= 500 ? QStringLiteral("the server has a problem")
                                                   : QStringLiteral("the request was refused");
        setStep(Web, MeasurementState::Failed, QStringLiteral("Error %1, %2").arg(r->status).arg(meaning),
                m_isAddress ? QStringLiteral("The server was asked by its address. Websites are chosen by name, so try the name instead.") : QString());
    } else {
        setStep(Web, MeasurementState::Ok, r->title.isEmpty() ? QStringLiteral("Opens in %1").arg(time)
                                                              : QStringLiteral("Opens in %1: “%2”").arg(time, r->title.size() > 60 ? r->title.left(59) + QStringLiteral("…") : r->title),
                r->url);
    }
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
    else if (m_status >= 400)
        setVerdict(QStringLiteral("%1 answers with an error page").arg(m_host), false);
    else if (m_states[Web] == MeasurementState::Ok)
        setVerdict(QStringLiteral("%1 is up").arg(m_host), false);
    else if (m_states[Ping] == MeasurementState::Ok)
        setVerdict(QStringLiteral("%1 is on, but has no website that answers").arg(m_host), false);
    else
        setVerdict(QStringLiteral("%1 did not answer").arg(m_host), true);
}

void WebsiteCheck::setStep(Step step, MeasurementState state, const QString &text, const QString &toolTip)
{
    m_states[step] = state;
    m_texts[step]->setText(text);
    m_texts[step]->setToolTip(toolTip.isEmpty() ? text : toolTip);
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
