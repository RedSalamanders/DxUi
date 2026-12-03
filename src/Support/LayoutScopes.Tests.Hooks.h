#pragma once
#include <DxUi/DxUi.h>

namespace DxUi::Detail
{
// Private test seams for layout invalidation scopes (Specs/UI/UI_ControlsAndLayout.md, "Layout invalidation scopes", W6.3).
// Declared only here.

// Whether layout scopes are on: a preparation pass enters only the controls marked as holding work below them, and an
// assignment's measure invalidation waits for its cutoff check. On by default; a test turns both off on the calling thread to
// compare with the whole-tree walk and the eager invalidation; DXUI_LAYOUT_SCOPES=0 turns them off for a whole Debug program.
[[nodiscard]] bool LayoutScopePruningEnabled() noexcept;
void SetLayoutScopePruningForTest(bool enabled) noexcept;

// While enabled on the calling thread, a Debug build follows every completed outermost preparation pass with a whole layout:
// it records every control's bounds, drops every measure cache, asks every intrinsic owner for layout, runs the pass again and
// counts each control whose bounds differ in layout.scopeVerifyMismatches. DXUI_LAYOUT_VERIFY=1 enables it for a whole test
// program. Returns whether verification exists in this build (Debug and ASan Debug only).
bool SetLayoutScopeVerificationForTest(bool enabled) noexcept;
[[nodiscard]] bool LayoutScopeVerificationEnabled() noexcept;
// Process totals of the verification, over every thread: passes verified, differences found in them, passes not verified
// (the whole layout did not complete, or nothing was left to compare; nothing was counted), and the owners excluded from the
// comparison in verified passes (an owner whose layout failed, or a control whose slot could not be measured again, with
// everything it places).
struct LayoutScopeVerificationTotals final
{
    uint64_t verified       = 0u;
    uint64_t mismatches     = 0u;
    uint64_t notVerified    = 0u;
    uint64_t excludedOwners = 0u;
};
[[nodiscard]] LayoutScopeVerificationTotals ReadLayoutScopeVerificationTotals() noexcept;
void NoteLayoutScopeVerification(bool verified, uint64_t mismatches, uint64_t excludedOwners) noexcept;

// Whether `control`'s latest arrangement did not succeed (LayoutScopeAccess::kArrangementIncomplete).
[[nodiscard]] bool LayoutArrangementIncompleteForTest(const Control& control) noexcept;
// Control::InvalidateMeasure on `control` (the eager invalidation of every ancestor), for a test that needs the same stimulus in
// two worlds.
void InvalidateMeasureForTest(Control& control) noexcept;
// Called, when set, right after a verified pass found mismatches (the Debug warnings before it say where): a test runner
// without per-test bookkeeping fails the test under way there. Returns the previous observer.
using LayoutScopeMismatchObserver = void (*)(uint64_t mismatches) noexcept;
LayoutScopeMismatchObserver SetLayoutScopeMismatchObserverForTest(LayoutScopeMismatchObserver observer) noexcept;

// Negative control: while enabled, a queued measure invalidation stops at its control without being checked, as a wrong
// cutoff would. The oracle and the verification must then see a stale bound.
void SetLayoutCutoffUncheckedForTest(bool enabled) noexcept;
[[nodiscard]] bool LayoutCutoffUncheckedForTest() noexcept;
} // namespace DxUi::Detail
