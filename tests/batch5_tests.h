#pragma once

// Deterministic Batch 5 automated regression checks covering:
// - Phase 8: LAN sharing policy, interface ranking, IPv6 brackets, QR integer layout,
//   tunnel state machine, strict URL validation, untrusted exe rejection, partial chunk
//   output parsing, controlled fake-provider cleanup, and unrelated process preservation.
// - Phase 9: Toolchain Radar PATH analysis & safety, atomic alias persistence + conflict
//   detection, strict Ephe manifest validation & status reporting, and browser launch policy.

int RunBatch5Tests();
