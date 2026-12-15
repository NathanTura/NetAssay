#pragma once

#include <QString>

// Validation of user-typed network targets, before anything is sent to WSL.
// The same rules are enforced again in backend/lib/common.sh (defence in depth).
namespace InputValidator {

bool isIpv4(const QString &text);     // dotted quad, each part 0-255
bool isIpv6(const QString &text);     // hex groups with "::" at most once, optional trailing IPv4
bool isHostname(const QString &text); // RFC 1123 labels, <= 253 chars, last label not all digits
bool isTarget(const QString &text);   // any of the above

// Empty when the text is a valid target, otherwise a sentence saying why not.
QString targetProblem(const QString &text);
QString hostnameProblem(const QString &text);
QString addressProblem(const QString &text); // IPv4 or IPv6 only

} // namespace InputValidator
