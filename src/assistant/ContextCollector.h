#pragma once

#include "assistant/PageContext.h"

class QWidget;

// Reads what a page shows right now. It only looks: it starts no measurement,
// and what is missing stays missing.
namespace ContextCollector {

// `pageId` is the id from the PageRegistry, `page` the widget of that page.
PageContext collect(const QString &pageId, QWidget *page, const QDateTime &now = QDateTime::currentDateTimeUtc());

constexpr int kMostRows = 40; // of a table; the total is always given

} // namespace ContextCollector
