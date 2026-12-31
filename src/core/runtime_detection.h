#pragma once

// Pure, bounded runtime/framework recognition from sanitized command-line
// tokens and executable identity. Callers must not retain or log the complete
// command line: this module returns only recognized labels and a bounded
// project path candidate. Unrecognized arguments are never stored.

#include "core/process_model.h"
#include <string>
#include <vector>

namespace PortPeekCore {

enum class DetectionConfidence {
    Confirmed,
    Likely,
    Unknown
};

inline const wchar_t* DetectionConfidenceLabel(DetectionConfidence confidence) {
    switch (confidence) {
    case DetectionConfidence::Confirmed: return L"Confirmed";
    case DetectionConfidence::Likely: return L"Likely";
    default: return L"Unknown";
    }
}

struct DetectionEvidence {
    std::wstring label;
    DetectionConfidence confidence = DetectionConfidence::Unknown;
};

struct RuntimeHints {
    std::wstring runtime;                       // e.g. Node.js, Python, .NET, Java
    std::vector<std::wstring> frameworks;       // evidence-supported frameworks
    std::vector<DetectionEvidence> evidence;
    std::wstring scriptName;                    // bounded script/module token
    std::wstring projectPathCandidate;          // bounded path seen in arguments
    std::wstring workingDirectoryCandidate;     // only recognized --cwd/chdir style args
    bool hasCommandLine = false;
    bool commandLineTruncated = false;
};

// Parses command-line arguments and executable identity without executing
// anything and without retaining arbitrary argument values or secrets. Only
// recognized runtimes, frameworks, a single bounded project path candidate and
// script basename are kept. imagePath is optional and used only for build-tree
// evidence (for example Cargo target/ or Go build cache paths).
RuntimeHints ExtractRuntimeHints(const std::wstring& commandLine,
                                 const std::wstring& processName,
                                 const std::wstring& imagePath = L"");

// Returns the strongest evidence confidence recorded for a framework label.
DetectionConfidence FrameworkEvidenceConfidence(const RuntimeHints& hints,
                                                const std::wstring& framework);

// Pure helper used by project resolution to recognize framework dependency
// names from bounded package manifests.
std::vector<std::wstring> FrameworksFromDependencyName(const std::wstring& dependencyName);

} // namespace PortPeekCore
