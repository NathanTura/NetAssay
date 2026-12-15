#include "core/InputValidator.h"

#include <QRegularExpression>
#include <QStringList>

namespace InputValidator {

bool isIpv4(const QString &text)
{
    static const QRegularExpression re(QStringLiteral("^(\\d{1,3})\\.(\\d{1,3})\\.(\\d{1,3})\\.(\\d{1,3})$"));
    const auto m = re.match(text);
    if (!m.hasMatch())
        return false;
    for (int i = 1; i <= 4; ++i) {
        if (m.captured(i).toInt() > 255)
            return false;
    }
    return true;
}

bool isIpv6(const QString &text)
{
    if (text.size() > 45 || !text.contains(QLatin1Char(':')))
        return false;
    static const QRegularExpression chars(QStringLiteral("^[0-9A-Fa-f:.]+$"));
    if (!chars.match(text).hasMatch())
        return false;

    QString body = text;
    int groupsFromIpv4 = 0;
    // Optional embedded IPv4 at the end (e.g. ::ffff:192.0.2.1).
    const int lastColon = body.lastIndexOf(QLatin1Char(':'));
    const QString tail = body.mid(lastColon + 1);
    if (tail.contains(QLatin1Char('.'))) {
        if (!isIpv4(tail))
            return false;
        body = body.left(lastColon + 1) + QStringLiteral("0");
        groupsFromIpv4 = 1; // the IPv4 tail counts as two groups; "0" stands for one
    }
    const int doubleColons = body.count(QStringLiteral("::"));
    if (doubleColons > 1 || body.contains(QStringLiteral(":::")))
        return false;
    if ((body.startsWith(QLatin1Char(':')) && !body.startsWith(QStringLiteral("::")))
        || (body.endsWith(QLatin1Char(':')) && !body.endsWith(QStringLiteral("::"))))
        return false;

    const QStringList groups = body.split(QLatin1Char(':'), Qt::SkipEmptyParts);
    for (const QString &g : groups) {
        if (g.size() > 4)
            return false;
    }
    const int total = int(groups.size()) + groupsFromIpv4;
    return doubleColons == 1 ? total <= 7 : total == 8;
}

bool isHostname(const QString &text)
{
    if (text.isEmpty() || text.size() > 253)
        return false;
    static const QRegularExpression re(QStringLiteral(
        "^[A-Za-z0-9]([A-Za-z0-9-]{0,61}[A-Za-z0-9])?(\\.[A-Za-z0-9]([A-Za-z0-9-]{0,61}[A-Za-z0-9])?)*\\.?$"));
    if (!re.match(text).hasMatch())
        return false;
    // RFC 3696: the top-level label is never all digits; otherwise "1.2.3"
    // would pass as a name and ping would read it as the address 1.2.0.3.
    QString trimmed = text;
    if (trimmed.endsWith(QLatin1Char('.')))
        trimmed.chop(1);
    const QString last = trimmed.section(QLatin1Char('.'), -1);
    static const QRegularExpression digits(QStringLiteral("^\\d+$"));
    return !digits.match(last).hasMatch();
}

bool isTarget(const QString &text)
{
    return isIpv4(text) || isIpv6(text) || isHostname(text);
}

QString targetProblem(const QString &text)
{
    const QString t = text.trimmed();
    if (t.isEmpty())
        return QStringLiteral("Enter a hostname or an IP address.");
    if (t != text)
        return QStringLiteral("Remove the spaces around the name.");
    if (t.startsWith(QLatin1Char('-')))
        return QStringLiteral("A name cannot start with '-'.");
    if (isTarget(t))
        return {};
    static const QRegularExpression numeric(QStringLiteral("^[\\d.]+$"));
    if (numeric.match(t).hasMatch())
        return QStringLiteral("'%1' is not a valid IPv4 address (four numbers 0-255 separated by dots).").arg(t);
    return QStringLiteral("'%1' is not a valid hostname or IP address. Use letters, digits, '-' and '.' only.").arg(t);
}

QString hostnameProblem(const QString &text)
{
    if (text.trimmed().isEmpty())
        return QStringLiteral("Enter a hostname, for example example.com.");
    if (isHostname(text))
        return {};
    if (isIpv4(text) || isIpv6(text))
        return QStringLiteral("That is an IP address; use Reverse lookup for addresses.");
    return QStringLiteral("'%1' is not a valid hostname.").arg(text);
}

QString addressProblem(const QString &text)
{
    if (text.trimmed().isEmpty())
        return QStringLiteral("Enter an IPv4 or IPv6 address, for example 1.1.1.1.");
    if (isIpv4(text) || isIpv6(text))
        return {};
    return QStringLiteral("'%1' is not an IP address.").arg(text);
}

} // namespace InputValidator
