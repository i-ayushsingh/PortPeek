#pragma once

#include <string>

namespace PortPeekUi {

// Runs isolated end-to-end verification of the real WebView2 Mobile Canvas
// against a test-owned loopback responsive HTML fixture.
// Uses scoped temp registry keys and a scoped temp WebView2 user-data folder.
// Saves 13 PNG screenshots + canvas_verify_report.txt into outputDir.
int RunBatch4CanvasVerification(HINSTANCE hInstance, const std::wstring& outputDir);

// Runs Batch 4.5 deep diagnostics: retention timeline (0/5/15/30/60s + 10/25 cycles),
// viewport precision matrix (393 vs 394, dontSetVisibleSize true/false), phase timings,
// real native mouse/keyboard/scroll interaction verification, live reload check, and
// direct native window captures via PrintWindow(PW_RENDERFULLCONTENT).
int RunBatch45Diagnostics(HINSTANCE hInstance, const std::wstring& outputDir);

} // namespace PortPeekUi
