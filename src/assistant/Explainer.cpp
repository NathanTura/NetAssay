#include "assistant/Explainer.h"

#include <QMap>
#include <QRegularExpression>

#include <initializer_list>

namespace {

using State = MeasurementState;
using Origin = PageContext::Origin;

// ---- Words -------------------------------------------------------------------------------------

QString count(int n, const QString &one, const QString &many)
{
    return n == 1 ? QStringLiteral("1 %1").arg(one) : QStringLiteral("%1 %2").arg(n).arg(many);
}

QString when(const ContextFact &f, const PageContext &c)
{
    return f.value.collectedAt.isValid() ? timeAgo(f.value.collectedAt, c.takenAt) : QString();
}

// "That was 12 minutes ago, so it may have changed." Only for stale values.
QString ageWarning(const ContextFact *f, const PageContext &c)
{
    if (!f || f->value.state != State::Stale)
        return {};
    return QStringLiteral("This was measured %1, so it may no longer be true. Measure again to be sure.").arg(when(*f, c));
}

QString join(const QStringList &paragraphs)
{
    QStringList p = paragraphs;
    p.removeAll(QString());
    return p.join(QStringLiteral("\n\n"));
}

QString bullets(const QStringList &lines)
{
    QStringList l;
    for (const QString &line : lines)
        l << QStringLiteral("• ") + line;
    return l.join(QLatin1Char('\n'));
}

int whole(const PageContext &c, const char *id)
{
    const ContextFact *f = c.fact(QString::fromLatin1(id));
    return f && f->known() ? f->value.value.toInt() : 0;
}

const ContextFact *get(const PageContext &c, const char *id)
{
    return c.fact(QString::fromLatin1(id));
}

const ContextFact *chosen(const PageContext &c, const char *id)
{
    const ContextFact *f = c.selected(QString::fromLatin1(id));
    return f && f->known() ? f : nullptr;
}

QString chosenText(const PageContext &c, const char *id)
{
    const ContextFact *f = chosen(c, id);
    return f ? f->text() : QString();
}

// Rules of thumb, always worded as such.
QString latencyFeel(double ms)
{
    if (ms < 50)
        return QStringLiteral("As a rule of thumb, that is too short to notice.");
    if (ms < 150)
        return QStringLiteral("As a rule of thumb, that is fine for websites and video, and can be felt in fast games.");
    return QStringLiteral("As a rule of thumb, delays above about 150 ms can be felt in calls and games. A far away server is enough to cause this; "
                          "it does not have to be a fault.");
}

QString nothingMeasured(const PageContext &c, const QString &how)
{
    if (c.busy)
        return QStringLiteral("A measurement is running right now, so there is no result to explain yet. Ask again when it is done.");
    if (!c.errors.isEmpty())
        return join({QStringLiteral("There is no result to explain, because reading the values did not work."), Explainer::explainError(c.errors.first())});
    return how;
}

QString technicalOf(const QList<ContextFact> &facts, const PageContext &c)
{
    QStringList lines;
    QString lastCommand;
    for (const ContextFact &f : facts) {
        QString line = QStringLiteral("%1: %2").arg(f.label, f.text());
        if (f.value.state != State::Ok && f.value.state != State::NotTested && f.value.state != State::Pending && f.known())
            line += QStringLiteral(" [%1]").arg(MeasurementText::stateLabel(f.value.state).toLower());
        if (!f.known() && !f.value.error.isEmpty())
            line += QStringLiteral(" (%1)").arg(f.value.error);
        lines << line;
        if (!f.value.source.isEmpty() && f.value.source != lastCommand && c.origin == Origin::Ubuntu) {
            lastCommand = f.value.source;
            lines << QStringLiteral("    from: %1%2").arg(lastCommand, f.value.collectedAt.isValid() ? QStringLiteral(", ") + f.value.collectedAt.toLocalTime().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss")) : QString());
        }
    }
    if (!c.limits.isEmpty())
        lines << QString() << QStringLiteral("What this page cannot see:") << c.limits;
    return lines.join(QLatin1Char('\n'));
}

QList<ContextFact> factsOf(const PageContext &c, std::initializer_list<const char *> ids)
{
    QList<ContextFact> list;
    for (const char *id : ids) {
        if (const ContextFact *f = get(c, id))
            list << *f;
    }
    return list;
}

// ---- Dashboard ------------------------------------------------------------------------------------

QString reachSentence(const PageContext &c)
{
    const ContextFact *reach = get(c, "reach");
    const QString target = c.text(QStringLiteral("target"));
    if (!reach || reach->value.state == State::NotTested)
        return QStringLiteral("The connection has not been tested yet.");
    if (reach->value.state == State::Pending)
        return QStringLiteral("The connection is being tested right now.");
    if (!reach->known())
        return QStringLiteral("The last test of the connection could not run, so it is unknown whether the internet works.");
    if (reach->value.state == State::Stale) // it says something about then, not about now
        return reach->text().startsWith(QLatin1String("Yes")) ? QStringLiteral("The internet connection worked when it was last tested, %1. The test address was %2.").arg(when(*reach, c), target)
                                                              : QStringLiteral("When it was last tested, %1, the test address %2 did not answer.").arg(when(*reach, c), target);
    if (reach->text().startsWith(QLatin1String("Yes")))
        return (c.knows(QStringLiteral("loss")) && get(c, "loss")->number() > 0 ? QStringLiteral("Your internet connection works, but not every answer arrives. ") : QStringLiteral("Your internet connection works. "))
               + QStringLiteral("The test address %1 answered %2.").arg(target, when(*reach, c));
    return QStringLiteral("The test address %1 did not answer %2. That can mean that the internet is not reachable, but also only that this one address is silent.").arg(target, when(*reach, c));
}

QString qualitySentence(const PageContext &c)
{
    const ContextFact *latency = get(c, "latency"), *loss = get(c, "loss");
    if (!latency || !latency->known())
        return {};
    QString s = QStringLiteral("An answer took %1 on average. %2").arg(latency->text(), latencyFeel(latency->number()));
    if (loss && loss->known())
        s += loss->number() > 0 ? QStringLiteral(" %1 of the test packets got no answer. If that keeps happening, pages load slowly and calls stutter.").arg(loss->text()) : QStringLiteral(" No test packet was lost.");
    return s;
}

QString speedSentence(const PageContext &c)
{
    const ContextFact *down = get(c, "download"), *up = get(c, "upload");
    if (!down || down->value.state == State::NotTested)
        return QStringLiteral("The speed has not been tested.");
    if (!down->known())
        return QStringLiteral("The last speed test gave no download figure.");
    return QStringLiteral("The last speed test was %1: %2 down%3.").arg(when(*down, c), down->text(), up && up->known() ? QStringLiteral(" and %1 up").arg(up->text()) : QString());
}

QString dashboardPage(const PageContext &c)
{
    const ContextFact *gateway = get(c, "gateway");
    return join({QStringLiteral("This page answers one question: does the connection work?"), reachSentence(c), qualitySentence(c), ageWarning(get(c, "reach"), c),
                 gateway && gateway->known() ? QStringLiteral("The picture shows the way your data takes: from this PC to the gateway (%1), and from there to the internet.").arg(gateway->text())
                                             : QStringLiteral("The picture shows the way your data takes: from this PC to the gateway, and from there to the internet."),
                 speedSentence(c)});
}

QString summary(const PageContext &d)
{
    const ContextFact *address = get(d, "address"), *dns = get(d, "dns"), *listening = get(d, "listening");
    QStringList unknown;
    for (const char *id : {"address", "gateway", "dns", "reach", "download", "listening"}) {
        const ContextFact *f = get(d, id);
        if (f && f->value.state == State::NotTested)
            unknown << f->label;
    }
    QStringList setup;
    if (address && address->known())
        setup << QStringLiteral("Ubuntu has the address %1").arg(address->text());
    if (dns && dns->known())
        setup << QStringLiteral("names are looked up at %1").arg(dns->text());
    QString setupText = setup.join(QStringLiteral(" and "));
    if (!setupText.isEmpty())
        setupText = setupText.at(0).toUpper() + setupText.mid(1) + QLatin1Char('.');
    if (listening && listening->known())
        setupText += QStringLiteral("%1%2 in Ubuntu %3 for connections.").arg(setupText.isEmpty() ? QString() : QStringLiteral(" "), count(listening->value.value.toInt(), QStringLiteral("program port"), QStringLiteral("program ports")), listening->value.value.toInt() == 1 ? QStringLiteral("waits") : QStringLiteral("wait"));
    return join({reachSentence(d), qualitySentence(d), ageWarning(get(d, "reach"), d), setupText, unknown.contains(QStringLiteral("Download throughput")) ? QString() : speedSentence(d),
                 unknown.isEmpty() ? QString() : QStringLiteral("Not tested yet: %1.").arg(unknown.join(QStringLiteral(", ")))});
}

QString dashboardProblems(const PageContext &c)
{
    QStringList found, unknown;
    for (const char *id : {"address", "gateway", "dns", "reach", "latency", "loss"}) {
        const ContextFact *f = get(c, id);
        if (!f || f->value.state == State::NotTested || f->value.state == State::Pending) {
            if (f)
                unknown << f->label;
        } else if (f->value.state == State::Failed) {
            found << QStringLiteral("%1 could not be measured: %2").arg(f->label, f->value.error);
        }
    }
    const ContextFact *gateway = get(c, "gateway"), *dns = get(c, "dns"), *reach = get(c, "reach"), *loss = get(c, "loss"), *latency = get(c, "latency");
    if (gateway && gateway->value.state == State::Unavailable)
        found << QStringLiteral("There is no default gateway. Without one, nothing outside the own network can be reached.");
    if (dns && dns->value.state == State::Unavailable)
        found << QStringLiteral("No DNS server is set. Addresses still work, but names such as example.com do not.");
    if (reach && reach->known() && !reach->text().startsWith(QLatin1String("Yes")))
        found << QStringLiteral("%1 did not answer. Possible reasons: no internet, a firewall or VPN that blocks ping, or only this address is silent.").arg(c.text(QStringLiteral("target")));
    else if (loss && loss->known() && loss->number() > 0)
        found << QStringLiteral("%1 of the test packets got no answer. One lost packet can be chance; if it happens again, weak Wi-Fi or a busy line are common reasons.").arg(loss->text());
    if (latency && latency->known() && latency->number() >= 150)
        found << QStringLiteral("Answers take %1, which can be felt in calls and games. Possible reasons: a far away server, weak Wi-Fi, a VPN or a busy line.").arg(latency->text());

    const QString rest = unknown.isEmpty() ? QString() : QStringLiteral("Not known yet: %1.").arg(unknown.join(QStringLiteral(", ")));
    if (found.isEmpty() && unknown.size() >= 6)
        return nothingMeasured(c, QStringLiteral("Nothing has been measured yet, so I cannot say whether there is a problem. Press Refresh first."));
    if (found.isEmpty())
        return join({QStringLiteral("I see no problem in what was measured: the address, gateway and DNS server are set where they are known, and the test shows nothing unusual."),
                     reachSentence(c), ageWarning(reach, c), rest,
                     QStringLiteral("This covers only the connection of Ubuntu. A single website or Windows program can still have its own problem.")});
    return join({found.size() == 1 ? QStringLiteral("One thing stands out:") : QStringLiteral("%1 things stand out:").arg(found.size()), bullets(found),
                 QStringLiteral("The reasons are possibilities, not findings. “What should I test next?” helps to tell them apart."), ageWarning(reach, c), rest});
}

// ---- What to test next -------------------------------------------------------------------------------

QString nextFromDiagnostics(const PageContext &c, const PageContext &dashboard)
{
    const QString tool = c.text(QStringLiteral("tool")), result = c.text(QStringLiteral("result")), target = c.text(QStringLiteral("target"));
    if (!c.knows(QStringLiteral("result")))
        return {};
    const QString gateway = dashboard.knows(QStringLiteral("gateway")) ? dashboard.text(QStringLiteral("gateway")) : QString();
    if (tool == QLatin1String("ping")) {
        if (result == QLatin1String("yes")) {
            const ContextFact *loss = get(c, "loss");
            if (loss && loss->number() > 0)
                return QStringLiteral("Ping %1 again with 20 packets. With more packets you can tell whether the loss was chance or happens all the time.").arg(target);
            return QStringLiteral("%1 answers, so the way there works. If a website or service on it still does not open, use Port check with port 443 (websites): "
                                  "it shows whether the service itself accepts connections.").arg(target);
        }
        if (target == gateway)
            return QStringLiteral("The gateway does not answer. Some gateways ignore ping, so also ping 1.1.1.1. If that answers, the gateway works and is only silent.");
        if (target != QLatin1String("1.1.1.1"))
            return QStringLiteral("Ping 1.1.1.1 next. If that answers, your connection works and only %1 is silent or ignores ping. If it does not, the problem is on the way to the internet.").arg(target);
        return gateway.isEmpty() ? QStringLiteral("Open the Network page and look whether there is a default gateway. Without one, nothing outside can be reached.")
                                 : QStringLiteral("Ping the gateway %1 next. If it answers, the connection up to Windows works and the problem lies further out.").arg(gateway);
    }
    if (tool == QLatin1String("trace"))
        return result == QLatin1String("yes") ? QStringLiteral("The path reaches %1. If a service there does not work, use Port check to see whether it accepts connections.").arg(target)
                                              : QStringLiteral("Ping %1 next. Many routers do not answer a trace although they pass the traffic on; a ping shows whether the target itself answers.").arg(target);
    if (tool == QLatin1String("dns")) {
        if (result == QLatin1String("yes"))
            return QStringLiteral("The look-up worked. Next use Port check on %1 with port 443 to see whether a website answers there.").arg(target);
        if (c.text(QStringLiteral("direction")) == QLatin1String("address to name") && result != QLatin1String("no answer"))
            return QStringLiteral("An address without a name is normal. If you want to know whether %1 is there, ping it.").arg(target);
        return QStringLiteral("Look up example.com next. If that works, your DNS works and “%1” is misspelled or does not exist. If it fails too, the DNS server is the problem.").arg(target);
    }
    if (result == QLatin1String("open"))
        return QStringLiteral("The port accepts connections, so network and firewall are fine here. If the service still misbehaves, the reason is in the service itself, not in the way to it.");
    if (result == QLatin1String("closed"))
        return QStringLiteral("The host is there but nothing listens at this port. Check the port number, or whether the program on that host is running.");
    return QStringLiteral("Ping %1 next. If it answers, the host is on and a firewall probably drops this port. If it does not, the host may be off or unreachable.").arg(target);
}

QString next(const PageContext &c, const PageContext &dashboard)
{
    if (c.page == QLatin1String("diagnostics")) {
        if (const QString s = nextFromDiagnostics(c, dashboard); !s.isEmpty())
            return s;
        if (c.knows(QStringLiteral("result")) == false && !c.errors.isEmpty())
            return join({QStringLiteral("The last test gave no result, so fix that first."), Explainer::explainError(c.errors.first())});
    }
    const PageContext &d = dashboard;
    const ContextFact *reach = get(d, "reach"), *gateway = get(d, "gateway"), *dns = get(d, "dns"), *loss = get(d, "loss"), *latency = get(d, "latency"), *down = get(d, "download");
    const QString target = d.text(QStringLiteral("target"));
    if (reach && reach->value.state == State::Pending)
        return QStringLiteral("A test is running right now. Ask again when it is done.");
    if (!reach || reach->value.state == State::NotTested)
        return QStringLiteral("Start with the Dashboard and press Refresh. It tests whether the internet answers at all, and everything else builds on that.");
    if (!reach->known())
        return join({QStringLiteral("The basic test could not run, so fix that first."), Explainer::explainError(reach->value.error)});
    if (!reach->text().startsWith(QLatin1String("Yes"))) {
        if (gateway && gateway->known())
            return QStringLiteral("%1 did not answer. Open Diagnostics and ping the gateway %2. If it answers, the connection up to Windows works and the problem lies further out. "
                                  "Some gateways ignore ping, so silence alone proves nothing.").arg(target, gateway->text());
        return QStringLiteral("%1 did not answer and no gateway is known. Open the Network page and press Refresh to see how Ubuntu is connected.").arg(target);
    }
    if (reach->value.state == State::Stale)
        return QStringLiteral("The last test was %1. Press Refresh on the Dashboard first, so that the next step builds on current values.").arg(when(*reach, d));
    if (dns && dns->value.state == State::Unavailable)
        return QStringLiteral("The internet answers, but no DNS server is set. Open Diagnostics and look up example.com to see whether names work.");
    if (loss && loss->known() && loss->number() > 0)
        return QStringLiteral("Some packets were lost. Open Diagnostics and ping %1 with 20 packets, to see whether that was chance or happens all the time.").arg(target);
    if (latency && latency->known() && latency->number() >= 150)
        return QStringLiteral("Answers are slow. Open Diagnostics and run a traceroute to %1. It shows how far the target is, step by step.").arg(target);
    QString speed;
    if (!down || down->value.state == State::NotTested)
        speed = QStringLiteral("The speed has not been tested yet. A speed test would show it, but it uses internet data.");
    else if (down->value.state == State::Stale)
        speed = QStringLiteral("The speed was last tested %1. Test it again if things feel slow now; the test uses internet data.").arg(when(*down, d));
    return join({QStringLiteral("The connection works and shows nothing unusual, so no test is needed."),
                 QStringLiteral("If one website does not open, enter it under “Check a website” on the Dashboard. That tests its name, the server and the page in one go."), speed});
}

// ---- Network ---------------------------------------------------------------------------------------------

bool isNat(const PageContext &c)
{
    return c.text(QStringLiteral("mode")).compare(QLatin1String("nat"), Qt::CaseInsensitive) == 0;
}

QString networkPage(const PageContext &c)
{
    if (!c.knows(QStringLiteral("interfaces")))
        return nothingMeasured(c, QStringLiteral("This page shows how Ubuntu is connected, but nothing has been read yet. Press Refresh."));
    const ContextFact *address = get(c, "address"), *subnet = get(c, "subnet"), *hosts = get(c, "hosts"), *gateway = get(c, "gateway"), *dns = get(c, "dns");
    QString own;
    const QString out = c.text(QStringLiteral("gatewaydev"));
    if (!out.isEmpty() && out != QLatin1String("eth0")) {
        own = QStringLiteral("Ubuntu is connected through the interface %1. An interface is a network connection; click it in the list to see its address.").arg(out);
    } else if (address->known()) {
        own = QStringLiteral("Ubuntu's address is %1, on the interface eth0. An interface is a network connection; eth0 is the one that leads out.").arg(address->text());
        if (subnet && subnet->known() && hosts && hosts->known())
            own += QStringLiteral(" The part after the slash says how big its network is: %1 has room for %2 addresses.").arg(subnet->text(), hosts->text());
    } else {
        own = QStringLiteral("Ubuntu has no usable address on eth0 (%1).").arg(address->value.error) + (gateway->known() ? QString() : QStringLiteral(" Without an address it cannot reach other computers."));
    }
    return join({QStringLiteral("This page shows how Ubuntu is connected to the network."), own,
                 gateway->known() ? QStringLiteral("Everything that leaves this network goes through the gateway %1.").arg(gateway->text())
                                  : QStringLiteral("There is no default gateway, so nothing outside this network can be reached over IPv4."),
                 dns->known() ? QStringLiteral("Names such as example.com are turned into addresses by %1.").arg(dns->text())
                              : QStringLiteral("No DNS server is known (%1), so names may not work.").arg(dns->value.error),
                 isNat(c) ? QStringLiteral("These are addresses inside this PC. WSL has its own small network, and your Wi-Fi address is a different one.") : QString(),
                 ageWarning(gateway, c)});
}

QString gatewayTopic(const PageContext &c)
{
    const ContextFact *gateway = get(c, "gateway");
    const QString what = QStringLiteral("A gateway is the way out: the next station for everything that goes to another network, like a front door.");
    if (!gateway || gateway->value.state == State::NotTested)
        return join({what, QStringLiteral("Yours is not known yet. Press Refresh on this page to read it.")});
    if (!gateway->known())
        return join({what, QStringLiteral("Ubuntu has none right now (%1). It can then reach only its own network.").arg(gateway->value.error)});
    const QString dev = c.text(QStringLiteral("gatewaydev"));
    return join({what, QStringLiteral("Ubuntu's gateway is %1%2.").arg(gateway->text(), dev.isEmpty() ? QString() : QStringLiteral(", reached through %1").arg(dev)),
                 isNat(c) ? QStringLiteral("This is not your home router. WSL runs in NAT mode, so the first station is a virtual switch inside Windows. Windows then passes the data on to your router.")
                          : QStringLiteral("Depending on how WSL is set up, this can be a virtual switch inside Windows or your router."),
                 ageWarning(gateway, c)});
}

QString interfaceText(const PageContext &c)
{
    const QString name = c.selectionName, ip = chosenText(c, "ipv4"), state = chosenText(c, "state");
    if (chosenText(c, "loopback") == QLatin1String("yes"))
        return QStringLiteral("%1 is the loopback interface: Ubuntu talking to itself. Programs on the same system use it to reach each other, and nothing on it ever leaves the computer.%2")
            .arg(name, ip.isEmpty() ? QString() : QStringLiteral(" Its address is %1.").arg(ip));
    QStringList p;
    p << (name == QLatin1String("eth0") ? QStringLiteral("eth0 is Ubuntu's main network connection. It is a virtual network card that WSL makes, not the Wi-Fi or cable socket of this PC.")
                                        : QStringLiteral("%1 is a network connection of Ubuntu.").arg(name));
    p << (state == QLatin1String("UP") ? QStringLiteral("It is switched on and connected.")
          : state == QLatin1String("DOWN") ? QStringLiteral("It is down, so no data passes through it. For an interface nobody uses that is normal.")
                                           : QStringLiteral("Linux reports its state as %1.").arg(state));
    p << (ip.isEmpty() ? QStringLiteral("It has no IPv4 address.") : QStringLiteral("Its address is %1.").arg(ip));
    if (chosen(c, "received") && chosen(c, "sent"))
        p << QStringLiteral("Since it started it has received %1 and sent %2.").arg(chosenText(c, "received"), chosenText(c, "sent"));
    const ContextFact *errors = chosen(c, "errors"), *dropped = chosen(c, "dropped");
    if (errors && dropped) {
        p << (errors->number() + dropped->number() > 0
                  ? QStringLiteral("Linux counted %1 and %2. A few over a long time are normal; a number that keeps growing is worth a look.")
                        .arg(count(int(errors->number()), QStringLiteral("error"), QStringLiteral("errors")), count(int(dropped->number()), QStringLiteral("dropped packet"), QStringLiteral("dropped packets")))
                  : QStringLiteral("No errors and no dropped packets were counted."));
    }
    return join(p);
}

// ---- Connections --------------------------------------------------------------------------------------------

const QString kListening = QStringLiteral("A listening port is a program waiting for others to connect, like a shop with its door open. That is normal and no sign of a problem by itself.");

QString connectionsPage(const PageContext &c)
{
    if (!c.knows(QStringLiteral("total")))
        return nothingMeasured(c, QStringLiteral("This page lists the network connections of Ubuntu's programs, but nothing has been read yet. Press Refresh."));
    const int tcp = whole(c, "listentcp"), established = whole(c, "established"), hidden = whole(c, "hidden");
    return join({QStringLiteral("This page lists the network connections of the programs in Ubuntu. There are %1 entries.").arg(whole(c, "total")),
                 established ? QStringLiteral("%1 in use right now.").arg(count(established, QStringLiteral("connection is"), QStringLiteral("connections are")))
                             : QStringLiteral("No connection is in use right now. For an idle Ubuntu that is normal."),
                 tcp ? QStringLiteral("%1 for others to connect: %2 only for Ubuntu itself, %3 on other addresses.")
                           .arg(count(tcp, QStringLiteral("TCP port waits"), QStringLiteral("TCP ports wait")))
                           .arg(whole(c, "listenlocal")).arg(whole(c, "listenopen"))
                     : QStringLiteral("No TCP port waits for connections."),
                 hidden ? QStringLiteral("For %1 the program is hidden. They belong to the system or another user, and Linux shows their program only to the administrator.").arg(count(hidden, QStringLiteral("entry"), QStringLiteral("entries"))) : QString(),
                 QStringLiteral("Windows programs, such as your browser, are not in this list."), ageWarning(get(c, "total"), c)});
}

QString listeningTopic(const PageContext &c)
{
    if (!c.knows(QStringLiteral("listentcp")))
        return join({kListening, nothingMeasured(c, QStringLiteral("Which ones are open in Ubuntu is not known yet. Press Refresh on this page."))});
    const int tcp = whole(c, "listentcp"), open = whole(c, "listenopen");
    QString own = tcp == 0 ? QStringLiteral("In Ubuntu no TCP port was listening.")
                           : QStringLiteral("In Ubuntu %1 listening.").arg(count(tcp, QStringLiteral("TCP port was"), QStringLiteral("TCP ports were")));
    if (tcp > 0)
        own += open == 0 ? QStringLiteral(" All of them accept only Ubuntu itself, so no other device can use them.")
                         : QStringLiteral(" %1 not limited to Ubuntu itself. Whether another device can really get there also depends on Windows and its firewall; this page cannot tell.").arg(count(open, QStringLiteral("is"), QStringLiteral("are")));
    return join({kListening, QStringLiteral("The port number tells programs on one computer apart, like a flat number in a house."), own, QStringLiteral("Click a row and ask again to learn what it is."), ageWarning(get(c, "listentcp"), c)});
}

QString tcpState(const QString &state)
{
    static const QList<std::pair<QString, QString>> states{
        {QStringLiteral("ESTAB"), QStringLiteral("Both sides are connected and can exchange data.")},
        {QStringLiteral("TIME-WAIT"), QStringLiteral("The connection is already closed. Linux remembers it for about a minute in case a late packet arrives; that is normal.")},
        {QStringLiteral("CLOSE-WAIT"), QStringLiteral("The other side has hung up and the program here has not closed its end yet. If many stay like this for long, that program may have a fault.")},
        {QStringLiteral("SYN-SENT"), QStringLiteral("Ubuntu is trying to connect and has no answer yet.")},
        {QStringLiteral("SYN-RECV"), QStringLiteral("Someone is just connecting.")},
        {QStringLiteral("FIN-WAIT-1"), QStringLiteral("The connection is being closed.")},
        {QStringLiteral("FIN-WAIT-2"), QStringLiteral("The connection is being closed; the other side still has to finish.")},
        {QStringLiteral("LAST-ACK"), QStringLiteral("The connection is being closed.")},
        {QStringLiteral("UNCONN"), QStringLiteral("It is open and can receive, but is not tied to one partner. For UDP that is the normal state.")}};
    for (const auto &[name, text] : states) {
        if (name == state)
            return text;
    }
    return {};
}

QString socketText(const PageContext &c)
{
    const QString protocol = chosenText(c, "protocol"), state = chosenText(c, "state"), reach = chosenText(c, "reach"), local = chosenText(c, "local");
    const ContextFact *port = chosen(c, "port"), *peerPort = chosen(c, "peerport"), *program = c.selected(QStringLiteral("program"));
    const bool listening = chosenText(c, "listening") == QLatin1String("yes");
    QStringList p;
    if (listening && port) {
        p << QStringLiteral("A program in Ubuntu waits at port %1 (%2) for others.").arg(port->text(), protocol);
        p << (reach == QLatin1String("Ubuntu itself") ? QStringLiteral("It uses the address %1, so only programs inside Ubuntu can reach it.").arg(local)
              : reach == QLatin1String("every interface") ? QStringLiteral("It accepts connections on every interface of Ubuntu. Whether other devices can reach it also depends on Windows and its firewall.")
                                                         : QStringLiteral("It accepts connections only at the address %1.").arg(local));
    } else if (chosen(c, "peer") && peerPort) {
        p << QStringLiteral("This is a %1 connection between Ubuntu and %2, port %3.").arg(protocol, chosenText(c, "peer"), peerPort->text());
        const QString use = Explainer::portUse(int(peerPort->number()), protocol);
        if (!use.isEmpty())
            p << QStringLiteral("Port %1 is usually %2.").arg(peerPort->text(), use);
    } else {
        p << QStringLiteral("This is an open %1 socket of Ubuntu at %2%3.").arg(protocol, local, port ? QStringLiteral(", port %1").arg(port->text()) : QString());
    }
    if (listening && port) {
        const QString use = Explainer::portUse(int(port->number()), protocol);
        p << (use.isEmpty() ? QStringLiteral("Port %1 has no common meaning that I know.").arg(port->text())
                            : QStringLiteral("Port %1 is usually %2. That is a convention: any program can use any free port.").arg(port->text(), use));
    } else {
        p << tcpState(state);
    }
    if (program)
        p << (program->known() ? QStringLiteral("The program is %1.").arg(program->text()) : program->value.error);
    p << QStringLiteral("Nothing in this entry is a sign of danger by itself.");
    return join(p);
}

// ---- Host monitor ----------------------------------------------------------------------------------------------

QString monitorPage(const PageContext &c)
{
    const ContextTable *t = c.table(QStringLiteral("hosts"));
    const QString what = QStringLiteral("This page pings each address in the list again and again and notes whether it answers.");
    if (!t || t->rows.isEmpty())
        return join({what, QStringLiteral("The list is empty. Add an address, such as 1.1.1.1, and press Start.")});
    QStringList online, offline, unresolved, pending;
    for (const QStringList &row : t->rows) {
        const QString line = row.at(2) == QLatin1String("0") ? row.at(0) : QStringLiteral("%1 (%2 of %3 checks answered)").arg(row.at(0), row.at(3), row.at(2));
        (row.at(1) == QLatin1String("Online") ? online : row.at(1) == QLatin1String("Offline") ? offline : row.at(1) == QLatin1String("Unresolved") ? unresolved : pending) << line;
    }
    QStringList lines;
    if (!online.isEmpty())
        lines << QStringLiteral("Answering: %1").arg(online.join(QStringLiteral(", ")));
    if (!offline.isEmpty())
        lines << QStringLiteral("Not answering: %1").arg(offline.join(QStringLiteral(", ")));
    if (!unresolved.isEmpty())
        lines << QStringLiteral("Name not found: %1").arg(unresolved.join(QStringLiteral(", ")));
    if (!pending.isEmpty())
        lines << QStringLiteral("Not checked yet: %1").arg(pending.join(QStringLiteral(", ")));
    return join({what, bullets(lines),
                 offline.isEmpty() ? QString() : QStringLiteral("“Not answering” does not prove that something is broken: many servers ignore ping on purpose. Check such a host with Port check under Diagnostics."),
                 c.text(QStringLiteral("running")) == QLatin1String("running") ? QString() : QStringLiteral("The monitor is stopped, so these are the last results, not the current state.")});
}

QString hostText(const PageContext &c)
{
    if (!chosen(c, "checks"))
        return QStringLiteral("%1 has not been checked in this session. Press Start to begin.").arg(c.selectionName);
    const QString status = chosenText(c, "status");
    QStringList p;
    p << QStringLiteral("%1 answered %2 of %3 checks (%4).").arg(c.selectionName, chosenText(c, "answered"), chosenText(c, "checks"), chosenText(c, "availability"));
    if (status == QLatin1String("Online")) {
        p << QStringLiteral("It answered the latest check.");
        if (const ContextFact *average = chosen(c, "average"))
            p << QStringLiteral("Answers took %1 on average, the slowest %2. %3").arg(average->text(), chosenText(c, "slowest"), latencyFeel(average->number()));
    } else if (status == QLatin1String("Unresolved")) {
        p << QStringLiteral("Its name could not be turned into an address. Check the spelling; if it is right, the DNS server may be the problem.");
    } else {
        p << QStringLiteral("The last check got no answer. The host may be off, the way to it may be interrupted, or it ignores ping. Port check under Diagnostics can tell more.");
    }
    return join(p);
}

// ---- Diagnostics --------------------------------------------------------------------------------------------------

QString diagnosticsPage(const PageContext &c)
{
    const QString tool = c.text(QStringLiteral("tool")), result = c.text(QStringLiteral("result")), target = c.text(QStringLiteral("target"));
    const QString what = tool == QLatin1String("ping") ? QStringLiteral("Ping sends small packets to an address and waits for the echo. It shows whether the address answers and how long that takes.")
                         : tool == QLatin1String("trace") ? QStringLiteral("Traceroute shows the stations your data passes on its way to an address.")
                         : tool == QLatin1String("dns") ? QStringLiteral("A DNS lookup asks for the address behind a name, like a phone book.")
                                                        : QStringLiteral("A port check knocks at one port of a host to see whether a program answers there.");
    if (!c.knows(QStringLiteral("result"))) {
        if (c.busy || c.errors.isEmpty())
            return join({what, nothingMeasured(c, QStringLiteral("This test has not been run yet. Enter an address and press Run, then ask again."))});
        const QString known = Explainer::explainError(c.errors.first());
        return join({what, QStringLiteral("The last run gave no result."), known.isEmpty() ? QStringLiteral("The message was: %1").arg(c.errors.first()) : known});
    }
    QStringList p;
    const ContextFact *latency = get(c, "latency");
    if (tool == QLatin1String("ping")) {
        const ContextFact *loss = get(c, "loss");
        if (result == QLatin1String("yes")) {
            p << QStringLiteral("%1 answers. %2 of %3 packets came back%4.").arg(target, c.text(QStringLiteral("received")), c.text(QStringLiteral("sent")),
                                                                                latency->known() ? QStringLiteral(", after %1 on average").arg(latency->text()) : QString());
            if (latency->known())
                p << latencyFeel(latency->number());
            if (loss && loss->number() > 0)
                p << QStringLiteral("%1 of the packets got no answer. With so few packets that can be chance; repeat it with 20 to be sure.").arg(loss->text());
        } else {
            p << QStringLiteral("%1 did not answer any of the %2 packets.").arg(target, c.text(QStringLiteral("sent")));
            p << (c.errors.isEmpty() ? QStringLiteral("That has several possible reasons: the host is off, the way to it is interrupted, or it ignores ping, as many servers do. This test alone cannot tell which.")
                                     : join({QStringLiteral("On the way, a device reported: %1").arg(c.errors.first()), Explainer::explainError(c.errors.first())}));
        }
    } else if (tool == QLatin1String("trace")) {
        const int hops = whole(c, "hops"), silent = whole(c, "silent");
        p << (result == QLatin1String("yes") ? QStringLiteral("%1 was reached. It is number %2 in the list of stations.").arg(target).arg(hops)
                                             : QStringLiteral("%1 was not reached within %2.").arg(target, count(hops, QStringLiteral("station"), QStringLiteral("stations"))));
        if (silent)
            p << QStringLiteral("%1 did not answer. Many routers never do, although they pass the data on, so a gap in the list is not a fault.").arg(count(silent, QStringLiteral("station"), QStringLiteral("stations")));
        if (latency && latency->known())
            p << QStringLiteral("The last station answered after %1. The times of the stations before it can be higher, because routers answer such questions last.").arg(latency->text());
        if (result != QLatin1String("yes"))
            p << QStringLiteral("The target may be off, or a firewall on the way hides the rest. A ping shows whether the target itself answers.");
    } else if (tool == QLatin1String("dns")) {
        const bool reverse = c.text(QStringLiteral("direction")) == QLatin1String("address to name");
        if (result == QLatin1String("yes") && c.knows(QStringLiteral("answers")) && c.knows(QStringLiteral("server")))
            p << QStringLiteral("%1 belongs to %2. The answer came from the DNS server %3.").arg(target, c.text(QStringLiteral("answers")), c.text(QStringLiteral("server")))
              << (reverse ? QStringLiteral("So this address has a name, and DNS works.") : QStringLiteral("So the name is known and DNS works. It does not say whether a website answers there."));
        else if (result == QLatin1String("yes"))
            p << QStringLiteral("Ubuntu itself knows %1, for example from its own list of names. The DNS server gave no answer of its own.").arg(target);
        else if (result == QLatin1String("no answer"))
            p << QStringLiteral("The DNS server gave no usable answer, so it is unknown whether “%1” exists.").arg(target)
              << (c.errors.isEmpty() ? QString() : Explainer::explainError(c.errors.first()));
        else if (result == QLatin1String("no such name") && reverse)
            p << QStringLiteral("No name is registered for the address %1. That is very common and no error: an address works without a name.").arg(target);
        else if (result == QLatin1String("no such name"))
            p << QStringLiteral("The DNS server answered that “%1” does not exist. The server works; the name is misspelled, was never registered or has expired.").arg(target);
        else
            p << QStringLiteral("The DNS server gave no records for “%1”. The name may exist without an address, or the server could not find out.").arg(target);
    } else {
        const QString port = c.text(QStringLiteral("port")), use = Explainer::portUse(port.toInt(), QStringLiteral("TCP"));
        if (result == QLatin1String("open"))
            p << QStringLiteral("Port %1 of %2 is open: a program there accepted the connection%3.").arg(port, target, latency && latency->known() ? QStringLiteral(" after %1").arg(latency->text()) : QString());
        else if (result == QLatin1String("closed"))
            p << QStringLiteral("Port %1 of %2 is closed. The host answered, so it is on and reachable, but no program waits at this port.").arg(port, target);
        else
            p << QStringLiteral("Nothing came back from port %1 of %2. Often a firewall drops the connection without a word; the host can also be off.").arg(port, target);
        if (!use.isEmpty())
            p << QStringLiteral("Port %1 is usually %2.").arg(port, use);
    }
    p << ageWarning(get(c, "result"), c);
    return join(p);
}

// ---- Speed test ------------------------------------------------------------------------------------------------------

QString recent(const PageContext &c)
{
    const ContextFact *down = get(c, "download");
    if (!down || !c.readAt.isValid())
        return nothingMeasured(c, QStringLiteral("There is no result yet, so there is nothing to date. Start a test with the round button."));
    if (!down->known() && !c.knows(QStringLiteral("upload")))
        return QStringLiteral("There is no current result: the last test, %1, gave no figure. Run it again; it uses internet data.").arg(timeAgo(c.readAt, c.takenAt));
    return c.readAt.secsTo(c.takenAt) > 3600
               ? QStringLiteral("No. It was measured %1. The speed of a line changes during the day, so NetAssay marks a result as old after one hour. Run the test again for a current figure; it uses internet data.").arg(timeAgo(c.readAt, c.takenAt))
               : QStringLiteral("Yes. It was measured %1. NetAssay treats a speed test as current for one hour.").arg(timeAgo(c.readAt, c.takenAt));
}

QString speedPage(const PageContext &c)
{
    const ContextFact *down = get(c, "download"), *up = get(c, "upload"), *latency = get(c, "latency");
    if (down->value.state == State::NotTested)
        return nothingMeasured(c, QStringLiteral("This page measures how fast data comes in and goes out. No test has been run yet. The round button starts one; it uses internet data."));
    QStringList p;
    if (down->known()) {
        const double mbps = down->number();
        p << QStringLiteral("Download: %1. That is how fast data reached Ubuntu, about %2 megabytes per second.").arg(down->text(), QString::number(mbps / 8, 'f', mbps < 80 ? 1 : 0));
        p << (mbps >= 25 ? QStringLiteral("As a rule of thumb, one 4K video stream needs about 25 Mbps, so this is enough for at least one.")
              : mbps >= 5 ? QStringLiteral("As a rule of thumb, one HD video stream needs about 5 Mbps, so this is enough for that, but not for 4K video (about 25 Mbps).")
                          : QStringLiteral("As a rule of thumb, one HD video stream needs about 5 Mbps, so video may stop to load at this speed."));
        const ContextFact *seconds = get(c, "downloadseconds");
        if (seconds && seconds->known() && seconds->number() < 2)
            p << QStringLiteral("The transfer took only %1, so take this as a rough figure. A higher data limit gives a steadier one.").arg(seconds->text());
    } else {
        p << QStringLiteral("The download could not be measured: %1").arg(down->value.error);
    }
    p << (up->known() ? QStringLiteral("Upload: %1. This counts when you send files or your camera picture in a call. Most home connections upload slower than they download.").arg(up->text())
                      : QStringLiteral("The upload could not be measured: %1").arg(up->value.error));
    if (latency->known())
        p << QStringLiteral("Latency: %1, the time until the server reacts. %2").arg(latency->text(), latencyFeel(latency->number()));
    p << ageWarning(down, c) << QStringLiteral("The test uses one connection from Ubuntu, so other speed tests may show more.");
    return join(p);
}

// ---- Packets ------------------------------------------------------------------------------------------------------------

QString protocolUse(const QString &protocol)
{
    static const QList<std::pair<QString, QString>> known{
        {QStringLiteral("DNS"), QStringLiteral("looking up the address behind a name")}, {QStringLiteral("MDNS"), QStringLiteral("announcing names in the local network")},
        {QStringLiteral("TCP"), QStringLiteral("opening connections, confirming that data arrived, and closing them again")},
        {QStringLiteral("UDP"), QStringLiteral("quick single messages without confirmation")}, {QStringLiteral("ICMP"), QStringLiteral("ping and error messages of the network")},
        {QStringLiteral("ICMPV6"), QStringLiteral("ping, neighbour search and error messages for IPv6")}, {QStringLiteral("ARP"), QStringLiteral("finding the device behind an address in the own network")},
        {QStringLiteral("HTTP"), QStringLiteral("web pages without encryption")}, {QStringLiteral("TLS"), QStringLiteral("encrypted data, as with https websites")},
        {QStringLiteral("QUIC"), QStringLiteral("encrypted data of modern websites, over UDP")}, {QStringLiteral("NTP"), QStringLiteral("setting the clock")},
        {QStringLiteral("DHCP"), QStringLiteral("asking for an address")}, {QStringLiteral("SSH"), QStringLiteral("encrypted remote control of a computer")}};
    QString p = protocol.toUpper();
    if (p.startsWith(QLatin1String("TLS")) || p.startsWith(QLatin1String("SSL")))
        p = QStringLiteral("TLS");
    if (p.startsWith(QLatin1String("HTTP/")))
        p = QStringLiteral("HTTP");
    for (const auto &[name, use] : known) {
        if (name == p)
            return use;
    }
    return {};
}

QString packetsPage(const PageContext &c)
{
    const QString what = QStringLiteral("This page shows the single packets that Ubuntu sent and received, like opening the mailbag instead of only counting letters.");
    if (!c.knows(QStringLiteral("count")) || whole(c, "count") == 0) {
        if (c.knows(QStringLiteral("count")))
            return join({what, QStringLiteral("The list is empty because no packet matches the filter “%1”.").arg(c.text(QStringLiteral("filter")))});
        if (c.busy)
            return join({what, QStringLiteral("A capture is running, but no packet has passed yet. That is normal when Ubuntu is idle; Send test traffic makes some.")});
        return join({what, nothingMeasured(c, QStringLiteral("There is no recording yet. Press Start capture, or open a capture file."))});
    }
    QStringList lines;
    if (const ContextTable *t = c.table(QStringLiteral("protocols"))) {
        for (const QStringList &row : t->rows.mid(0, 5)) {
            const QString use = protocolUse(row.at(0));
            lines << QStringLiteral("%1, %2%3").arg(row.at(0), count(row.at(1).toInt(), QStringLiteral("packet"), QStringLiteral("packets")), use.isEmpty() ? QString() : QStringLiteral(": ") + use);
        }
        if (t->total > 5)
            lines << QStringLiteral("and %1 more kinds").arg(t->total - 5);
    }
    const int resets = whole(c, "resets");
    return join({what, QStringLiteral("The list holds %1 over %2. They are:").arg(count(whole(c, "count"), QStringLiteral("packet"), QStringLiteral("packets")), c.text(QStringLiteral("span"))), bullets(lines),
                 resets ? QStringLiteral("%1 cut off with a reset. Programs do that when they close in a hurry or when nothing listens at a port; a few are normal.").arg(count(resets, QStringLiteral("connection step was"), QStringLiteral("connection steps were"))) : QString(),
                 c.knows(QStringLiteral("filter")) ? QStringLiteral("A filter is on, so there may be more packets in the recording.") : QString(),
                 QStringLiteral("Click a packet and ask again to learn what it does.")});
}

QString flagsText(const QString &flags)
{
    const bool ack = flags.contains(QLatin1String("ACK"));
    if (flags.contains(QLatin1String("RST")))
        return QStringLiteral("It cuts the connection off at once (RST). That happens when nothing listens at a port or a program closes in a hurry.");
    if (flags.contains(QLatin1String("SYN")))
        return ack ? QStringLiteral("It is the second step of opening a connection (SYN, ACK): the other side agrees.") : QStringLiteral("It is the first step of opening a connection (SYN), like dialling a number.");
    if (flags.contains(QLatin1String("FIN")))
        return QStringLiteral("It says that this side has nothing more to send (FIN), so the connection is being closed properly.");
    if (flags.contains(QLatin1String("PSH")))
        return QStringLiteral("It carries data that the program should get at once (PSH).");
    if (ack)
        return QStringLiteral("It confirms that earlier data arrived (ACK).");
    return {};
}

QString packetText(const PageContext &c)
{
    const QString protocol = chosenText(c, "protocol"), from = chosenText(c, "from"), to = chosenText(c, "to"), name = chosenText(c, "name"), info = chosenText(c, "info");
    const ContextFact *fromPort = chosen(c, "fromport"), *toPort = chosen(c, "toport");
    QStringList p;
    const QString number = c.selectionName.at(0).toUpper() + c.selectionName.mid(1);
    if (!from.isEmpty() && !to.isEmpty())
        p << QStringLiteral("%1 went from %2 to %3 and is %4 long.").arg(number, from, to, chosenText(c, "length"));
    else
        p << QStringLiteral("%1 is %2 long.").arg(number, chosenText(c, "length"));
    const QString use = protocolUse(protocol);
    p << (use.isEmpty() ? QStringLiteral("TShark recognises it as %1.").arg(protocol) : QStringLiteral("Its protocol is %1, used for %2.").arg(protocol, use));
    const QString query = QStringLiteral("DNS query: "), reply = QStringLiteral("DNS answer: ");
    if (name.startsWith(query))
        p << QStringLiteral("It asks the DNS server about the name %1.").arg(name.mid(query.size()));
    else if (name.startsWith(reply))
        p << QStringLiteral("It is the DNS server's answer about the name %1.").arg(name.mid(reply.size()));
    else if (!name.isEmpty())
        p << QStringLiteral("It carries: %1").arg(name);
    p << flagsText(chosenText(c, "flags"));
    if (toPort && fromPort && use.isEmpty()) {
        const int lower = int(qMin(toPort->number(), fromPort->number()));
        if (const QString port = Explainer::portUse(lower, {}); !port.isEmpty())
            p << QStringLiteral("Port %1 is usually %2.").arg(lower).arg(port);
    }
    if (protocol.startsWith(QLatin1String("TLS")))
        p << (info.contains(QLatin1String("Application Data")) ? QStringLiteral("Its content is encrypted, so it cannot be read here.")
                                                              : QStringLiteral("It belongs to setting up an encrypted connection. Parts of that are still readable, such as the name of the server."));
    if (!info.isEmpty())
        p << QStringLiteral("TShark sums it up as: %1").arg(info.simplified());
    return join(p);
}

QString filterTopic(const PageContext &c)
{
    const ContextFact *applied = get(c, "filter"), *typed = get(c, "typedfilter");
    QStringList p{QStringLiteral("A display filter chooses which packets of the recording are listed. It hides the others and deletes nothing.")};
    if (applied->known()) {
        p << Explainer::explainFilter(applied->text());
        if (const ContextFact *n = get(c, "count"); n && n->known())
            p << QStringLiteral("%1 in the list now.").arg(count(n->value.value.toInt(), QStringLiteral("packet is"), QStringLiteral("packets are")));
    } else {
        p << QStringLiteral("No filter is on, so every packet is listed.");
    }
    if (typed)
        p << (typed->known() ? QStringLiteral("You typed another one that is not in use yet; press Apply. %1").arg(Explainer::explainFilter(typed->text())) : QStringLiteral("The field is empty now. Press Apply to see every packet again."));
    if (!applied->known() && !typed)
        p << QStringLiteral("Examples: dns shows name look-ups, tcp.port == 443 shows secure websites, ip.addr == 1.1.1.1 shows one address.");
    return join(p);
}

// ---- Topology ------------------------------------------------------------------------------------------------------------

QString severityLines(const ContextTable *t, const QString &severity)
{
    QStringList lines;
    if (t) {
        for (const QStringList &row : t->rows) {
            if (row.at(0) == severity)
                lines << row.at(1);
        }
    }
    return lines.isEmpty() ? QString() : bullets(lines);
}

const QString kSimulated = QStringLiteral("All of this is simulated. It says nothing about your real network.");

QString topologyProblems(const PageContext &c)
{
    if (whole(c, "devices") == 0)
        return join({QStringLiteral("The drawing is empty, so there is nothing to check yet."), kSimulated});
    const ContextTable *t = c.table(QStringLiteral("problems"));
    const QString errors = severityLines(t, QStringLiteral("error")), warnings = severityLines(t, QStringLiteral("warning")), notes = severityLines(t, QStringLiteral("note"));
    if (!t || t->rows.isEmpty())
        return join({QStringLiteral("I found no mistake in the settings: addresses, gateways, routes and cables fit together."), QStringLiteral("Whether really everyone reaches everyone shows the simulation “Who reaches whom?”."), kSimulated});
    return join({errors.isEmpty() ? QStringLiteral("There is no setting that is plainly wrong.") : QStringLiteral("These settings cannot work:\n%1").arg(errors),
                 warnings.isEmpty() ? QString() : QStringLiteral("These are probably not what you want:\n%1").arg(warnings),
                 notes.isEmpty() ? QString() : QStringLiteral("Good to know:\n%1").arg(notes), kSimulated});
}

QString topologyPage(const PageContext &c)
{
    const int devices = whole(c, "devices");
    if (devices == 0)
        return QStringLiteral("This is a drawing board for networks. It is empty now: drag a device onto it, or load an example. Everything here is simulated and touches no real network.");
    QMap<QString, QStringList> byType;
    const ContextTable *t = c.table(QStringLiteral("devices"));
    for (const QStringList &row : t->rows)
        byType[row.at(1)] << row.at(0);
    QStringList lines;
    for (auto it = byType.cbegin(); it != byType.cend(); ++it)
        lines << QStringLiteral("%1: %2").arg(it.key(), it.value().join(QStringLiteral(", ")));
    const ContextTable *problems = c.table(QStringLiteral("problems"));
    const int off = whole(c, "cablesoff");
    QStringList roles;
    if (byType.contains(QStringLiteral("Switch")))
        roles << QStringLiteral("A switch joins devices of the same network.");
    if (byType.contains(QStringLiteral("Router")))
        roles << QStringLiteral("A router passes data between different networks.");
    const ContextFact *ping = get(c, "ping");
    return join({QStringLiteral("This is a simulated network with %1 and %2%3.").arg(count(devices, QStringLiteral("device"), QStringLiteral("devices")), count(whole(c, "cables"), QStringLiteral("cable"), QStringLiteral("cables")), off ? QStringLiteral(", %1 of them switched off").arg(off) : QString()),
                 bullets(lines), roles.join(QLatin1Char(' ')),
                 ping ? QStringLiteral("The last message was: %1").arg(ping->text()) : QString(),
                 problems && !problems->rows.isEmpty() ? QStringLiteral("The check of the settings found %1. “Find configuration mistakes” lists them.").arg(count(int(problems->rows.size()), QStringLiteral("thing to look at"), QStringLiteral("things to look at")))
                                                       : QStringLiteral("The check of the settings found no mistake."),
                 kSimulated});
}

QString deviceText(const PageContext &c)
{
    if (c.selectionKind == QLatin1String("cable"))
        return join({QStringLiteral("This cable connects %1.").arg(chosenText(c, "ends")),
                     chosenText(c, "up") == QLatin1String("yes") ? QStringLiteral("It is switched on, so data can pass.") : QStringLiteral("It is switched off, so nothing passes. That is a way to try out what a broken cable does."), kSimulated});
    const QString type = chosenText(c, "type"), name = c.selectionName;
    const ContextFact *ports = c.selected(QStringLiteral("ports")), *gateway = c.selected(QStringLiteral("gateway")), *neighbours = c.selected(QStringLiteral("neighbours")), *routes = chosen(c, "routes");
    QStringList p;
    p << (type == QLatin1String("Switch") ? QStringLiteral("%1 is a switch. It joins the devices plugged into it into one network and needs no address for that.").arg(name)
          : type == QLatin1String("Router") ? QStringLiteral("%1 is a router. It has a foot in several networks and passes data between them.").arg(name)
                                            : QStringLiteral("%1 is an end device (%2).").arg(name, type));
    if (type != QLatin1String("Switch") && ports)
        p << (ports->known() ? QStringLiteral("Its address: %1.").arg(ports->text()) : QStringLiteral("It has no address yet, so it cannot talk to others."));
    if (neighbours)
        p << (neighbours->known() ? QStringLiteral("It is connected to %1.").arg(neighbours->text()) : QStringLiteral("It is not connected to anything."));
    if (gateway)
        p << (gateway->known() ? QStringLiteral("For other networks it uses the gateway %1.").arg(gateway->text()) : QStringLiteral("It has no default gateway, so it reaches only its own network."));
    if (routes)
        p << QStringLiteral("It also knows these routes:\n%1").arg(routes->text());
    const QString problems = chosenText(c, "problems");
    p << (problems.isEmpty() ? QStringLiteral("The check found nothing wrong with it.") : QStringLiteral("The check says:\n%1").arg(bullets(problems.split(QLatin1Char('\n')))));
    p << kSimulated;
    return join(p);
}

// ---- Reports ---------------------------------------------------------------------------------------------------------------

QString reportAttention(const PageContext &c)
{
    QStringList bad, old, missing;
    for (const ContextFact &f : c.facts) {
        switch (f.value.state) {
        case State::Failed:
        case State::Unavailable: {
            const QString plain = Explainer::explainError(f.value.error);
            bad << QStringLiteral("%1: %2").arg(f.label, f.value.error.isEmpty() ? MeasurementText::stateMeaning(f.value.state) : f.value.error) + (plain.isEmpty() ? QString() : QStringLiteral("\n   ") + plain);
            break;
        }
        case State::Stale:
            old << QStringLiteral("%1 (%2)").arg(f.label, when(f, c));
            break;
        case State::NotTested:
        case State::Pending:
            missing << f.label;
            break;
        case State::Ok:
            if (!f.value.error.isEmpty())
                bad << QStringLiteral("%1: %2").arg(f.label, f.value.error);
            break;
        }
    }
    if (bad.isEmpty() && old.isEmpty() && missing.isEmpty())
        return c.facts.isEmpty() ? QStringLiteral("The report is still empty.") : QStringLiteral("Nothing needs attention: every section has a current result and none reports an error.");
    return join({bad.isEmpty() ? QStringLiteral("No section reports an error.") : QStringLiteral("Did not work:\n%1").arg(bullets(bad)),
                 old.isEmpty() ? QString() : QStringLiteral("Old values that should be measured again:\n%1").arg(bullets(old)),
                 missing.isEmpty() ? QString() : QStringLiteral("Not tested, so the report says nothing about them:\n%1").arg(bullets(missing)),
                 missing.isEmpty() ? QString() : QStringLiteral("Not tested is not an error. Run these tests on their pages if the report should include them.")});
}

QString reportPage(const PageContext &c)
{
    QStringList lines;
    int missing = 0, failed = 0, old = 0;
    for (const ContextFact &f : c.facts) {
        missing += f.value.state == State::NotTested;
        failed += f.value.state == State::Failed || f.value.state == State::Unavailable;
        old += f.value.state == State::Stale;
        if (f.known() && f.text() != QLatin1String("has results"))
            lines << QStringLiteral("%1 – %2%3").arg(f.label, f.text(), f.value.state == State::Stale ? QStringLiteral(" (old)") : QString());
    }
    if (c.facts.isEmpty())
        return QStringLiteral("There is no report yet.");
    const int total = int(c.facts.size());
    QStringList state;
    if (failed)
        state << QStringLiteral("%1 failed").arg(failed);
    if (old)
        state << QStringLiteral("%1 old").arg(old);
    if (missing)
        state << QStringLiteral("%1 not tested").arg(missing);
    return join({QStringLiteral("The report has %1 sections; %2 have results.%3").arg(total).arg(total - missing - failed).arg(state.isEmpty() ? QString() : QStringLiteral(" Worth knowing: %1.").arg(state.join(QStringLiteral(", ")))),
                 lines.isEmpty() ? QString() : QStringLiteral("The main points:\n%1").arg(bullets(lines)),
                 QStringLiteral("Everything in it was measured by a command that is named in the report. “Explain everything that needs attention” goes through the gaps.")});
}

// ---- Utilities ----------------------------------------------------------------------------------------------------------------

QString utilitiesPage(const PageContext &c)
{
    if (c.knows(QStringLiteral("time")))
        return QStringLiteral("This is the calendar and clock of this PC. It shows %1 and tests nothing.").arg(c.text(QStringLiteral("time")));
    if (get(c, "os")) {
        if (get(c, "os")->value.state == State::NotTested)
            return nothingMeasured(c, QStringLiteral("This tab describes the Ubuntu system, but it has not been read yet. Press Refresh."));
        const ContextFact *share = get(c, "memoryshare");
        return join({QStringLiteral("This tab describes the Ubuntu system inside WSL, not Windows."),
                     QStringLiteral("It is %1 with the kernel %2.").arg(c.text(QStringLiteral("os")), c.text(QStringLiteral("kernel"))),
                     QStringLiteral("Memory: %1.%2").arg(c.text(QStringLiteral("memory")), !share ? QString() : share->number() < 80 ? QStringLiteral(" There is room left.") : QStringLiteral(" That is almost full, which can make programs in Ubuntu slow.")),
                     QStringLiteral("Running for: %1.").arg(c.text(QStringLiteral("uptime"))), ageWarning(get(c, "os"), c)});
    }
    if (const ContextFact *f = get(c, "comparison"))
        return join({QStringLiteral("This tab compares two files line by line."), f->known() ? f->text() : QStringLiteral("No files have been compared yet. Choose file A and file B and press Compare.")});
    if (!c.knows(QStringLiteral("network")))
        return QStringLiteral("The subnet calculator cannot read this address. %1").arg(c.errors.value(0));
    return join({QStringLiteral("The subnet calculator shows which addresses belong together. It only calculates; no network is asked."),
                 QStringLiteral("%1 belongs to the network %2. Devices in it can use %3 to %4, which makes %5.").arg(c.text(QStringLiteral("input")), c.text(QStringLiteral("network")), c.text(QStringLiteral("first")), c.text(QStringLiteral("last")),
                     c.text(QStringLiteral("usable")) == QLatin1String("1") ? QStringLiteral("1 address") : QStringLiteral("%1 addresses").arg(c.text(QStringLiteral("usable")))),
                 QStringLiteral("The mask %1 marks the part that all devices of this network share.").arg(c.text(QStringLiteral("mask"))), QStringLiteral("Kind of address: %1.").arg(c.text(QStringLiteral("kind")))});
}

// ---- Selection and errors --------------------------------------------------------------------------------------------------------

QString measurementText(const PageContext &c)
{
    const ContextFact &f = c.selection.first();
    QString state;
    switch (f.value.state) {
    case State::Ok: state = QStringLiteral("The value is %1, measured %2.").arg(f.text(), when(f, c)); break;
    case State::Stale: state = join({QStringLiteral("The value was %1.").arg(f.text()), ageWarning(&f, c)}); break;
    case State::Pending: state = QStringLiteral("It is being measured right now."); break;
    case State::NotTested: state = QStringLiteral("It has not been tested yet, so there is no value. That is not an error."); break;
    case State::Failed: state = join({QStringLiteral("The measurement failed, so there is no value. The message was: %1").arg(f.value.error), Explainer::explainError(f.value.error)}); break;
    case State::Unavailable: state = QStringLiteral("There is no value to show: %1.").arg(f.value.error); break;
    }
    return join({f.meaning, state});
}

QString selectionText(const PageContext &c)
{
    if (c.selection.isEmpty())
        return QStringLiteral("Nothing is selected on this page. Click a row first.");
    if (c.selectionKind == QLatin1String("interface"))
        return interfaceText(c);
    if (c.selectionKind == QLatin1String("socket"))
        return socketText(c);
    if (c.selectionKind == QLatin1String("host"))
        return hostText(c);
    if (c.selectionKind == QLatin1String("packet"))
        return packetText(c);
    if (c.selectionKind == QLatin1String("device") || c.selectionKind == QLatin1String("cable"))
        return deviceText(c);
    return measurementText(c);
}

QString errorText(const PageContext &c)
{
    if (c.errors.isEmpty())
        return QStringLiteral("This page shows no error.");
    QStringList p;
    for (const QString &error : c.errors.mid(0, 3)) {
        const QString plain = Explainer::explainError(error);
        p << QStringLiteral("The message: %1").arg(error.simplified().left(400)) << (plain.isEmpty() ? QStringLiteral("I have no ready explanation for this one, and I would rather not guess.") : plain);
    }
    if (c.errors.size() > 3)
        p << QStringLiteral("There are %1 more messages on this page.").arg(c.errors.size() - 3);
    return join(p);
}

QString pageText(const PageContext &c)
{
    if (c.page == QLatin1String("dashboard"))
        return dashboardPage(c);
    if (c.page == QLatin1String("network"))
        return networkPage(c);
    if (c.page == QLatin1String("connections"))
        return connectionsPage(c);
    if (c.page == QLatin1String("monitor"))
        return monitorPage(c);
    if (c.page == QLatin1String("diagnostics"))
        return diagnosticsPage(c);
    if (c.page == QLatin1String("speedtest"))
        return speedPage(c);
    if (c.page == QLatin1String("packets"))
        return packetsPage(c);
    if (c.page == QLatin1String("topology"))
        return topologyPage(c);
    if (c.page == QLatin1String("reports"))
        return reportPage(c);
    return utilitiesPage(c);
}

QString basisOf(const PageContext &c)
{
    QString s = c.title;
    if (!c.part.isEmpty())
        s += QStringLiteral(", %1").arg(c.part);
    if (c.page == QLatin1String("reports"))
        return s + QStringLiteral(", put together at %1").arg(c.readAt.toLocalTime().toString(QStringLiteral("HH:mm:ss")));
    if (c.origin == Origin::Ubuntu && c.readAt.isValid()) {
        const QDateTime local = c.readAt.toLocalTime();
        s += QStringLiteral(", values from %1").arg(local.toString(local.date() == c.takenAt.toLocalTime().date() ? QStringLiteral("HH:mm:ss") : QStringLiteral("yyyy-MM-dd HH:mm")));
    } else if (c.origin == Origin::Ubuntu) {
        return s + QStringLiteral(", no values yet");
    }
    return s + QStringLiteral(", ") + PageContext::originText(c.origin);
}

} // namespace

// ---- Questions -----------------------------------------------------------------------------------------------------------------------

QList<AssayQuestion> Explainer::questions(const PageContext &c)
{
    QList<AssayQuestion> q;
    const auto add = [&q](const char *id, const QString &text) { q << AssayQuestion{QString::fromLatin1(id), text}; };
    if (!c.selection.isEmpty())
        add("selection", QStringLiteral("Explain %1").arg(c.selectionName));
    if (!c.errors.isEmpty())
        add("error", QStringLiteral("Explain this error"));
    if (c.page == QLatin1String("dashboard")) {
        add("page", QStringLiteral("What am I looking at?"));
        add("summary", QStringLiteral("Explain my network status"));
        add("problems", QStringLiteral("Find possible problems"));
    } else if (c.page == QLatin1String("network")) {
        add("page", QStringLiteral("Explain my IP configuration"));
        add("gateway", QStringLiteral("What is my gateway?"));
    } else if (c.page == QLatin1String("connections")) {
        add("page", QStringLiteral("Explain these connections"));
        add("listening", QStringLiteral("What is a listening port?"));
    } else if (c.page == QLatin1String("monitor")) {
        add("page", QStringLiteral("Explain these hosts"));
    } else if (c.page == QLatin1String("diagnostics")) {
        add("page", QStringLiteral("Explain my results"));
    } else if (c.page == QLatin1String("speedtest")) {
        add("page", QStringLiteral("Explain my speed test"));
        add("recent", QStringLiteral("Is this result recent?"));
    } else if (c.page == QLatin1String("packets")) {
        add("page", QStringLiteral("Explain these packets"));
        add("filter", QStringLiteral("What does this filter show?"));
    } else if (c.page == QLatin1String("topology")) {
        add("page", QStringLiteral("Explain this network"));
        add("problems", QStringLiteral("Find configuration mistakes"));
    } else if (c.page == QLatin1String("reports")) {
        add("page", QStringLiteral("Summarize this report"));
        add("problems", QStringLiteral("Explain everything that needs attention"));
    } else {
        add("page", QStringLiteral("What am I looking at?"));
    }
    // Simulated pages are left out: a real test says nothing about a drawing.
    if (c.page == QLatin1String("dashboard") || c.page == QLatin1String("diagnostics") || c.page == QLatin1String("monitor"))
        add("next", QStringLiteral("What should I test next?"));
    else if (c.origin == Origin::Ubuntu && c.page != QLatin1String("utilities") && c.page != QLatin1String("reports"))
        add("summary", QStringLiteral("Summarize my network status"));
    return q;
}

AssayAnswer Explainer::answer(const AssayQuestion &question, const PageContext &c, const PageContext &dashboard)
{
    AssayAnswer a;
    a.question = question.text;
    const bool wide = question.id == QLatin1String("summary") || (question.id == QLatin1String("next") && c.page != QLatin1String("diagnostics"));
    const PageContext &used = wide ? dashboard : c;
    a.basis = basisOf(used);
    a.technical = technicalOf(used.facts, used);
    if (question.id == QLatin1String("summary")) {
        a.text = summary(dashboard);
    } else if (question.id == QLatin1String("next")) {
        a.text = next(c, dashboard);
    } else if (question.id == QLatin1String("selection")) {
        a.text = selectionText(c);
        a.technical = technicalOf(c.selection, c);
    } else if (question.id == QLatin1String("error")) {
        a.text = errorText(c);
        a.technical = c.errors.join(QLatin1Char('\n'));
    } else if (question.id == QLatin1String("problems")) {
        a.text = c.page == QLatin1String("topology") ? topologyProblems(c) : c.page == QLatin1String("reports") ? reportAttention(c) : dashboardProblems(c);
    } else if (question.id == QLatin1String("gateway")) {
        a.text = gatewayTopic(c);
        a.technical = technicalOf(factsOf(c, {"gateway", "gatewaydev", "gateway6", "mode"}), c);
    } else if (question.id == QLatin1String("listening")) {
        a.text = listeningTopic(c);
        a.technical = technicalOf(factsOf(c, {"listentcp", "listenlocal", "listenopen", "listenudp"}), c);
    } else if (question.id == QLatin1String("recent")) {
        a.text = recent(c);
    } else if (question.id == QLatin1String("filter")) {
        a.text = filterTopic(c);
        a.technical = technicalOf(factsOf(c, {"filter", "typedfilter", "count"}), c);
    } else {
        a.text = pageText(c);
    }
    return a;
}

// ---- Messages, filters, ports ----------------------------------------------------------------------------------------------------------

QString Explainer::explainError(const QString &message)
{
    struct Known { const char *pattern; const char *text; };
    static const Known known[] = {
        {"temporary failure in name resolution|servfail|no servers could be reached|communications error",
         "The DNS server, which turns names into addresses, gave no useful answer. Try again in a moment. If addresses such as 1.1.1.1 work but names do not, DNS is the problem."},
        {"name or service not known|nxdomain|no address associated|could not resolve",
         "The name could not be turned into an address. Most often it is misspelled or does not exist. If other names fail too, the DNS server may be the problem."},
        {"network is unreachable|no route to host",
         "Ubuntu knows no way to that address. Usually it is not connected at the moment, or it has no default gateway. The Network page shows both."},
        {"destination host unreachable|destination net unreachable",
         "A station on the way, or Ubuntu itself, reports that it cannot deliver to this address. The host may be off, or the address is not in use."},
        {"administratively prohibited|packet filtered|communication prohibited",
         "A firewall on the way refused the packets. That is a rule somebody set, not a broken line."},
        {"connection refused",
         "The host answered but refused the connection: it is on and reachable, but no program listens at that port."},
        {"refresh failed",
         "Reading new values did not work, so the page still shows the earlier ones. Press Refresh to try again."},
        {"timed? ?out|timeout|no answer within",
         "It took too long, so the test was stopped. The other side may be off or slow, or a firewall drops the packets without a word."},
        {"permission denied|operation not permitted|not permitted|don't have permission",
         "Ubuntu did not allow this. The user account lacks a right, for example for capturing packets. NetAssay never uses sudo, so it cannot give itself that right."},
        {"not installed|command not found|missing (tool|utility|command)",
         "A program this test needs is missing in Ubuntu. The message names it; after it is installed, the test works."},
        {"no distribution|distribution.*not|wsl_e_|there is no distribution|wsl\\.exe failed|could not start .*wsl|wsl\\.exe crashed",
         "Windows could not start Ubuntu in WSL, so nothing could be measured. Check that Ubuntu opens from the Start menu, and that its name is right in the settings."},
        {"stopped on request|cancelled", "The test was stopped by hand before it finished, so there is no result."},
        {"not a json envelope|were not json|could not be read", "The test ran, but its output could not be understood, so no value is shown instead of a wrong one. Try it once more."},
    };
    for (const Known &k : known) {
        if (QRegularExpression(QString::fromLatin1(k.pattern), QRegularExpression::CaseInsensitiveOption).match(message).hasMatch())
            return QString::fromLatin1(k.text);
    }
    return {};
}

QString Explainer::portUse(int port, const QString &protocol)
{
    struct Known { int port; const char *use; };
    static const Known known[] = {
        {20, "FTP, file transfer"}, {21, "FTP, file transfer"}, {22, "SSH, encrypted remote control"}, {23, "Telnet, old remote control without encryption"},
        {25, "SMTP, mail between servers"}, {53, "DNS, the look-up of names"}, {67, "DHCP, which hands out addresses"}, {68, "DHCP, which hands out addresses"},
        {80, "HTTP, websites without encryption"}, {110, "POP3, fetching mail"}, {123, "NTP, setting the clock"}, {139, "Windows file sharing"}, {143, "IMAP, fetching mail"},
        {323, "chrony, the program that keeps the clock right"}, {443, "HTTPS, secure websites"}, {445, "Windows file sharing"}, {546, "DHCPv6, which hands out IPv6 addresses"}, {465, "SMTP, sending mail"}, {587, "SMTP, sending mail"},
        {631, "printing (IPP)"}, {853, "encrypted DNS"}, {993, "IMAP, fetching mail"}, {995, "POP3, fetching mail"}, {1433, "the database SQL Server"}, {3306, "the database MySQL"},
        {3389, "Windows remote desktop"}, {4460, "NTS, setting the clock over a secured connection"}, {5353, "mDNS, names in the local network"}, {5432, "the database PostgreSQL"}, {5900, "VNC, remote desktop"}, {6379, "the database Redis"},
        {8080, "a second web server, often used by developers"}, {27017, "the database MongoDB"}};
    for (const Known &k : known) {
        if (k.port == port)
            return port == 443 && protocol.compare(QLatin1String("UDP"), Qt::CaseInsensitive) == 0 ? QStringLiteral("QUIC, secure websites over UDP") : QString::fromLatin1(k.use);
    }
    return {};
}

QString Explainer::explainFilter(const QString &filter)
{
    // Only filters that are plain conditions joined by "and" or by "or" are put
    // into words. Anything else is named as it is instead of being half right.
    const QString f = filter.simplified();
    const QString unknown = QStringLiteral("The filter is “%1”. It is more complex than what I can put into words reliably.").arg(f);
    if (f.contains(QLatin1Char('(')) || f.contains(QLatin1Char('"')))
        return unknown;
    static const QRegularExpression andWord(QStringLiteral("\\s*&&\\s*|\\s+and\\s+"), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression orWord(QStringLiteral("\\s*\\|\\|\\s*|\\s+or\\s+"), QRegularExpression::CaseInsensitiveOption);
    const bool hasAnd = f.contains(andWord), hasOr = f.contains(orWord);
    if (hasAnd && hasOr)
        return unknown;
    static const QRegularExpression compare(QStringLiteral("^([a-z0-9_.]+)\\s*(==|eq|!=|ne)\\s*(\\S+)$"), QRegularExpression::CaseInsensitiveOption);
    QStringList parts;
    for (QString part : f.split(hasOr ? orWord : andWord)) {
        bool no = false;
        if (part.startsWith(QLatin1Char('!')) || part.startsWith(QLatin1String("not "), Qt::CaseInsensitive)) {
            no = true;
            part = part.mid(part.startsWith(QLatin1Char('!')) ? 1 : 4).trimmed();
        }
        QString words;
        if (const auto m = compare.match(part); m.hasMatch()) {
            const QString field = m.captured(1).toLower(), value = m.captured(3), op = m.captured(2);
            no ^= op == QLatin1String("!=") || op.compare(QLatin1String("ne"), Qt::CaseInsensitive) == 0;
            if (field == QLatin1String("ip.addr") || field == QLatin1String("ipv6.addr"))
                words = QStringLiteral("from or to the address %1").arg(value);
            else if (field == QLatin1String("ip.src") || field == QLatin1String("ipv6.src"))
                words = QStringLiteral("sent by %1").arg(value);
            else if (field == QLatin1String("ip.dst") || field == QLatin1String("ipv6.dst"))
                words = QStringLiteral("sent to %1").arg(value);
            else if (field == QLatin1String("tcp.port") || field == QLatin1String("udp.port")) {
                const QString protocol = field.left(3).toUpper(), use = portUse(value.toInt(), protocol);
                words = QStringLiteral("of %1 with port %2 on either side%3").arg(protocol, value, use.isEmpty() ? QString() : QStringLiteral(" (usually %1)").arg(use));
            } else if (field == QLatin1String("frame.number"))
                words = QStringLiteral("with the number %1").arg(value);
        } else if (const QString use = protocolUse(part); !use.isEmpty() && !part.contains(QLatin1Char(' '))) {
            words = QStringLiteral("of the kind %1 (%2)").arg(part.toUpper(), use);
        } else if (part.compare(QLatin1String("ip"), Qt::CaseInsensitive) == 0 || part.compare(QLatin1String("ipv6"), Qt::CaseInsensitive) == 0) {
            words = part.compare(QLatin1String("ip"), Qt::CaseInsensitive) == 0 ? QStringLiteral("that use IPv4") : QStringLiteral("that use IPv6");
        }
        if (words.isEmpty())
            return unknown;
        parts << (no ? QStringLiteral("not ") : QString()) + words;
    }
    return QStringLiteral("The filter “%1” shows packets %2.").arg(f, parts.join(hasOr ? QStringLiteral(", or ") : QStringLiteral(", and also ")));
}
