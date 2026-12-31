#include "core/notification_policy.h"

#include <algorithm>

namespace PortPeekCore {

namespace {

bool SameProcessAndPort(const NotificationRecord& record, const NotificationCandidate& candidate) {
    return SameProcessIdentity(record.process, candidate.process) &&
           SameListenerEndpoint(record.listener, candidate.listener);
}

bool SameProcessAndPort(const NotificationRecord& a, const NotificationRecord& b) {
    return SameProcessIdentity(a.process, b.process) &&
           SameListenerEndpoint(a.listener, b.listener);
}

std::uint64_t ElapsedMs(std::uint64_t createdMs, std::uint64_t nowMs) {
    return nowMs >= createdMs ? nowMs - createdMs : 0;
}

} // namespace

const wchar_t* EvidenceKindLabel(EvidenceKind kind) {
    switch (kind) {
    case EvidenceKind::ObservedListener: return L"Observed listener";
    case EvidenceKind::PossibleOrphan: return L"Possible orphan (inferred heuristic)";
    case EvidenceKind::ConfirmedConflict: return L"Confirmed port conflict";
    case EvidenceKind::UnverifiedInference: return L"Unverified inference";
    }
    return L"Unverified inference";
}

NotificationDecision EvaluateNotificationCandidate(
    const NotificationCandidate& candidate,
    const std::vector<NotificationRecord>& history,
    std::uint64_t nowMs,
    std::uint64_t cooldownMs,
    std::size_t maxHistory) {
    NotificationDecision decision;

    // Fail closed: no stable identity or no verified evidence class means no
    // notification at all. Possible orphan is explicitly labelled as inferred.
    if (!candidate.process.HasStableIdentity() || candidate.listener.port == 0 || !candidate.isDevServer) {
        return decision;
    }
    if (candidate.evidence != EvidenceKind::PossibleOrphan &&
        candidate.evidence != EvidenceKind::ConfirmedConflict) {
        return decision;
    }

    for (const auto& record : history) {
        if (SameProcessAndPort(record, candidate)) {
            if (ElapsedMs(record.createdMs, nowMs) < cooldownMs) {
                return decision; // Duplicate suppression / cooldown.
            }
        }
    }

    std::uint64_t nextId = 1;
    for (const auto& record : history) {
        if (record.id >= nextId) nextId = record.id + 1;
    }

    decision.shouldNotify = true;
    decision.record.id = nextId;
    decision.record.process = candidate.process;
    decision.record.listener = candidate.listener;
    decision.record.evidence = candidate.evidence;
    decision.record.createdMs = nowMs;

    const std::wstring procName = candidate.process.name.empty() ? L"unknown process" : candidate.process.name;
    if (candidate.evidence == EvidenceKind::ConfirmedConflict) {
        decision.title = L"PortPeek: Confirmed port conflict";
        decision.message = L"Port " + std::to_wstring(candidate.listener.port) +
                           L" is held by " + procName + L" (PID " +
                           std::to_wstring(candidate.process.pid) +
                           L"). Click to review details; no action is taken automatically.";
    } else {
        decision.title = L"PortPeek: Possibly orphaned dev server";
        decision.message = L"Port " + std::to_wstring(candidate.listener.port) +
                           L" is held by " + procName + L" (PID " +
                           std::to_wstring(candidate.process.pid) +
                           L"). This is an inferred orphan heuristic, not a confirmed EADDRINUSE conflict. "
                           L"Click to review fresh details; no action is taken automatically.";
    }
    (void)maxHistory;
    return decision;
}

NotificationClickDecision EvaluateNotificationClick(
    const NotificationRecord& record,
    const std::vector<ListenerIdentity>& currentListeners,
    std::uint64_t nowMs,
    std::uint64_t maxAgeMs) {
    NotificationClickDecision decision;
    decision.endpoint = record.listener;

    if (!record.process.HasStableIdentity()) {
        decision.kind = NotificationClickKind::MissingIdentity;
        decision.explanation = L"That notification did not contain a stable process identity. "
                               L"It cannot be associated with a safe action; fresh details were refreshed instead.";
        return decision;
    }

    const bool expired = ElapsedMs(record.createdMs, nowMs) > maxAgeMs;
    const auto port = record.listener.port;

    for (const auto& current : currentListeners) {
        if (SameListenerEndpoint(current.endpoint, record.listener)) {
            decision.endpoint = current.endpoint;
            decision.currentOwner = current.owner;
            if (SameProcessIdentity(record.process, current.owner)) {
                if (expired) {
                    decision.kind = NotificationClickKind::ExpiredStillPresent;
                    decision.explanation = L"That notification is old, but the same process still owns port " +
                                           std::to_wstring(port) +
                                           L". Fresh details are available for review; no action was taken.";
                } else {
                    decision.kind = NotificationClickKind::PresentFresh;
                    decision.explanation = L"Port " + std::to_wstring(port) +
                                           L" is still owned by the notified process. "
                                           L"Review fresh details and confirm explicitly before any stop.";
                }
                return decision;
            }
            decision.kind = NotificationClickKind::OwnershipChanged;
            decision.explanation = L"That notification is stale: port " + std::to_wstring(port) +
                                   L" is now owned by a different process (PID " +
                                   std::to_wstring(current.owner.pid) +
                                   L"). No action was taken.";
            return decision;
        }
    }

    for (const auto& current : currentListeners) {
        if (current.endpoint.port == port && !current.owner.name.empty()) {
            decision.kind = NotificationClickKind::OwnershipChanged;
            decision.endpoint = current.endpoint;
            decision.currentOwner = current.owner;
            decision.explanation = L"That notification is stale: port " + std::to_wstring(port) +
                                   L" is now owned by a different process (PID " +
                                   std::to_wstring(current.owner.pid) +
                                   L"). No action was taken.";
            return decision;
        }
    }

    decision.kind = expired ? NotificationClickKind::ExpiredStale : NotificationClickKind::TargetGone;
    decision.explanation = L"That notification is stale: the notified listener on port " +
                           std::to_wstring(port) +
                           L" is no longer present. No action was taken.";
    return decision;
}

} // namespace PortPeekCore
