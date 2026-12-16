#pragma once

#include "assistant/PageContext.h"

#include <functional>

// Assay's built-in answers. They are written by hand and filled with the values
// in a PageContext: no AI, no internet, and no value that was not on the page.
//
// Every answer keeps three things apart: what was observed, what it may mean,
// and what cannot be known from here.

struct AssayQuestion
{
    QString id;   // "page", "selection", "problems", "next", "error", "summary", or a topic such as "gateway"
    QString text; // "Explain eth0"
};

struct AssayAnswer
{
    QString question;
    QString text;      // everyday words, short paragraphs
    QString technical; // values with status, time and command; may be empty
    QString basis;     // "Network, values from 14:03:22, measured in Ubuntu"
    QString actionText;           // a button under the answer, when there is one
    std::function<bool()> action; // false: it is not possible any more
};

namespace Explainer {

// What can be asked about this page now, the most useful first.
QList<AssayQuestion> questions(const PageContext &context);

// `dashboard` is needed by "summary" and "next", which look at the connection as a whole.
AssayAnswer answer(const AssayQuestion &question, const PageContext &context, const PageContext &dashboard);

// The parts, public for tests.
QString explainError(const QString &message);          // plain words for a known message, or empty
QString explainFilter(const QString &displayFilter);   // what a Wireshark display filter lets through
QString portUse(int port, const QString &protocol);    // "DNS, the look-up of names", or empty

} // namespace Explainer
