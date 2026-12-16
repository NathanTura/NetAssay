#include "assistant/PageContext.h"

#include <QJsonArray>
#include <QLocale>

QString ContextFact::text() const
{
    QString t = MeasurementText::valueText(value);
    if (!known())
        return value.state == MeasurementState::Failed ? QStringLiteral("Failed") : t;
    static const QStringList silent{QStringLiteral("CIDR"), QStringLiteral("IPv4"), QStringLiteral("count"), QStringLiteral("—")};
    if (!value.unit.isEmpty() && !silent.contains(value.unit))
        t += (value.unit == QLatin1String("%") ? QString() : QStringLiteral(" ")) + value.unit;
    return t;
}

const ContextFact *PageContext::fact(const QString &id) const
{
    for (const ContextFact &f : facts) {
        if (f.id == id)
            return &f;
    }
    return nullptr;
}

const ContextFact *PageContext::selected(const QString &id) const
{
    for (const ContextFact &f : selection) {
        if (f.id == id)
            return &f;
    }
    return nullptr;
}

const ContextTable *PageContext::table(const QString &id) const
{
    for (const ContextTable &t : tables) {
        if (t.id == id)
            return &t;
    }
    return nullptr;
}

bool PageContext::knows(const QString &id) const
{
    const ContextFact *f = fact(id);
    return f && f->known();
}

QString PageContext::text(const QString &id) const
{
    const ContextFact *f = fact(id);
    return f ? f->text() : QString();
}

ContextFact &PageContext::add(const QString &id, const QString &label, const Measurement &value, const QString &meaning)
{
    facts << ContextFact{id, label, value, meaning, false};
    return facts.last();
}

QString PageContext::originText(Origin origin)
{
    switch (origin) {
    case Origin::Ubuntu:      return QStringLiteral("measured in Ubuntu (WSL)");
    case Origin::Simulation:  return QStringLiteral("simulated, not a real network");
    case Origin::Calculation: return QStringLiteral("calculated, not measured");
    case Origin::ThisPc:      return QStringLiteral("from this PC");
    }
    return {};
}

PageContext PageContext::withoutPersonal() const
{
    PageContext c = *this;
    const auto personal = [](const auto &x) { return x.personal; };
    c.facts.removeIf(personal);
    c.selection.removeIf(personal);
    c.tables.removeIf(personal);
    return c;
}

namespace {

QJsonObject factJson(const ContextFact &f)
{
    QJsonObject o{{QStringLiteral("id"), f.id}, {QStringLiteral("label"), f.label},
                  {QStringLiteral("status"), MeasurementText::stateLabel(f.value.state)}};
    if (f.known()) // a value appears only when there is one
        o.insert(QStringLiteral("value"), f.text());
    if (f.value.collectedAt.isValid())
        o.insert(QStringLiteral("collected_at"), f.value.collectedAt.toUTC().toString(Qt::ISODate));
    if (!f.value.source.isEmpty())
        o.insert(QStringLiteral("command"), f.value.source);
    if (!f.value.error.isEmpty())
        o.insert(QStringLiteral("reason"), f.value.error);
    if (!f.meaning.isEmpty())
        o.insert(QStringLiteral("meaning"), f.meaning);
    return o;
}

QJsonArray factsJson(const QList<ContextFact> &facts)
{
    QJsonArray a;
    for (const ContextFact &f : facts)
        a << factJson(f);
    return a;
}

} // namespace

QJsonObject PageContext::toJson() const
{
    QJsonObject o{{QStringLiteral("page"), title},
                  {QStringLiteral("origin"), originText(origin)},
                  {QStringLiteral("looked_at"), takenAt.toUTC().toString(Qt::ISODate)},
                  {QStringLiteral("measuring_now"), busy},
                  {QStringLiteral("facts"), factsJson(facts)}};
    if (!part.isEmpty())
        o.insert(QStringLiteral("tab"), part);
    if (readAt.isValid())
        o.insert(QStringLiteral("collected_at"), readAt.toUTC().toString(Qt::ISODate));
    if (!selection.isEmpty())
        o.insert(QStringLiteral("selected"), QJsonObject{{QStringLiteral("kind"), selectionKind},
                                                          {QStringLiteral("name"), selectionName},
                                                          {QStringLiteral("facts"), factsJson(selection)}});
    QJsonArray list;
    for (const ContextTable &t : tables) {
        QJsonArray rows;
        for (const QStringList &row : t.rows)
            rows << QJsonArray::fromStringList(row);
        list << QJsonObject{{QStringLiteral("title"), t.title}, {QStringLiteral("columns"), QJsonArray::fromStringList(t.columns)},
                            {QStringLiteral("rows"), rows}, {QStringLiteral("total_rows"), qMax(t.total, int(t.rows.size()))}};
    }
    if (!list.isEmpty())
        o.insert(QStringLiteral("tables"), list);
    if (!errors.isEmpty())
        o.insert(QStringLiteral("errors"), QJsonArray::fromStringList(errors));
    if (!limits.isEmpty())
        o.insert(QStringLiteral("limits"), QJsonArray::fromStringList(limits));
    return o;
}

QString timeAgo(const QDateTime &then, const QDateTime &now)
{
    const qint64 s = then.secsTo(now);
    const auto some = [](qint64 n, const char *unit) {
        return QStringLiteral("%1 %2%3 ago").arg(n).arg(QLatin1String(unit), n == 1 ? QString() : QStringLiteral("s"));
    };
    if (s < 5)
        return QStringLiteral("just now");
    if (s < 90)
        return some(s, "second");
    if (s < 90 * 60)
        return some((s + 30) / 60, "minute");
    if (s < 24 * 3600)
        return some((s + 1800) / 3600, "hour");
    return QLocale(QLocale::English).toString(then.toLocalTime(), QStringLiteral("'on' d MMMM 'at' HH:mm"));
}
