#pragma once

// Pure notification targeting policy. Notifications never carry action
// authority; clicking one only asks the UI to refresh and review details.

#include "core/process_model.h"
#include <cstdint>
#include <string>
#include <vector>

namespace PortPeekCore {

enum class EvidenceKind {
    ObservedListener,
    PossibleOrphan,
    ConfirmedConflict,
    UnverifiedInference
};

const wchar_t* EvidenceKindLabel(EvidenceKind kind);

struct NotificationCandidate {
    ProcessIdentity process;
    ListenerEndpoint listener;
    EvidenceKind evidence = EvidenceKind::UnverifiedInference;
    bool isDevServer = false;
};

struct NotificationRecord {
    std::uint64_t id = 0;
    ProcessIdentity process;
    ListenerEndpoint listener;
    EvidenceKind evidence = EvidenceKind::UnverifiedInference;
    std::uint64_t createdMs = 0;
};

struct NotificationDecision {
    bool shouldNotify = false;
    NotificationRecord record;
    std::wstring title;
    std::wstring message;
};

NotificationDecision EvaluateNotificationCandidate(
    const NotificationCandidate& candidate,
    const std::vector<NotificationRecord>& history,
    std::uint64_t nowMs,
    std::uint64_t cooldownMs = 5 * 60 * 1000,
    std::size_t maxHistory = 8);

enum class NotificationClickKind {
    PresentFresh,
    ExpiredStillPresent,
    TargetGone,
    OwnershipChanged,
    MissingIdentity,
    ExpiredStale
};

struct NotificationClickDecision {
    NotificationClickKind kind = NotificationClickKind::MissingIdentity;
    ProcessIdentity currentOwner;
    ListenerEndpoint endpoint;
    std::wstring explanation;
};

NotificationClickDecision EvaluateNotificationClick(
    const NotificationRecord& record,
    const std::vector<ListenerIdentity>& currentListeners,
    std::uint64_t nowMs,
    std::uint64_t maxAgeMs = 30 * 60 * 1000);

} // namespace PortPeekCore
