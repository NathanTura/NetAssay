#pragma once

#include <QBoxLayout>
#include <QWidget>

// Adds a widget with wrapping text that should not get wider than `width`.
// A vertical layout asks for the height at the full width and ignores the
// limit, which leaves too little room; inside a row the limit is respected.
inline void addWithReadingWidth(QVBoxLayout *layout, QWidget *widget, int width = 820)
{
    widget->setMaximumWidth(width);
    auto *row = new QHBoxLayout;
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(0);
    row->addWidget(widget, 1000);
    row->addStretch(1);
    layout->addLayout(row);
}
