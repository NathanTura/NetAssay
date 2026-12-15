#include "widgets/StatusLegend.h"

#include "core/Measurement.h"
#include "widgets/StatusStamp.h"

#include <QGridLayout>

StatusLegend::StatusLegend(QWidget *parent)
    : QWidget(parent)
{
    setAccessibleName(QStringLiteral("Status vocabulary"));
    m_grid = new QGridLayout(this);
    m_grid->setContentsMargins(0, 0, 0, 0);
    m_grid->setHorizontalSpacing(18);
    m_grid->setVerticalSpacing(2);

    const QList<MeasurementState> states{MeasurementState::Ok,          MeasurementState::Pending,
                                         MeasurementState::Stale,       MeasurementState::Failed,
                                         MeasurementState::Unavailable, MeasurementState::NotTested};
    for (MeasurementState state : states) {
        auto *stamp = new StatusStamp(state, this);
        stamp->setPlain(true);
        m_stamps.append(stamp);
    }
    setColumns(3);
}

void StatusLegend::setColumns(int columns)
{
    columns = qMax(1, columns);
    if (columns == m_columns)
        return;
    m_columns = columns;

    for (QWidget *w : std::as_const(m_stamps))
        m_grid->removeWidget(w);
    for (int c = 0; c < 6 * 2; ++c)
        m_grid->setColumnStretch(c, 0);

    for (int i = 0; i < m_stamps.size(); ++i)
        m_grid->addWidget(m_stamps.at(i), i / columns, i % columns, Qt::AlignLeft | Qt::AlignVCenter);
    m_grid->setColumnStretch(columns, 1);
}
