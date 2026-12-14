#include "Controls.Tests.IntrinsicLayout.h"

#include "Controls.Tests.DxUiTestHelpers.h"
#include "Controls.Tests.PerformanceFixtures.h"
#include "Controls/DxUi.Internal.h"
// Scenarios are never copied. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027)
#include "Embedded.Tests.PerformanceFixtureFx10.h"
#include "Embedded.Tests.PerformanceFixtureFx12.h"
#pragma warning(pop)
#include "GraphicsFixture.h"
#include "Support.Tests.FatalChildren.h"
#include "Support/MeasureCache.Tests.Hooks.h"

#include <DxUi/Failure.h>
#include <DxUi/Typography.h>
#include <atomic>
#include <bit>
#include <chrono>
#include <dwrite_1.h>
#include <exception>
#include <format>
#include <iostream>
#include <limits>
#include <map>
#include <new>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <tuple>

namespace
{
using namespace DxUi;

[[nodiscard]] bool Close(float a, float b) noexcept
{
    return std::abs(a - b) < 0.01f;
}

[[nodiscard]] bool SameBounds(const D2D1_RECT_F& a, const D2D1_RECT_F& b) noexcept
{
    return a.left == b.left && a.top == b.top && a.right == b.right && a.bottom == b.bottom;
}

// Existing identity/RAII/reference traits intentionally delete these implicit operations.
// Preserve aggregate and overload behavior. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027)
class MeasuredProbe final : public Control
{
public:
    DesiredSize desired{.sizeDip = D2D1::SizeF(40.0f, 20.0f)};
    std::function<void()> measureCallback;
    std::function<void()> boundsCallback;
    HRESULT status = S_OK;
    void Paint(ControlHost&) const override
    {
    }

protected:
    HRESULT MeasureOverride(const MeasureContext&, const LayoutConstraints&, DesiredSize& result) const override
    {
        const auto callback = measureCallback;
        const auto hr       = status;
        result              = desired;
        if (callback)
            callback();
        return hr;
    }
    void OnBoundsChanged() noexcept override
    {
        const auto callback = boundsCallback;
        if (callback)
            callback();
    }
};
#pragma warning(pop)

// Keep fatal callback symbols distinct under Release ICF and LTCG.
static std::atomic<unsigned> controlFatalOriginMarker{};
__declspec(noinline) void IntrinsicAllocationThrowOrigin()
{
    controlFatalOriginMarker.store(204u, std::memory_order_relaxed);
    throw std::bad_alloc();
}
[[noreturn]] __declspec(noinline) void IntrinsicCallbackThrowOrigin(const std::runtime_error& error)
{
    controlFatalOriginMarker.store(205u, std::memory_order_relaxed);
    throw error;
}
template <bool Allocation> void IntrinsicMeasureFailureChild()
{
    ControlHost host;
    MeasuredProbe probe;
    if constexpr (Allocation)
        probe.measureCallback = IntrinsicAllocationThrowOrigin;
    else
        probe.measureCallback = []
        {
            const std::runtime_error error("measurement failure");
            IntrinsicCallbackThrowOrigin(error);
        };
    DesiredSize output{};
    (void)probe.Measure({host}, {}, output);
}
[[maybe_unused]] const bool intrinsicFailureChildrenRegistered =
    DxUiFailureTests::RegisterFatalChildCase({L"intrinsic-measure-allocation", "IntrinsicAllocationThrowOrigin", IntrinsicMeasureFailureChild<true>}) &&
    DxUiFailureTests::RegisterFatalChildCase({L"intrinsic-measure-callback", "IntrinsicCallbackThrowOrigin", IntrinsicMeasureFailureChild<false>});

// Existing identity/RAII/reference traits intentionally delete these implicit operations.
// Preserve aggregate and overload behavior. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027)
class FlexDetachProbe final : public Control
{
public:
    std::shared_ptr<const std::function<void()>> onDetach;
    void Paint(ControlHost&) const override
    {
    }

protected:
    void PropagateHost(ControlHost* host) noexcept override
    {
        const auto callback = onDetach;
        const auto lifetime = GetLifetimeToken();
        const bool detached = GetHost() && ! host;
        Control::PropagateHost(host);
        if (detached && ! lifetime.expired() && callback && *callback)
            (*callback)();
    }
};
#pragma warning(pop)

struct VisualCancellationProbeState
{
    size_t prepared                     = 0u;
    size_t cancelled                    = 0u;
    size_t preparationRequests          = 0u;
    bool insideVisualPreparation        = false;
    bool requestDuringVisualPreparation = false;
    std::function<void()> onPrepare;
    std::function<void()> onCancel;
};

void RecordVisualPreparationWake(void* context) noexcept
{
    auto& state = *static_cast<VisualCancellationProbeState*>(context);
    ++state.preparationRequests;
    state.requestDuringVisualPreparation = state.requestDuringVisualPreparation || state.insideVisualPreparation;
}

// Existing identity/RAII/reference traits intentionally delete these implicit operations.
// Preserve aggregate and overload behavior. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027)
class VisualCancellationProbe final : public Control
{
public:
    explicit VisualCancellationProbe(VisualCancellationProbeState& state) : _state(&state)
    {
        EnableVisualContentPreparation();
    }

    void Paint(ControlHost&) const override
    {
    }

protected:
    void PrepareVisualContent(ControlHost&) noexcept override
    {
        // The callback may retire this control; the fixture state outlives its host.
        VisualCancellationProbeState* const state = _state;
        ++state->prepared;
        state->insideVisualPreparation = true;
        auto callback                  = std::move(state->onPrepare);
        state->onPrepare               = {};
        if (callback)
            callback();
        state->insideVisualPreparation = false;
    }

    void CancelVisualContentPreparation() noexcept override
    {
        ++_state->cancelled;
        auto callback    = std::move(_state->onCancel);
        _state->onCancel = {};
        if (callback)
            callback();
    }

private:
    VisualCancellationProbeState* _state;
};
#pragma warning(pop)

[[nodiscard]] FlexChildOptions Fixed(float width, float height)
{
    return {.explicitSizeDip = D2D1::SizeF(width, height), .alignment = LayoutAlignment::Start};
}

void TestIntrinsicMeasurementContainsFailuresAndPreservesOutputs()
{
    ControlHost host;
    Panel unsupported;
    const DesiredSize initial{.sizeDip = D2D1::SizeF(123.0f, 456.0f), .baselineDip = 9.0f, .overflow = true};
    DesiredSize result = initial;
    Require(unsupported.Measure({host}, {}, result) == E_NOTIMPL && result.sizeDip.width == 123.0f && result.baselineDip == 9.0f,
            "legacy custom controls retain their explicit sizing contract and failed measure leaves output unchanged");
    for (const LayoutConstraints constraints : {LayoutConstraints{.minimumDip = D2D1::SizeF(-1.0f, 0.0f)},
                                                LayoutConstraints{.maximumWidthDip = std::numeric_limits<float>::infinity()},
                                                LayoutConstraints{.maximumHeightDip = std::numeric_limits<float>::quiet_NaN()},
                                                LayoutConstraints{.minimumDip = D2D1::SizeF(20.0f, 0.0f), .maximumWidthDip = 10.0f}})
    {
        Require(unsupported.Measure({host}, constraints, result) == E_INVALIDARG && result.sizeDip.height == 456.0f,
                "nonfinite, negative and contradictory constraints fail atomically");
    }
    MeasuredProbe probe;
    probe.desired.baselineDip = 21.0f;
    Require(probe.Measure({host}, {}, result) == E_INVALIDARG && result.sizeDip.width == 123.0f, "invalid custom baselines never publish");
    probe.desired.baselineDip.reset();
    Require(DxUiFailureTests::ExpectFatalChild(L"intrinsic-measure-allocation"), "measurement allocation exception terminates its owned child");
    Require(DxUiFailureTests::ExpectFatalChild(L"intrinsic-measure-callback"), "measurement callback exception terminates its owned child");
    Require(probe.Measure({host}, {}, result) == S_OK, "valid intrinsic measurement succeeds");
    result = initial;
    Label tooLong(std::wstring(kMaxIntrinsicTextUnits + 1u, L'x'));
    Require(tooLong.Measure({host}, {}, result) == HRESULT_FROM_WIN32(ERROR_BUFFER_OVERFLOW) && result.sizeDip.width == 123.0f,
            "UTF16 measurement work is bounded before allocating shaping resources");
}

void TestIntrinsicLeavesShapeUnicodeAndKeepEditorsStable()
{
    ControlHost host;
    Label label(L"Annuler les modifications e\u0301 \U0001F642 العربية");
    DesiredSize unbounded;
    RequireSucceeded(label.Measure({host}, {}, unbounded), "measure combining, supplementary and Arabic text");
    Require(unbounded.sizeDip.width > 50.0f && unbounded.sizeDip.height > 0.0f && unbounded.baselineDip.has_value(),
            "shaped text supplies real metrics and baseline");
    label.SetBounds(D2D1::RectF(400.0f, 500.0f, 401.0f, 501.0f));
    DesiredSize moved;
    RequireSucceeded(label.Measure({host}, {}, moved), "measure with an unrelated previous rectangle");
    Require(Close(unbounded.sizeDip.width, moved.sizeDip.width) && Close(unbounded.sizeDip.height, moved.sizeDip.height),
            "the previous arranged rectangle cannot become intrinsic input");
    label.SetMultiline(true);
    DesiredSize wrapped;
    RequireSucceeded(label.Measure({host}, {.maximumWidthDip = 90.0f}, wrapped), "measure wrapped localized text");
    Require(wrapped.sizeDip.height > unbounded.sizeDip.height && (wrapped.sizeDip.width <= 90.01f || wrapped.overflow),
            "an explicit width wraps text and reports any natural text extent that exceeds it");
    Label indivisible(L"W");
    DesiredSize clippedGlyph;
    RequireSucceeded(indivisible.Measure({host}, {.maximumWidthDip = 1.0f}, clippedGlyph), "measure a glyph wider than available text width");
    Require(clippedGlyph.sizeDip.width > 1.0f && clippedGlyph.overflow,
            "measurement preserves an indivisible glyph and reports overflow instead of truncating");
    const auto revision = label.GetMeasureRevision();
    label.SetTextColor(D2D1::ColorF(D2D1::ColorF::Red));
    Require(label.GetMeasureRevision() == revision, "paint color does not dirty shape");
    label.SetFontRole(FontRole::Title);
    Require(label.GetMeasureRevision() != revision, "font role dirties intrinsic measurement");
    std::array<std::unique_ptr<Control>, 3> editors{std::make_unique<TextField>(L"1"), std::make_unique<ComboBox>(), std::make_unique<NumericStepper>()};
    for (const auto& owned : editors)
    {
        Control* const editor = owned.get();
        DesiredSize before;
        const LayoutConstraints constraints{.minimumDip = D2D1::SizeF(180.0f, 0.0f)};
        RequireSucceeded(editor->Measure({host}, constraints, before), "stable editor measurement");
        if (auto* text = dynamic_cast<TextField*>(editor))
            text->SetText(L"a very long draft that scrolls within the editor");
        else if (auto* combo = dynamic_cast<ComboBox*>(editor))
            combo->SetText(L"a very long selected value");
        else if (auto* stepper = dynamic_cast<NumericStepper*>(editor))
            stepper->SetValue(98765.0);
        DesiredSize after;
        RequireSucceeded(editor->Measure({host}, constraints, after), "changed editor value measurement");
        Require(Close(before.sizeDip.width, 180.0f) && Close(before.sizeDip.width, after.sizeDip.width) && Close(before.sizeDip.height, after.sizeDip.height),
                "editor values and drafts preserve caller-supplied preferred width");
    }
    Toggle toggle;
    toggle.SetStateLabels(L"Non", L"Activé pour tous les fichiers");
    DesiredSize off;
    DesiredSize on;
    RequireSucceeded(toggle.Measure({host}, {}, off), "measure both toggle labels");
    const auto toggleRevision = toggle.GetMeasureRevision();
    toggle.SetChecked(true);
    RequireSucceeded(toggle.Measure({host}, {}, on), "measure checked toggle");
    Require(Close(off.sizeDip.width, on.sizeDip.width) && toggle.GetMeasureRevision() == toggleRevision, "toggle state cannot resize the row");
    Checkbox checkbox(L"Une légende qui doit être mesurée et repliée sur plusieurs lignes");
    checkbox.SetMultiline(true);
    DesiredSize checkboxSize;
    RequireSucceeded(checkbox.Measure({host}, {.maximumWidthDip = 140.0f}, checkboxSize), "measure wrapping checkbox chrome");
    Require(checkboxSize.sizeDip.height > 32.0f && checkboxSize.sizeDip.width >= 36.0f && (checkboxSize.sizeDip.width <= 140.01f || checkboxSize.overflow),
            "checkbox measurement reserves its indicator and vertical padding and reports excess natural width");
}

void TestLabelTypographyCharacterSpacingUsesRequestedTotal()
{
    ControlHost host;
    Label baseline(L"MMMM");
    Label spaced(L"MMMM");
    const LabelTypography unspaced{.fontSizeDip = 16.0f, .fontWeight = DWRITE_FONT_WEIGHT_NORMAL, .characterSpacingDip = 0.0f};
    auto tracked                = unspaced;
    tracked.characterSpacingDip = 1.5f;
    Require(baseline.SetTypographyOverride(unspaced) == S_OK && spaced.SetTypographyOverride(tracked) == S_OK,
            "labels accept matching font metrics with explicit tracking");
    DesiredSize baselineSize;
    DesiredSize spacedSize;
    RequireSucceeded(baseline.Measure({host}, {}, baselineSize), "measure untracked typography baseline");
    RequireSucceeded(spaced.Measure({host}, {}, spacedSize), "measure tracked typography");
    const float increase = spacedSize.sizeDip.width - baselineSize.sizeDip.width;
    Require(increase > 5.8f && increase < 6.2f, "characterSpacingDip is the total 1.5 DIP per character across four glyphs, not 3 DIP per glyph");
    const auto normalized = spaced.GetTypographyOverride();
    Require(normalized && normalized->characterSpacingDip == 1.5f, "published character spacing uses the normalized public value");
    tracked.characterSpacingDip = 1.5001f;
    Require(spaced.SetTypographyOverride(tracked) == S_FALSE && spaced.GetTypographyOverride() == normalized,
            "spacing values within one 1/64-DIP bucket publish idempotently");
}

void TestLabelZeroSpacingOverrideMatchesDefaultLayout()
{
    std::exception_ptr fixtureFailure;
    std::jthread fixture([&]
    {
        // Runner assertions cross this thread-entry boundary; relay named failures after joining.
        try
        {
            const auto apartment = wil::CoInitializeEx(COINIT_APARTMENTTHREADED);
            DxUi::TestSupport::ScopedWindowActivationBlocker blocker;
            Require(blocker.Start(), "the Label WARP fixture cannot activate or focus desktop windows");
            AttachedHostWindow window(WindowHost::PresentationMode::HwndSwapChain, true);
            auto& host             = window.Host();
            auto theme             = host.GetTheme();
            theme.reducedMotion    = true;
            theme.text             = D2D1::ColorF(D2D1::ColorF::Black);
            theme.windowBackground = D2D1::ColorF(D2D1::ColorF::White);
            host.SetTheme(theme);
            const Typography::Spec body = Typography::GetSpec(FontRole::Body);
            const LabelTypography exactDefault{body.sizeDip, body.weight, 0.0f};
            auto* format = host.GetTextFormat(
                FontRole::Body, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false, DWRITE_READING_DIRECTION_LEFT_TO_RIGHT);
            Require(format != nullptr && host.GetWriteFactory() != nullptr, "default Body format and DirectWrite factory are available");
            constexpr std::wstring_view oracleText = L"Default spacing";
            wil::com_ptr<IDWriteTextLayout> oracle;
            RequireSucceeded(
                host.GetWriteFactory()->CreateTextLayout(oracleText.data(), static_cast<UINT32>(oracleText.size()), format, 240.0f, 64.0f, oracle.put()),
                "create a layout without applying character spacing");
            wil::com_ptr<IDWriteTextLayout1> oracle1;
            RequireSucceeded(oracle->QueryInterface(IID_PPV_ARGS(oracle1.put())), "default text layout exposes spacing inspection");
            const auto requireDefaultSpacingAt = [&](UINT32 position)
            {
                float leading = -1.0f, trailing = -1.0f, minimumAdvance = -1.0f;
                DWRITE_TEXT_RANGE spacingRange{};
                RequireSucceeded(oracle1->GetCharacterSpacing(position, &leading, &trailing, &minimumAdvance, &spacingRange),
                                 "query DirectWrite default character spacing");
                Require(leading == 0.0f && trailing == 0.0f && minimumAdvance == 0.0f, "a new layout reports zero spacing");
                Require(spacingRange.startPosition <= position && position - spacingRange.startPosition < spacingRange.length,
                        "the returned formatting range covers the queried source position");
            };
            requireDefaultSpacingAt(0u);
            requireDefaultSpacingAt(static_cast<UINT32>(oracleText.size() - 1u));

            Label measuredDefault{std::wstring(oracleText)};
            Label measuredOverride{std::wstring(oracleText)};
            measuredDefault.SetMultiline(true);
            measuredOverride.SetMultiline(true);
            measuredDefault.SetFlowDirection(FlowDirection::RightToLeft);
            measuredOverride.SetFlowDirection(FlowDirection::RightToLeft);
            Require(measuredOverride.SetTypographyOverride(exactDefault) == S_OK, "exact default typography override is accepted");
            DesiredSize defaultSize, overrideSize;
            const LayoutConstraints measureBounds{.maximumWidthDip = 110.0f};
            RequireSucceeded(measuredDefault.Measure({host}, measureBounds, defaultSize), "measure the default-role RTL caption");
            RequireSucceeded(measuredOverride.Measure({host}, measureBounds, overrideSize), "measure the exact-default RTL override");
            Require(Close(defaultSize.sizeDip.width, overrideSize.sizeDip.width) && Close(defaultSize.sizeDip.height, overrideSize.sizeDip.height),
                    "skipping an explicit zero-spacing mutation preserves default wrapped RTL metrics");
            Require(defaultSize.baselineDip && overrideSize.baselineDip && Close(defaultSize.baselineDip.value(), overrideSize.baselineDip.value()),
                    "explicit default typography retains the shaped first-line baseline");
            measuredDefault.SetText(L"one two three four     ");
            measuredOverride.SetText(L"one two three four     ");
            RequireSucceeded(measuredDefault.Measure({host}, measureBounds, defaultSize), "measure wrapped default trailing whitespace");
            RequireSucceeded(measuredOverride.Measure({host}, measureBounds, overrideSize), "measure wrapped override trailing whitespace");
            Require(Close(defaultSize.sizeDip.width, overrideSize.sizeDip.width) && defaultSize.overflow == overrideSize.overflow,
                    "wrapped typography overrides measure ink rather than hanging trailing spaces");

            auto root   = std::make_unique<Panel>();
            auto* label = root->AddChild<Label>();
            label->SetBounds(D2D1::RectF(24.0f, 20.0f, 284.0f, 132.0f));
            host.SetRoot(std::move(root));
            ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE);
            const auto capture = [&]
            {
                host.Invalidate();
                WindowHostBitmapCapture pixels;
                Require(host.DebugCaptureBitmap(pixels), "capture the Label without desktop activation");
                return pixels;
            };
            const auto requireSamePixels = [](const WindowHostBitmapCapture& left, const WindowHostBitmapCapture& right, const char* reason)
            {
                Require(left.widthPx == right.widthPx && left.heightPx == right.heightPx && left.bgraPixels.size() == right.bgraPixels.size() &&
                            std::equal(left.bgraPixels.begin(), left.bgraPixels.end(), right.bgraPixels.begin()),
                        reason);
            };
            const auto requireDefaultParity = [&](std::wstring text, bool multiline, FlowDirection direction, wchar_t mnemonic)
            {
                label->SetText(std::move(text));
                label->SetMultiline(multiline);
                label->SetFlowDirection(direction);
                label->SetMnemonic(mnemonic);
                Require(label->SetTypographyOverride(exactDefault) == S_OK, "zero-spacing exact-default override is applied");
                const auto overridden = capture();
                Require(label->SetTypographyOverride(std::nullopt) == S_OK, "restore the plain role-default rendering path");
                const auto roleDefault = capture();
                requireSamePixels(overridden, roleDefault, "exact-default zero-spacing override is byte-identical to the role-default pixels");
                return overridden;
            };

            static_cast<void>(requireDefaultParity(L"Default caption 123", false, FlowDirection::LeftToRight, L'\0'));
            static_cast<void>(requireDefaultParity(L"RTL wrapped caption with synthetic text שלום", true, FlowDirection::RightToLeft, L'\0'));
            const auto zeroMnemonic = requireDefaultParity(L"Save &As", false, FlowDirection::LeftToRight, L'A');
            label->SetText(L"Alpha Beta");
            Require(label->SetTypographyOverride(exactDefault) == S_OK, "enable one unchanged typography override for mnemonic transitions");
            label->SetMnemonic(L'A');
            const auto mnemonicA           = capture();
            const auto preparedLayoutCount = testMnemonicLayoutCreations;
            static_cast<void>(capture());
            Require(testMnemonicLayoutCreations == preparedLayoutCount, "warm override label paint creates no mnemonic layout");
            label->SetMnemonic(L'B');
            const auto mnemonicB     = capture();
            const auto invalidations = host.DebugGetInvalidateCount();
            label->SetMnemonic(L'b');
            Require(host.DebugGetInvalidateCount() == invalidations, "an equivalent normalized mnemonic is a no-op");
            label->SetMnemonic(L'\0');
            const auto mnemonicNone = capture();
            Require(mnemonicA.bgraPixels != mnemonicB.bgraPixels && mnemonicA.bgraPixels != mnemonicNone.bgraPixels &&
                        mnemonicB.bgraPixels != mnemonicNone.bgraPixels,
                    "one typography override refreshes the actual underline for A, B and no mnemonic");
            auto* referenceFormat = host.GetTextFormat(
                FontRole::Body, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false, DWRITE_READING_DIRECTION_LEFT_TO_RIGHT);
            wil::com_ptr<IDWriteTextLayout> reference;
            Require(referenceFormat && host.GetWriteFactory(), "mnemonic pixel oracle has a DirectWrite format and factory");
            RequireSucceeded(host.GetWriteFactory()->CreateTextLayout(L"Alpha Beta", 10u, referenceFormat, 260.f, 112.f, reference.put()),
                             "create independent mnemonic hit-test geometry");
            const auto changedAtGlyph = [&](const WindowHostBitmapCapture& underlined, UINT32 index)
            {
                FLOAT localX{}, localY{};
                DWRITE_HIT_TEST_METRICS hit{};
                RequireSucceeded(reference->HitTestTextPosition(index, FALSE, &localX, &localY, &hit), "resolve independent mnemonic glyph bounds");
                const auto left  = static_cast<UINT>(std::max(0.f, host.DipsToPixels(24.f + hit.left - 2.f)));
                const auto right = std::min(underlined.widthPx, static_cast<UINT>(host.DipsToPixels(24.f + hit.left + hit.width + 2.f)));
                for (UINT y = 0u; y < underlined.heightPx; ++y)
                    for (UINT x = left; x < right; ++x)
                    {
                        const auto offset = (static_cast<size_t>(y) * underlined.widthPx + x) * 4u;
                        if (! std::equal(
                                underlined.bgraPixels.data() + offset, underlined.bgraPixels.data() + offset + 4u, mnemonicNone.bgraPixels.data() + offset))
                            return true;
                    }
                return false;
            };
            Require(changedAtGlyph(mnemonicA, 0u) && changedAtGlyph(mnemonicB, 6u),
                    "A and B underlines change pixels in their independently hit-tested glyph columns");
            Require(label->SetTypographyOverride(std::nullopt) == S_OK, "compare mnemonic transitions with the role-default oracle");
            label->SetMnemonic(L'A');
            requireSamePixels(mnemonicA, capture(), "prepared override A matches role-default text rendering");
            const auto defaultLayoutCount = testMnemonicLayoutCreations;
            static_cast<void>(capture());
            Require(testMnemonicLayoutCreations == defaultLayoutCount, "warm default label mnemonic paint creates no layout");
            label->SetMnemonic(L'B');
            requireSamePixels(mnemonicB, capture(), "prepared override B matches role-default text rendering");
            label->SetMnemonic(L'\0');
            requireSamePixels(mnemonicNone, capture(), "prepared override with no mnemonic matches the default renderer");
            label->SetText(L"Save &As");
            label->SetMnemonic(L'\0');
            Require(label->SetTypographyOverride(exactDefault) == S_OK, "zero-spacing baseline is restored");
            const auto zeroSpacing      = capture();
            auto tracked                = exactDefault;
            tracked.characterSpacingDip = 1.5f;
            Require(label->SetTypographyOverride(tracked) == S_OK, "nonzero tracking override is accepted");
            const auto trackedPixels = capture();
            Require(zeroMnemonic.bgraPixels != trackedPixels.bgraPixels && zeroSpacing.bgraPixels != trackedPixels.bgraPixels,
                    "nonzero tracking remains visible and does not take the zero-spacing case");
        }
        catch (const std::bad_alloc&)
        {
            DxUi::Failure::FailAllocation();
        }
        catch (const std::exception&)
        {
            fixtureFailure = std::current_exception();
        }
    });
    const DWORD completion = WaitForDxUiEventWithSentMessagesUntil(fixture.native_handle(), GetTickCount64() + 30000u);
    fixture.join();
    if (fixtureFailure)
        std::rethrow_exception(fixtureFailure);
    Require(completion == WAIT_OBJECT_0, "the isolated Label fixture finishes with STA COM and HWND cleanup");
}

void TestButtonContentFontSizeDefaultsValidationAndNormalization()
{
    Button button(L"Apply");
    const auto initial = button.GetMeasureRevision();
    Require(! button.GetContentFontSizeDip() && button.SetContentFontSizeDip(std::nullopt) == S_FALSE && button.GetMeasureRevision() == initial,
            "button content inherits its existing role size by default without invalidating layout");
    Require(button.SetContentFontSizeDip(14.0001f) == S_OK && button.GetContentFontSizeDip() == 14.0f,
            "button content sizes normalize to one sixty-fourth DIP");
    const auto changed = button.GetMeasureRevision();
    Require(changed != initial && button.SetContentFontSizeDip(14.0002f) == S_FALSE && button.GetMeasureRevision() == changed,
            "an equivalent normalized size is idempotent for intrinsic layout");
    for (const float invalid :
         {-1.0f, 0.0f, 5.99f, 96.01f, std::numeric_limits<float>::infinity(), -std::numeric_limits<float>::infinity(), std::numeric_limits<float>::quiet_NaN()})
        Require(button.SetContentFontSizeDip(invalid) == E_INVALIDARG && button.GetContentFontSizeDip() == 14.0f && button.GetMeasureRevision() == changed,
                "invalid content sizes leave the current size and measure epoch unchanged");
    Require(button.SetContentFontSizeDip(6.0f) == S_OK && button.GetContentFontSizeDip() == 6.0f && button.SetContentFontSizeDip(96.0f) == S_OK &&
                button.GetContentFontSizeDip() == 96.0f,
            "the closed supported size interval accepts both endpoints");
    Require(button.SetContentFontSizeDip(std::nullopt) == S_OK && ! button.GetContentFontSizeDip() && button.SetContentFontSizeDip(std::nullopt) == S_FALSE,
            "clearing the override restores the inherited role size idempotently");
}

void TestButtonContentFontSizeShapesIntrinsicVariants()
{
    ControlHost host;
    for (const auto variant : {ButtonVariant::Standard,
                               ButtonVariant::DropDown,
                               ButtonVariant::Selector,
                               ButtonVariant::Split,
                               ButtonVariant::Hyperlink,
                               ButtonVariant::IconOnly,
                               ButtonVariant::Disclosure,
                               ButtonVariant::Repeat})
    {
        Button button(L"MMMMMMMM");
        button.SetVariant(variant);
        DesiredSize original;
        RequireSucceeded(button.Measure({host}, {}, original), "measure inherited button content");
        const bool icon       = variant == ButtonVariant::IconOnly || variant == ButtonVariant::Disclosure;
        const float requested = icon ? 18.0f : 14.0f;
        Require(button.SetContentFontSizeDip(requested) == S_OK, "override button content size");
        const FontRole role =
            icon ? (host.HasFluentIconFont() ? FontRole::Icon : (variant == ButtonVariant::IconOnly ? FontRole::Body : FontRole::Small)) : FontRole::Body;
        auto* const base = host.GetTextFormat(role);
        Require(base != nullptr, "host retains the original role format");
        const auto baseSize = base->GetFontSize();
        // A native layout changes only the original role's glyph size; it independently verifies
        // Button's configured-format selection and baseline without relying on another control's optional baseline.
        const DWRITE_TEXT_RANGE range{0u, static_cast<UINT32>(button.GetText().size())};
        wil::com_ptr<IDWriteTextLayout> reference;
        RequireSucceeded(
            host.GetWriteFactory()->CreateTextLayout(
                button.GetText().data(), range.length, base, (std::numeric_limits<float>::max)(), (std::numeric_limits<float>::max)(), reference.put()),
            "create an independent native layout with the unchanged role family and weight");
        RequireSucceeded(reference->SetFontSize(requested, range), "shape native glyphs at the requested size");
        DWRITE_TEXT_METRICS text{};
        DWRITE_LINE_METRICS line{};
        UINT32 lineCount = 0u;
        RequireSucceeded(reference->GetMetrics(&text), "measure independent requested glyph geometry");
        RequireSucceeded(reference->GetLineMetrics(&line, 1u, &lineCount), "measure the independent first-line baseline");
        Require(lineCount == 1u, "the single-line native reference has exactly one baseline");
        DesiredSize sized;
        RequireSucceeded(button.Measure({host}, {}, sized), "measure requested button content");
        float horizontal = icon ? 16.0f : 24.0f;
        if (variant == ButtonVariant::DropDown)
            horizontal += kButtonDropDownChevronWidthDip;
        else if (variant == ButtonVariant::Selector)
            horizontal += kButtonSelectorChevronWidthDip;
        else if (variant == ButtonVariant::Split)
            horizontal += kButtonSplitDropDownSegmentDip;
        Require(Close(sized.sizeDip.width, std::max(icon ? 32.0f : 0.0f, text.widthIncludingTrailingWhitespace + horizontal)) &&
                    Close(sized.sizeDip.height, std::max(32.0f, text.height + 16.0f)) && sized.baselineDip &&
                    Close(sized.baselineDip.value(), line.baseline + 8.0f),
                "every button variant measures the requested glyph size with its unchanged chrome and baseline padding");
        Require(base->GetFontSize() == baseSize, "a per-control size never mutates the host's role format");
        Require(button.SetContentFontSizeDip(std::nullopt) == S_OK, "restore role defaults");
        DesiredSize restored;
        RequireSucceeded(button.Measure({host}, {}, restored), "remeasure restored role defaults");
        Require(Close(original.sizeDip.width, restored.sizeDip.width) && Close(original.sizeDip.height, restored.sizeDip.height),
                "null preserves exact default intrinsic metrics for every variant");
    }
    Button multiline(L"A translated caption that needs several measured lines at this width");
    multiline.SetMultiline(true);
    DesiredSize compactCaption, expandedCaption;
    RequireSucceeded(multiline.SetContentFontSizeDip(14.0f), "size wrapped button text");
    RequireSucceeded(multiline.Measure({host}, {.maximumWidthDip = 180.0f}, compactCaption), "measure wrapped 14-DIP caption");
    RequireSucceeded(multiline.SetContentFontSizeDip(28.0f), "enlarge wrapped caption");
    RequireSucceeded(multiline.Measure({host}, {.maximumWidthDip = 180.0f}, expandedCaption), "measure wrapped enlarged caption");
    Require(expandedCaption.sizeDip.height > compactCaption.sizeDip.height && (expandedCaption.sizeDip.width <= 180.01f || expandedCaption.overflow),
            "wrapped measurement uses the same requested font size and preserves truthful overflow");
}

void TestButtonContentFontSizeNativeGlyphPaintCacheAndGeneration()
{
    // A prior headless measure can initialize a hardware bucket for the runner thread. WARP ownership
    // cannot replace a live graphics bucket, so keep this fixture on its own STA regardless of suite order.
    std::jthread fixture([]
    {
        const auto apartment = wil::CoInitializeEx(COINIT_APARTMENTTHREADED);
        DxUi::TestSupport::ScopedWindowActivationBlocker blocker;
        Require(blocker.Start(), "the WARP fixture thread cannot activate or focus desktop windows");
        AttachedHostWindow window(WindowHost::PresentationMode::HwndSwapChain, true);
        auto& host             = window.Host();
        auto theme             = host.GetTheme();
        theme.reducedMotion    = true;
        theme.text             = D2D1::ColorF(D2D1::ColorF::Black);
        theme.windowBackground = theme.buttonFill = theme.buttonHotFill = theme.buttonPressedFill = theme.buttonBorder = D2D1::ColorF(D2D1::ColorF::White);
        host.SetTheme(theme);
        auto root    = std::make_unique<Panel>();
        auto* button = root->AddChild<Button>(L"MMMMMMMM");
        button->SetBounds(D2D1::RectF(20.0f, 20.0f, 220.0f, 100.0f));
        host.SetRoot(std::move(root));
        ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE);
        const auto capture = [&]
        {
            host.Invalidate();
            WindowHostBitmapCapture pixels;
            Require(host.DebugCaptureBitmap(pixels), "capture offscreen WARP button glyphs without desktop activation");
            return pixels;
        };
        // This fixture needs the glyph's ink bounds inside a border-free white button interior;
        // alpha/full-image comparison helpers deliberately measure a different property. Include antialiased
        // edge coverage: a thin Fluent icon stem centered between pixel columns can have no RGB<80 pixels.
        const auto ink = [&](const WindowHostBitmapCapture& pixels)
        {
            const auto bounds = button->GetBounds();
            const UINT left   = static_cast<UINT>(std::ceil(host.DipsToPixels(bounds.left + 4.0f)));
            const UINT right  = std::min(pixels.widthPx, static_cast<UINT>(std::floor(host.DipsToPixels(bounds.right - 4.0f))));
            const UINT top    = static_cast<UINT>(std::ceil(host.DipsToPixels(bounds.top + 4.0f)));
            const UINT bottom = std::min(pixels.heightPx, static_cast<UINT>(std::floor(host.DipsToPixels(bounds.bottom - 4.0f))));
            UINT minX = right, minY = bottom, maxX = left, maxY = top;
            bool found = false;
            for (UINT y = top; y < bottom; ++y)
                for (UINT x = left; x < right; ++x)
                {
                    const auto at = (static_cast<size_t>(y) * pixels.widthPx + x) * 4u;
                    if (pixels.bgraPixels[at] < 224u && pixels.bgraPixels[at + 1u] < 224u && pixels.bgraPixels[at + 2u] < 224u)
                    {
                        minX  = std::min(minX, x);
                        minY  = std::min(minY, y);
                        maxX  = std::max(maxX, x);
                        maxY  = std::max(maxY, y);
                        found = true;
                    }
                }
            Require(found, "button capture contains actual shaped glyph pixels");
            return D2D1::SizeF(static_cast<float>(maxX - minX + 1u), static_cast<float>(maxY - minY + 1u));
        };
        const auto inherited = ink(capture());
        RequireSucceeded(button->SetContentFontSizeDip(14.0f), "paint exact chrome label size");
        const auto normal = ink(capture());
        Require(normal.width > inherited.width, "14-DIP paint grows actual glyph geometry above the inherited 13-DIP role");
        RequireSucceeded(button->SetContentFontSizeDip(28.0f), "paint doubled chrome label size");
        const auto doubled = ink(capture());
        Require(doubled.width > normal.width * 1.8f && doubled.height > normal.height * 1.7f,
                "paint uses the requested content size rather than only enlarging intrinsic bounds");
        RequireSucceeded(button->SetContentFontSizeDip(std::nullopt), "restore native role default");
        const auto restored = ink(capture());
        Require(Close(restored.width, inherited.width) && Close(restored.height, inherited.height), "clearing the size restores native default glyph geometry");

        button->SetVariant(ButtonVariant::IconOnly);
        button->SetText(host.HasFluentIconFont() ? L"\uE710" : L"+");
        const auto originalIcon = ink(capture());
        RequireSucceeded(button->SetContentFontSizeDip(18.0f), "paint 18-DIP line icon");
        const auto sizedIcon = ink(capture());
        Require(sizedIcon.width > originalIcon.width + 1.0f && sizedIcon.height > originalIcon.height + 1.0f,
                "IconOnly scales actual Fluent or fallback glyphs using its retained host family");
        const auto cacheCount = host.DebugGetConfiguredTextFormatCount();
        for (unsigned repeat = 0u; repeat < 8u; ++repeat)
            static_cast<void>(capture());
        Require(host.DebugGetConfiguredTextFormatCount() == cacheCount, "repeated painting reuses configured formats without per-frame format growth");
        const auto generation = host.GetResourceGeneration();
        host.DebugSimulateDeviceLoss();
        const auto recreated = ink(capture());
        Require(host.GetResourceGeneration() != generation && Close(recreated.width, sizedIcon.width) && Close(recreated.height, sizedIcon.height) &&
                    button->GetContentFontSizeDip() == 18.0f && host.DebugGetConfiguredTextFormatCount() == cacheCount,
                "device-generation replacement preserves requested glyph geometry and device-independent format cache identity");

        button->SetVariant(ButtonVariant::DropDown);
        button->SetText(L"Apply");
        RequireSucceeded(button->SetContentFontSizeDip(std::nullopt), "restore native drop-down baseline");
        const auto before = capture();
        RequireSucceeded(button->SetContentFontSizeDip(28.0f), "enlarge only the drop-down's caller content");
        const auto after   = capture();
        const auto chevron = ComputeButtonChromeLayout(button->GetBounds(), ButtonVariant::DropDown).chevronRect;
        for (UINT y = static_cast<UINT>(host.DipsToPixels(chevron.top)); y < static_cast<UINT>(host.DipsToPixels(chevron.bottom)); ++y)
            for (UINT x = static_cast<UINT>(host.DipsToPixels(chevron.left)); x < static_cast<UINT>(host.DipsToPixels(chevron.right)); ++x)
            {
                const auto at = (static_cast<size_t>(y) * before.widthPx + x) * 4u;
                Require(std::equal(before.bgraPixels.data() + at, before.bgraPixels.data() + at + 4u, after.bgraPixels.data() + at),
                        "internal drop-down chevron keeps its original pixel geometry when the caption size changes");
            }
    });
    Require(WaitForDxUiEventWithSentMessagesUntil(fixture.native_handle(), GetTickCount64() + 30000u) == WAIT_OBJECT_0,
            "the isolated WARP fixture finishes including owner-thread COM and HWND cleanup");
    fixture.join();
}

void TestButtonPreparedIconTextLayoutMatchesDrawTextW()
{
    std::jthread fixture([]
    {
        const auto apartment = wil::CoInitializeEx(COINIT_APARTMENTTHREADED);
        DxUi::TestSupport::ScopedWindowActivationBlocker blocker;
        Require(blocker.Start(), "the prepared-layout WARP fixture cannot activate or focus desktop windows");
        AttachedHostWindow window(WindowHost::PresentationMode::HwndSwapChain, true);
        auto& host   = window.Host();
        auto root    = std::make_unique<Panel>();
        auto* button = root->AddChild<Button>(L"\uE8DD");
        auto* toggle = root->AddChild<Toggle>(L"\uE8DD");
        auto* radio  = root->AddChild<RadioButton>(L"\uE8DD");
        button->SetVariant(ButtonVariant::IconOnly);
        button->SetBounds(D2D1::RectF(32.25f, 28.5f, 132.25f, 128.5f));
        toggle->SetVariant(ButtonVariant::IconOnly);
        toggle->SetBounds(D2D1::RectF(152.25f, 28.5f, 252.25f, 128.5f));
        radio->SetVariant(ButtonVariant::IconOnly);
        radio->SetBounds(D2D1::RectF(272.25f, 28.5f, 372.25f, 128.5f));
        host.SetRoot(std::move(root));
        // The state changes below (hover, enabled, pressed, contrast) move the Button family's motion fields (W5.4), so each
        // capture of one parity check samples them at one instant: the host's animation clock holds still.
        const uint64_t testClockMs = GetTickCount64();
        host.DebugSetAnimationClockForTest(testClockMs);
        host.DebugSetAnimationClockOwnsWakesForTest(true);
        ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE);
        std::cout << "prepared icon layout host font role=" << (host.HasFluentIconFont() ? "Icon" : "Body")
                  << "; glyph fallback is resolved by DirectWrite and has no per-glyph face query in this SDK\n";

        const auto capture = [&]
        {
            host.Invalidate();
            WindowHostBitmapCapture pixels;
            Require(host.DebugCaptureBitmap(pixels), "capture a no-activation prepared-layout frame");
            return pixels;
        };
        const auto requireSamePixels = [](const WindowHostBitmapCapture& left, const WindowHostBitmapCapture& right, const char* reason)
        {
            Require(left.widthPx == right.widthPx && left.heightPx == right.heightPx && left.bgraPixels.size() == right.bgraPixels.size() &&
                        std::equal(left.bgraPixels.begin(), left.bgraPixels.end(), right.bgraPixels.begin()),
                    reason);
        };
        const auto requireFallbackParity = [&](const char* stage = "glyph or visual-state change")
        {
            const uint64_t paintsBefore        = button->DebugGetPreparedIconTextLayoutPaintCount();
            const auto prepared                = capture();
            const uint64_t builds              = button->DebugGetPreparedIconTextLayoutBuildCount();
            const uint64_t paintsAfterPrepared = button->DebugGetPreparedIconTextLayoutPaintCount();
            if (paintsAfterPrepared <= paintsBefore)
                std::cerr << "prepared icon draw missing at " << stage << ": paints before=" << paintsBefore << " after=" << paintsAfterPrepared
                          << " builds=" << builds << " factory lookups=" << button->DebugGetPreparedIconTextLayoutFactoryLookupCount() << '\n';
            Require(paintsAfterPrepared > paintsBefore, "the prepared capture actually draws its retained DirectWrite layout");
            button->DebugSetPreparedIconTextLayoutDisabledForTest(true);
            const auto fallback = capture();
            button->DebugSetPreparedIconTextLayoutDisabledForTest(false);
            const auto restored = capture();
            requireSamePixels(prepared, fallback, "prepared DrawTextLayout output is byte-identical to the DrawTextW fallback");
            requireSamePixels(prepared, restored, "restoring the prepared path preserves every captured BGRA byte");
            Require(button->DebugGetPreparedIconTextLayoutBuildCount() == builds, "warm prepared-layout paints do not rebuild DirectWrite layouts");
            Require(button->DebugGetPreparedIconTextLayoutPaintCount() > paintsAfterPrepared, "restoring the optimized path paints the retained layout again");
        };

        RequireSucceeded(button->SetContentFontSizeDip(12.0f), "cover a 12-DIP IconOnly content size");
        static_cast<void>(capture());
        Require(button->DebugGetPreparedIconTextLayoutBuildCount() == 1u, "the owner preparation pass builds one layout before the first optimized paint");
        Require(button->DebugGetPreparedIconTextLayoutFactoryLookupCount() > 0u, "cold icon-layout preparation reaches the DirectWrite factory path");
        Require(toggle->DebugGetPreparedIconTextLayoutBuildCount() == 0u, "a Toggle with its distinct Paint path does not retain an unused Button layout");
        Require(radio->DebugGetPreparedIconTextLayoutBuildCount() == 0u, "a RadioButton with its distinct Paint path does not retain an unused Button layout");
        const uint64_t factoryLookupsBeforeSizeChange = button->DebugGetPreparedIconTextLayoutFactoryLookupCount();
        RequireSucceeded(button->SetContentFontSizeDip(18.0f), "use the same explicit content size as the app's icon buttons");
        requireFallbackParity("18-DIP content-size change");
        Require(button->DebugGetPreparedIconTextLayoutBuildCount() == 2u, "changing from 12 to 18 DIP prepares the new layout once");
        Require(button->DebugGetPreparedIconTextLayoutFactoryLookupCount() == factoryLookupsBeforeSizeChange + 1u,
                "a changed content-size key takes the DirectWrite factory path once");

        // Eviction by last use (W2.8) keeps the format a frame draws with: the icon's layout keeps its held format identity
        // and is neither rebuilt nor looked up again, while the formats no frame used leave the over-bound map.
        for (size_t key = 0u; host.DebugGetConfiguredTextFormatCount() <= ControlHost::kConfiguredTextFormatCacheLimit; ++key)
            static_cast<void>(host.GetTextFormat(FontRole::Body,
                                                 6.0f + static_cast<float>(key % 160u) * 0.5f,
                                                 static_cast<DWRITE_FONT_WEIGHT>(key < 160u ? 400u : 700u),
                                                 DWRITE_TEXT_ALIGNMENT_LEADING,
                                                 DWRITE_PARAGRAPH_ALIGNMENT_NEAR,
                                                 false));
        Require(host.DebugGetConfiguredTextFormatCount() > ControlHost::kConfiguredTextFormatCacheLimit,
                "distinct host text-format configurations overflow the bounded cache before the next paint");
        const uint64_t buildsBeforeFormatTrim         = button->DebugGetPreparedIconTextLayoutBuildCount();
        const uint64_t factoryLookupsBeforeFormatTrim = button->DebugGetPreparedIconTextLayoutFactoryLookupCount();
        requireFallbackParity("configured-format cache eviction"); // three frames: the third trims what neither of the last two used
        Require(host.DebugGetConfiguredTextFormatCount() <= ControlHost::kConfiguredTextFormatCacheLimit,
                "the third paint evicts the configured formats no frame used");
        Require(button->DebugGetPreparedIconTextLayoutBuildCount() == buildsBeforeFormatTrim,
                "W2.8: format-cache eviction keeps the format in use, so the icon layout is not rebuilt");
        Require(button->DebugGetPreparedIconTextLayoutFactoryLookupCount() == factoryLookupsBeforeFormatTrim,
                "W2.8: format-cache eviction takes no DirectWrite factory path for the icon");
        const uint64_t warmFactoryLookups = button->DebugGetPreparedIconTextLayoutFactoryLookupCount();
        const uint64_t warmLayoutBuilds   = button->DebugGetPreparedIconTextLayoutBuildCount();
        static_cast<void>(capture());
        Require(button->DebugGetPreparedIconTextLayoutFactoryLookupCount() == warmFactoryLookups &&
                    button->DebugGetPreparedIconTextLayoutBuildCount() == warmLayoutBuilds,
                "a stable prepared-layout key skips factory lookup and layout creation on a warm owner pass");

        // Scalar BMP Fluent glyphs, ordinary body fallback, a supplementary scalar, and RTL all keep the
        // same format, layout options, and original brush while changing only the prepared layout resource.
        const std::array<std::wstring, 5> glyphs{L"\uE8DD", L"\uE921", L"\u4E2D", L"\U0001F600", L"+"};
        for (const auto& glyph : glyphs)
        {
            button->SetText(glyph);
            for (const auto flow : {FlowDirection::LeftToRight, FlowDirection::RightToLeft})
            {
                button->SetFlowDirection(flow);
                requireFallbackParity();
            }
        }

        // Current Button paint has dynamic foreground and state. These changes must reuse the same layout and
        // retain exact equality with the original DrawTextW path.
        button->SetFlowDirection(FlowDirection::LeftToRight);
        button->SetText(L"\uE8DD");
        const uint64_t beforeStateKey = button->DebugGetPreparedIconTextLayoutBuildCount();
        requireFallbackParity();
        Require(button->DebugGetPreparedIconTextLayoutBuildCount() == beforeStateKey + 1u,
                "restoring the glyph and flow prepares their new key before state-only reuse checks");
        const uint64_t stateReuseBuilds = button->DebugGetPreparedIconTextLayoutBuildCount();
        const D2D1_RECT_F hoverBounds   = button->GetBounds();
        const auto hoverX               = static_cast<SHORT>(host.DipsToPixels((hoverBounds.left + hoverBounds.right) * 0.5f));
        const auto hoverY               = static_cast<SHORT>(host.DipsToPixels((hoverBounds.top + hoverBounds.bottom) * 0.5f));
        bool mouseMoveHandled           = false;
        static_cast<void>(host.HandleMessage(window.Hwnd(), WM_MOUSEMOVE, 0u, MAKELPARAM(hoverX, hoverY), mouseMoveHandled));
        Require(mouseMoveHandled && button->IsHovered(), "no-activation pointer movement exercises the hover paint state");
        requireFallbackParity();
        Require(button->DebugGetPreparedIconTextLayoutBuildCount() == stateReuseBuilds, "hover state reuses the prepared layout");
        button->SetEnabled(false);
        requireFallbackParity();
        Require(button->DebugGetPreparedIconTextLayoutBuildCount() == stateReuseBuilds, "disabled state reuses the prepared layout");
        button->SetEnabled(true);
        button->SetPressedVisual(true);
        requireFallbackParity();
        Require(button->DebugGetPreparedIconTextLayoutBuildCount() == stateReuseBuilds, "pressed state reuses the prepared layout");
        button->SetPressedVisual(false);

        auto* const dc = host.GetDeviceContext();
        Require(dc != nullptr, "prepared-layout WARP fixture exposes its device context");
        const D2D1_TEXT_ANTIALIAS_MODE previousAntialias = dc->GetTextAntialiasMode();
        for (const auto mode :
             {D2D1_TEXT_ANTIALIAS_MODE_DEFAULT, D2D1_TEXT_ANTIALIAS_MODE_CLEARTYPE, D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE, D2D1_TEXT_ANTIALIAS_MODE_ALIASED})
        {
            dc->SetTextAntialiasMode(mode);
            requireFallbackParity();
        }
        dc->SetTextAntialiasMode(previousAntialias);

        const ThemePalette originalTheme = host.GetTheme();
        ThemePalette contrastTheme       = originalTheme;
        contrastTheme.highContrast       = ! originalTheme.highContrast;
        host.SetTheme(contrastTheme);
        const uint64_t beforeThemePaint = button->DebugGetPreparedIconTextLayoutBuildCount();
        requireFallbackParity();
        Require(button->DebugGetPreparedIconTextLayoutBuildCount() == beforeThemePaint, "color and contrast changes reuse the typography-only layout");
        host.SetTheme(originalTheme);
        requireFallbackParity();

        // A pure origin move is not part of the layout key. A size change is.
        const uint64_t beforeOriginMove = button->DebugGetPreparedIconTextLayoutBuildCount();
        button->SetBounds(D2D1::RectF(40.25f, 44.5f, 140.25f, 144.5f));
        requireFallbackParity();
        Require(button->DebugGetPreparedIconTextLayoutBuildCount() == beforeOriginMove, "origin-only movement reuses the size-keyed layout");
        button->SetBounds(D2D1::RectF(40.25f, 44.5f, 152.25f, 156.5f));
        requireFallbackParity();
        Require(button->DebugGetPreparedIconTextLayoutBuildCount() == beforeOriginMove + 1u, "a changed layout extent prepares one replacement layout");
        RequireSucceeded(button->SetContentFontSizeDip(20.0f), "change the IconOnly effective text format");
        requireFallbackParity();
        Require(button->DebugGetPreparedIconTextLayoutBuildCount() == beforeOriginMove + 2u, "a typography change prepares a layout for the new format");
        RequireSucceeded(button->SetContentFontSizeDip(18.0f), "restore the original IconOnly effective text format");
        requireFallbackParity();
        Require(button->DebugGetPreparedIconTextLayoutBuildCount() == beforeOriginMove + 3u, "restoring typography prepares exactly one current layout");

        // Unsupported multi-scalar and malformed UTF-16 remain on the original shaping path.
        for (const std::wstring unsupported : {std::wstring(L"AB"), std::wstring{static_cast<wchar_t>(0xD800)}})
        {
            const uint64_t builds = button->DebugGetPreparedIconTextLayoutBuildCount();
            button->SetText(unsupported);
            const auto first  = capture();
            const auto second = capture();
            requireSamePixels(first, second, "unsupported text keeps deterministic original DrawTextW rendering");
            Require(button->DebugGetPreparedIconTextLayoutBuildCount() == builds, "unsupported text never enters the single-scalar layout cache");
        }

        button->SetText(L"\uE8DD");
        static_cast<void>(capture());
        const uint64_t beforeFailure         = button->DebugGetPreparedIconTextLayoutBuildCount();
        const uint64_t attemptsBeforeFailure = button->DebugGetPreparedIconTextLayoutAttemptCount();
        button->DebugFailNextPreparedIconTextLayoutForTest();
        button->SetText(L"\uE921");
        const auto failedPrepared = capture();
        const auto failedAgain    = capture();
        button->DebugSetPreparedIconTextLayoutDisabledForTest(true);
        const auto failedFallback = capture();
        button->DebugSetPreparedIconTextLayoutDisabledForTest(false);
        requireSamePixels(failedPrepared, failedFallback, "failed optional preparation safely uses the exact original renderer");
        requireSamePixels(failedPrepared, failedAgain, "a failed-key retry remains on the same deterministic fallback frame");
        Require(button->DebugGetPreparedIconTextLayoutBuildCount() == beforeFailure, "one-shot layout failure publishes no partial cached resource");
        Require(button->DebugGetPreparedIconTextLayoutAttemptCount() == attemptsBeforeFailure + 1u,
                "a failed optional layout is not retried automatically on subsequent warm paints");
        button->SetText(L"\uE8DD");
        static_cast<void>(capture());
        Require(button->DebugGetPreparedIconTextLayoutBuildCount() == beforeFailure + 1u,
                "a later relevant text change retries and recovers prepared rendering");
        Require(button->DebugGetPreparedIconTextLayoutAttemptCount() == attemptsBeforeFailure + 2u,
                "one relevant text change performs exactly one subsequent preparation attempt");

        // Hidden hosts cancel the retained resource. Showing again rebuilds without changing DXGI generation.
        const uint64_t beforeHide          = button->DebugGetPreparedIconTextLayoutBuildCount();
        const uint64_t resourcesBeforeHide = host.GetResourceGeneration();
        ShowWindow(window.Hwnd(), SW_HIDE);
        ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE);
        requireFallbackParity();
        Require(button->DebugGetPreparedIconTextLayoutBuildCount() == beforeHide + 1u && host.GetResourceGeneration() == resourcesBeforeHide,
                "owner hide/show cancels and rebuilds the layout without device-resource replacement");

        for (const UINT dpi : {48u, 768u})
        {
            RECT suggested{0, 0, 640, 480};
            bool handled = false;
            static_cast<void>(
                host.HandleMessage(window.Hwnd(), WM_DPICHANGED, static_cast<WPARAM>(MAKELONG(dpi, dpi)), reinterpret_cast<LPARAM>(&suggested), handled));
            Require(handled && std::abs(host.GetDpi() - static_cast<float>(dpi)) <= 0.001f, "prepared-layout endpoint fixture applies the requested host DPI");
            button->SetBounds(D2D1::RectF(12.25f, 12.5f, 24.25f, 24.5f));
            const UINT requiredWidthPx  = static_cast<UINT>(std::ceil(24.25f * static_cast<float>(dpi) / 96.0f));
            const UINT requiredHeightPx = static_cast<UINT>(std::ceil(24.5f * static_cast<float>(dpi) / 96.0f));
            Require(host.DebugGetWidthPx() >= requiredWidthPx && host.DebugGetHeightPx() >= requiredHeightPx,
                    "endpoint canvas fully contains the prepared glyph bounds without clipping");
            requireFallbackParity();
        }

        const uint64_t resourcesBeforeLoss = host.GetResourceGeneration();
        const uint64_t buildsBeforeLoss    = button->DebugGetPreparedIconTextLayoutBuildCount();
        host.DebugSimulateDeviceLoss();
        requireFallbackParity();
        Require(host.GetResourceGeneration() != resourcesBeforeLoss && button->DebugGetPreparedIconTextLayoutBuildCount() == buildsBeforeLoss + 1u,
                "device-resource cancellation retires and rebuilds the device-independent layout through owner preparation");
        button->SetVariant(ButtonVariant::Standard);
        button->SetShortcutText(L"Ctrl+Shift+F");
        static_cast<void>(capture());
        const auto measured = button->DebugGetShortcutMeasureCount();
        Require(measured != 0u, "shortcut text is measured during visual preparation");
        static_cast<void>(capture());
        Require(button->DebugGetShortcutMeasureCount() == measured, "repeated paints do not measure the shortcut again");
        button->SetShortcutText(L"F2");
        static_cast<void>(capture());
        Require(button->DebugGetShortcutMeasureCount() == measured + 1u, "changing the shortcut prepares its new width once");
        button->SetShortcutText(L"");
        button->SetVariant(ButtonVariant::Hyperlink);
        button->SetText(L"Prepared hyperlink");
        button->SetBounds(D2D1::RectF(12.f, 12.f, 112.f, 40.f));
        const auto bounds = button->GetBounds();
        const auto x      = static_cast<SHORT>(host.DipsToPixels((bounds.left + bounds.right) * .5f));
        const auto y      = static_cast<SHORT>(host.DipsToPixels((bounds.top + bounds.bottom) * .5f));
        bool handled      = false;
        static_cast<void>(host.HandleMessage(window.Hwnd(), WM_MOUSEMOVE, 0u, MAKELPARAM(0, 0), handled));
        const auto idleHyperlink = capture();
        static_cast<void>(host.HandleMessage(window.Hwnd(), WM_MOUSEMOVE, 0u, MAKELPARAM(x, y), handled));
        // The underline fades in with the hover (W5.4): the clock moves past the fade, so the capture shows it landed.
        host.DebugSetAnimationClockForTest(testClockMs + 2'000u);
        const auto hoveredHyperlink = capture();
        Require(handled && button->IsHovered() && button->DebugGetPreparedHyperlinkWidthDip() > 0.f && button->DebugGetHyperlinkMeasureCount() > 0u,
                "first hovered hyperlink frame uses a prepared nonempty underline");
        const auto lineY           = static_cast<UINT>(host.DipsToPixels(bounds.bottom - 3.f));
        bool underlinePixelChanged = false;
        for (UINT row = lineY > 1u ? lineY - 1u : 0u; row <= lineY + 1u && row < hoveredHyperlink.heightPx; ++row)
            for (UINT column = static_cast<UINT>(x) - 1u; column <= static_cast<UINT>(x) + 1u && column < hoveredHyperlink.widthPx; ++column)
            {
                const auto offset     = (static_cast<size_t>(row) * hoveredHyperlink.widthPx + column) * 4u;
                underlinePixelChanged = underlinePixelChanged || ! std::equal(hoveredHyperlink.bgraPixels.data() + offset,
                                                                              hoveredHyperlink.bgraPixels.data() + offset + 4u,
                                                                              idleHyperlink.bgraPixels.data() + offset);
            }
        Require(underlinePixelChanged, "the hovered capture, its fade landed, contains the underline pixels");
        const auto layouts  = testSingleLineMeasureLayoutCreations;
        const auto measures = button->DebugGetHyperlinkMeasureCount();
        for (unsigned repeat = 0u; repeat < 8u; ++repeat)
            static_cast<void>(capture());
        Require(testSingleLineMeasureLayoutCreations == layouts && button->DebugGetHyperlinkMeasureCount() == measures,
                "repeated hovered hyperlink paints create no single-line measuring layouts");
        button->SetText(L"New link");
        static_cast<void>(capture());
        Require(button->DebugGetHyperlinkMeasureCount() == measures + 1u, "changing hyperlink text prepares a new underline width");
        const auto textMeasures = button->DebugGetHyperlinkMeasureCount();
        button->SetBounds(D2D1::RectF(12.f, 12.f, 95.f, 45.f));
        static_cast<void>(capture());
        Require(button->DebugGetHyperlinkMeasureCount() == textMeasures + 1u, "changing hyperlink bounds prepares a current underline width");
        const auto boundsMeasures = button->DebugGetHyperlinkMeasureCount();
        button->SetFlowDirection(FlowDirection::RightToLeft);
        static_cast<void>(capture());
        Require(button->DebugGetHyperlinkMeasureCount() == boundsMeasures + 1u, "changing reading direction prepares a current underline width");
    });
    Require(WaitForDxUiEventWithSentMessagesUntil(fixture.native_handle(), GetTickCount64() + 30000u) == WAIT_OBJECT_0,
            "the isolated prepared-layout fixture finishes without desktop activation");
    fixture.join();
}

void TestButtonPreparedIconTextLayoutHidePreservesWarmSibling()
{
    // Earlier headless measurement can retain a hardware bucket on the runner thread.
    // An isolated owner thread keeps forced WARP independent of that suite history.
    std::jthread fixture([]
    {
        const auto apartment = wil::CoInitializeEx(COINIT_APARTMENTTHREADED);
        DxUi::TestSupport::ScopedWindowActivationBlocker blocker;
        Require(blocker.Start(), "the sibling WARP fixture cannot activate or focus desktop windows");
        AttachedHostWindow window(WindowHost::PresentationMode::HwndSwapChain, true);
        auto& host    = window.Host();
        auto root     = std::make_unique<Panel>();
        auto* branch  = root->AddChild<Panel>();
        auto* hidden  = branch->AddChild<Button>(L"\uE8DD");
        auto* sibling = root->AddChild<Button>(L"\uE921");
        hidden->SetVariant(ButtonVariant::IconOnly);
        sibling->SetVariant(ButtonVariant::IconOnly);
        branch->SetBounds(D2D1::RectF(0.0f, 0.0f, 80.0f, 80.0f));
        hidden->SetBounds(D2D1::RectF(4.0f, 4.0f, 72.0f, 72.0f));
        sibling->SetBounds(D2D1::RectF(84.0f, 4.0f, 152.0f, 72.0f));
        host.SetRoot(std::move(root));
        ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE);
        const auto capture = [&]
        {
            host.Invalidate();
            WindowHostBitmapCapture pixels;
            Require(host.DebugCaptureBitmap(pixels), "capture prepared-layout sibling visibility state");
        };
        capture();
        Require(hidden->DebugGetPreparedIconTextLayoutBuildCount() == 1u && sibling->DebugGetPreparedIconTextLayoutBuildCount() == 1u,
                "both branches start with one retained text layout");
        branch->SetVisible(false);
        capture();
        branch->SetVisible(true);
        capture();
        Require(hidden->DebugGetPreparedIconTextLayoutBuildCount() == 2u && sibling->DebugGetPreparedIconTextLayoutBuildCount() == 1u,
                "hiding and revealing an ancestor rebuilds only that branch's layout");
    });
    Require(WaitForDxUiEventWithSentMessagesUntil(fixture.native_handle(), GetTickCount64() + 30000u) == WAIT_OBJECT_0,
            "the isolated sibling fixture finishes including owner-thread cleanup");
    fixture.join();
}

// The gallery's high-contrast colours with a chosen accent; returns the largest contrast ratio, read from the captured pixels,
// between the background and any pixel of an enabled, resting Hyperlink button.
[[nodiscard]] double HyperlinkInkContrastInHighContrast(uint32_t accentArgb)
{
    double best = 0.0;
    std::jthread fixture([&]
    {
        const auto apartment = wil::CoInitializeEx(COINIT_APARTMENTTHREADED);
        DxUi::TestSupport::ScopedWindowActivationBlocker blocker;
        Require(blocker.Start(), "the high-contrast hyperlink fixture cannot activate or focus desktop windows");
        AttachedHostWindow window(WindowHost::PresentationMode::HwndSwapChain, true);
        auto& host = window.Host();
        ThemeColors colors{.sizeBytes = sizeof(ThemeColors)};
        colors.backgroundArgb          = 0xFF000000u;
        colors.textArgb                = 0xFFFFFFFFu;
        colors.selectionBackgroundArgb = 0xFF003B80u;
        colors.selectionTextArgb       = 0xFFFFFFFFu;
        colors.accentArgb              = accentArgb;
        colors.darkMode                = TRUE;
        colors.darkBase                = TRUE;
        colors.highContrast            = TRUE;
        ThemePalette theme             = MakeThemePalette(colors);
        theme.reducedMotion            = true;
        host.SetTheme(theme);
        auto root  = std::make_unique<Panel>();
        auto* link = root->AddChild<Button>(L"Learn more");
        link->SetVariant(ButtonVariant::Hyperlink);
        link->SetBounds(D2D1::RectF(12.f, 12.f, 172.f, 40.f));
        host.SetRoot(std::move(root));
        ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE);
        host.Invalidate();
        WindowHostBitmapCapture pixels;
        Require(host.DebugCaptureBitmap(pixels) && pixels.widthPx > 0u && pixels.heightPx > 0u, "capture the resting hyperlink");
        const auto luminanceAt = [&](UINT column, UINT row)
        {
            const size_t offset = (static_cast<size_t>(row) * pixels.widthPx + column) * 4u;
            return Detail::RelativeLuminanceFromSrgb(
                pixels.bgraPixels[offset + 2u] / 255.0, pixels.bgraPixels[offset + 1u] / 255.0, pixels.bgraPixels[offset] / 255.0);
        };
        const double background = luminanceAt(pixels.widthPx - 4u, pixels.heightPx - 4u);
        const UINT left         = static_cast<UINT>(host.DipsToPixels(12.f));
        const UINT top          = static_cast<UINT>(host.DipsToPixels(12.f));
        const UINT right        = (std::min)(pixels.widthPx, static_cast<UINT>(host.DipsToPixels(172.f)));
        const UINT bottom       = (std::min)(pixels.heightPx, static_cast<UINT>(host.DipsToPixels(40.f)));
        for (UINT row = top; row < bottom; ++row)
            for (UINT column = left; column < right; ++column)
                best = (std::max)(best, Detail::ContrastRatioFromRelativeLuminance(luminanceAt(column, row), background));
    });
    Require(WaitForDxUiEventWithSentMessagesUntil(fixture.native_handle(), GetTickCount64() + 30000u) == WAIT_OBJECT_0,
            "the high-contrast hyperlink fixture finishes including owner-thread cleanup");
    fixture.join();
    return best;
}

void TestHyperlinkInkReadsInHighContrast()
{
    const double contrast = HyperlinkInkContrastInHighContrast(0xFFFFFF00u);
    Require(contrast >= 4.5, std::format("the Hyperlink ink reads on the window in high contrast (best pixel contrast {:.2f} to 1)", contrast).c_str());
}

void TestHyperlinkInkFallsBackToTextWhenTheAccentDoesNotRead()
{
    const double contrast = HyperlinkInkContrastInHighContrast(0xFF003B80u);
    Require(contrast >= 4.5, std::format("the Hyperlink ink falls back to the text colour (best pixel contrast {:.2f} to 1)", contrast).c_str());
}

void TestHyperlinkInkOutsideHighContrastIsTheSelectionFill()
{
    for (const bool dark : {false, true})
    {
        const ThemePalette theme = MakeDefaultThemePalette(dark);
        const auto same          = [](const D2D1_COLOR_F& a, const D2D1_COLOR_F& b) { return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a; };
        Require(same(ResolveHyperlinkInk(theme, true), theme.selectionFill), "an enabled Hyperlink outside high contrast keeps the selection fill");
        Require(same(ResolveHyperlinkInk(theme, false), theme.disabledText), "a disabled Hyperlink keeps the disabled text colour");
    }
}

// The gallery's high-contrast colours with a chosen accent; returns the largest contrast ratio, read from the captured pixels,
// between the background and any pixel of the filled half of a determinate ProgressBar at rest.
[[nodiscard]] double ProgressBarFillContrastInHighContrast(uint32_t accentArgb)
{
    double best = 0.0;
    std::jthread fixture([&]
    {
        const auto apartment = wil::CoInitializeEx(COINIT_APARTMENTTHREADED);
        DxUi::TestSupport::ScopedWindowActivationBlocker blocker;
        Require(blocker.Start(), "the high-contrast progress fixture cannot activate or focus desktop windows");
        AttachedHostWindow window(WindowHost::PresentationMode::HwndSwapChain, true);
        auto& host = window.Host();
        ThemeColors colors{.sizeBytes = sizeof(ThemeColors)};
        colors.backgroundArgb          = 0xFF000000u;
        colors.textArgb                = 0xFFFFFFFFu;
        colors.selectionBackgroundArgb = 0xFF003B80u;
        colors.selectionTextArgb       = 0xFFFFFFFFu;
        colors.accentArgb              = accentArgb;
        colors.darkMode                = TRUE;
        colors.darkBase                = TRUE;
        colors.highContrast            = TRUE;
        ThemePalette theme             = MakeThemePalette(colors);
        theme.reducedMotion            = true;
        host.SetTheme(theme);
        auto root = std::make_unique<Panel>();
        auto* bar = root->AddChild<ProgressBar>();
        bar->SetMinimum(0.0);
        bar->SetMaximum(100.0);
        bar->SetValue(50.0);
        bar->SetBounds(D2D1::RectF(12.f, 12.f, 212.f, 36.f));
        host.SetRoot(std::move(root));
        ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE);
        host.Invalidate();
        WindowHostBitmapCapture pixels;
        Require(host.DebugCaptureBitmap(pixels) && pixels.widthPx > 0u && pixels.heightPx > 0u, "capture the resting progress bar");
        const auto luminanceAt = [&](UINT column, UINT row)
        {
            const size_t offset = (static_cast<size_t>(row) * pixels.widthPx + column) * 4u;
            return Detail::RelativeLuminanceFromSrgb(
                pixels.bgraPixels[offset + 2u] / 255.0, pixels.bgraPixels[offset + 1u] / 255.0, pixels.bgraPixels[offset] / 255.0);
        };
        const double background = luminanceAt(pixels.widthPx - 4u, pixels.heightPx - 4u);
        // The filled part: the left half of the bar, inset from the rounded end and from the midpoint.
        const UINT left   = static_cast<UINT>(host.DipsToPixels(20.f));
        const UINT top    = static_cast<UINT>(host.DipsToPixels(12.f));
        const UINT right  = (std::min)(pixels.widthPx, static_cast<UINT>(host.DipsToPixels(104.f)));
        const UINT bottom = (std::min)(pixels.heightPx, static_cast<UINT>(host.DipsToPixels(36.f)));
        for (UINT row = top; row < bottom; ++row)
            for (UINT column = left; column < right; ++column)
                best = (std::max)(best, Detail::ContrastRatioFromRelativeLuminance(luminanceAt(column, row), background));
    });
    Require(WaitForDxUiEventWithSentMessagesUntil(fixture.native_handle(), GetTickCount64() + 30000u) == WAIT_OBJECT_0,
            "the high-contrast progress fixture finishes including owner-thread cleanup");
    fixture.join();
    return best;
}

void TestProgressBarFillShowsInHighContrast()
{
    const double contrast = ProgressBarFillContrastInHighContrast(0xFFFFFF00u);
    Require(contrast >= 4.5, std::format("the ProgressBar fill shows on the window in high contrast (best pixel contrast {:.2f} to 1)", contrast).c_str());
}

void TestProgressBarFillFallsBackToTextWhenTheAccentDoesNotRead()
{
    const double contrast = ProgressBarFillContrastInHighContrast(0xFF003B80u);
    Require(contrast >= 4.5, std::format("the ProgressBar fill falls back to the text colour (best pixel contrast {:.2f} to 1)", contrast).c_str());
}

void TestProgressBarFillOutsideHighContrastIsTheSelectionFill()
{
    for (const bool dark : {false, true})
    {
        const ThemePalette theme = MakeDefaultThemePalette(dark);
        const auto same          = [](const D2D1_COLOR_F& a, const D2D1_COLOR_F& b) { return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a; };
        Require(same(ResolveProgressBarVisualStyle(theme).progressFill, theme.selectionFill), "outside high contrast the ProgressBar keeps the selection fill");
    }
}

// The gallery's high-contrast colours; the selection fill is dark on the dark window (about 1.94 to 1) unless `brightSelection`.
[[nodiscard]] ThemePalette MakeHighContrastMarkPalette(bool brightSelection, bool highContrast = true)
{
    ThemeColors colors{.sizeBytes = sizeof(ThemeColors)};
    colors.backgroundArgb          = 0xFF000000u;
    colors.textArgb                = 0xFFFFFFFFu;
    colors.selectionBackgroundArgb = brightSelection ? 0xFF1AEBFFu : 0xFF003B80u;
    colors.selectionTextArgb       = brightSelection ? 0xFF000000u : 0xFFFFFFFFu;
    colors.accentArgb              = 0xFFFFFF00u;
    colors.darkMode                = TRUE;
    colors.darkBase                = TRUE;
    colors.highContrast            = highContrast ? TRUE : FALSE;
    return MakeThemePalette(colors);
}

[[nodiscard]] double ContrastOnTheWindow(const ThemePalette& theme, const D2D1_COLOR_F& color)
{
    return Detail::ContrastRatioFromRelativeLuminance(
        Detail::RelativeLuminanceFromSrgb(color.r, color.g, color.b),
        Detail::RelativeLuminanceFromSrgb(theme.windowBackground.r, theme.windowBackground.g, theme.windowBackground.b));
}

[[nodiscard]] bool SameColor(const D2D1_COLOR_F& a, const D2D1_COLOR_F& b) noexcept
{
    return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a;
}

void TestHighContrastFocusStrokeReadsOnTheWindow()
{
    const ThemePalette theme = MakeHighContrastMarkPalette(false);
    const double stroke      = ContrastOnTheWindow(theme, theme.focusStroke);
    Require(stroke >= 4.5, std::format("the focus stroke reads on the window in high contrast ({:.2f} to 1)", stroke).c_str());
    const TextFieldVisualStyle field = ResolveTextFieldVisualStyle(theme, true, false, true, true, std::nullopt);
    const double caret               = ContrastOnTheWindow(theme, field.caret);
    const double border              = ContrastOnTheWindow(theme, field.border);
    Require(caret >= 4.5, std::format("the caret reads on the window in high contrast ({:.2f} to 1)", caret).c_str());
    Require(border >= 4.5, std::format("the focused field border reads on the window in high contrast ({:.2f} to 1)", border).c_str());
}

void TestHighContrastMarksKeepASelectionColourThatReads()
{
    const ThemePalette theme = MakeHighContrastMarkPalette(true);
    Require(SameColor(theme.focusStroke, BlendColor(theme.selectionFill, theme.selectionText, 0.10f)), "a selection colour that reads keeps the focus stroke");
    Require(SameColor(ResolveHyperlinkInk(theme, true), theme.selectionFill), "a selection colour that reads is kept for the Hyperlink");
    Require(SameColor(ResolveProgressBarVisualStyle(theme).progressFill, theme.selectionFill),
            "a selection colour that reads is kept for the ProgressBar fill");
}

void TestHighContrastFocusStrokeLeavesDerivedColoursAlone()
{
    const ThemePalette theme   = MakeHighContrastMarkPalette(false);
    const D2D1_COLOR_F derived = BlendColor(theme.selectionFill, theme.selectionText, 0.10f);
    const auto rgb             = [&](const D2D1_COLOR_F& c) { return c.r == derived.r && c.g == derived.g && c.b == derived.b; };
    Require(rgb(theme.hoverFill) && rgb(theme.pressedFill), "hover and pressed fills keep the colour derived from the unadjusted stroke");
    Require(SameColor(theme.inputBorder, BlendColor(theme.border, derived, 0.18f)), "the input border keeps its derivation");
    Require(SameColor(theme.buttonBorder, BlendColor(theme.border, derived, 0.12f)), "the button border keeps its derivation");
    Require(SameColor(theme.buttonHotFill, BlendColor(theme.buttonFill, derived, 0.10f)), "the hot button fill keeps its derivation");
    Require(SameColor(theme.buttonPressedFill, BlendColor(theme.buttonFill, derived, 0.18f)), "the pressed button fill keeps its derivation");
    const ThemePalette plain = MakeHighContrastMarkPalette(false, false);
    Require(SameColor(plain.focusStroke, BlendColor(plain.selectionFill, plain.selectionText, 0.10f)), "outside high contrast the focus stroke is unchanged");
}

void TestHighContrastRowMarksReadOnTheWindow()
{
    const ThemePalette theme = MakeHighContrastMarkPalette(false);
    const auto require       = [&](const D2D1_COLOR_F& color, const char* what)
    {
        const double contrast = ContrastOnTheWindow(theme, color);
        Require(contrast >= 4.5, std::format("{} reads on the window in high contrast ({:.2f} to 1)", what, contrast).c_str());
    };
    require(ResolveGridBusyColor(theme, theme.text, false), "the Grid busy colour");
    require(ResolveGridHeaderVisualStyle(theme).busyGlyph, "the Grid header busy glyph");
    require(ResolveGridProgressVisualStyle(theme, theme.windowBackground, theme.text, false).fill, "the Grid progress fill");
    require(ResolveListIconColor(theme, theme.text, false), "the unselected row icon");
}

void TestHighContrastRowMarksKeepWhatReadsAndWhatIsOutsideHighContrast()
{
    for (const bool highContrast : {true, false})
    {
        for (const bool bright : {true, false})
        {
            if (highContrast && ! bright)
                continue; // the dark selection palette is the corrected case
            const ThemePalette theme = MakeHighContrastMarkPalette(bright, highContrast);
            Require(SameColor(ResolveGridBusyColor(theme, theme.text, false), theme.selectionFill), "the Grid busy colour keeps the selection fill");
            Require(SameColor(ResolveGridHeaderVisualStyle(theme).busyGlyph, theme.selectionFill), "the Grid header busy glyph keeps the selection fill");
            Require(SameColor(ResolveGridProgressVisualStyle(theme, theme.windowBackground, theme.text, false).fill, theme.selectionFill),
                    "the Grid progress fill keeps the selection fill");
            Require(SameColor(ResolveListIconColor(theme, theme.text, false), BlendColor(theme.selectionFill, theme.text, 0.25f)),
                    "the unselected row icon keeps its blend");
        }
    }
    for (const auto& theme : {MakeHighContrastMarkPalette(false), MakeHighContrastMarkPalette(true), MakeHighContrastMarkPalette(false, false)})
    {
        Require(SameColor(ResolveGridBusyColor(theme, theme.selectionText, true), theme.selectionText),
                "a selected row's busy colour is the text colour passed");
        Require(SameColor(ResolveListIconColor(theme, theme.selectionText, true), theme.selectionText), "a selected row's icon is the text colour passed");
    }
}

void TestEmbeddedVisualSurfaceReleaseCanDetachHost()
{
    const auto apartment = wil::CoInitializeEx(COINIT_MULTITHREADED);
    const auto exercise  = [](bool detachHost)
    {
        GraphicsFixture graphics;
        RequireSucceeded(graphics.Create(), "embedded visual-cancellation WARP fixture");
        std::shared_ptr<GraphicsDevice> device;
        RequireSucceeded(GraphicsDevice::Create(graphics.device.get(), device), "embedded visual-cancellation graphics pool");
        VisualCancellationProbeState state;
        EmbeddedHost view;
        RequireSucceeded(view.Attach(device, StoppedTestClock()), "attach visual-cancellation embedded host");
        auto root = std::make_unique<Panel>();
        root->AddChild<VisualCancellationProbe>(state);
        view.Controls().SetRoot(std::move(root));
        RequireSucceeded(view.Prepare(80u, 80u, 96.0f), "prepare before arming visual cancellation");
        Require(state.prepared == 1u, "the visual-only control prepares before surface release");
        state.onCancel = [&]
        {
            if (detachHost)
                view.Detach();
            else
                view.Controls().SetRoot(std::unique_ptr<Control>{});
        };

        view.SetVisible(false);
        Require(state.cancelled >= 1u && view.GetStatistics().surfaceBytes == 0u, "final visual cancellation runs after surface state is safely released");
        Require(view.Controls().GetRoot() == nullptr,
                detachHost ? "reentrant cancellation detaches the host root safely" : "reentrant cancellation retires the root safely");
    };
    exercise(false);
    exercise(true);
}

void TestEmbeddedVisualCancellationCanReenterDetach()
{
    const auto apartment = wil::CoInitializeEx(COINIT_MULTITHREADED);
    GraphicsFixture graphics;
    RequireSucceeded(graphics.Create(), "embedded visual-detach WARP fixture");
    std::shared_ptr<GraphicsDevice> device;
    RequireSucceeded(GraphicsDevice::Create(graphics.device.get(), device), "embedded visual-detach graphics pool");
    VisualCancellationProbeState state;
    EmbeddedHost view;
    RequireSucceeded(view.Attach(device, StoppedTestClock()), "attach visual-detach embedded host");
    auto root = std::make_unique<Panel>();
    root->AddChild<VisualCancellationProbe>(state);
    view.Controls().SetRoot(std::move(root));
    RequireSucceeded(view.Prepare(80u, 80u, 96.0f), "prepare before direct detach");
    state.onCancel = [&] { view.Detach(); };

    view.Detach();

    Require(state.cancelled == 1u && view.Controls().GetRoot() == nullptr, "direct detach remains single-entry when visual cancellation reenters Detach");
}

void TestEmbeddedVisualPreparationCanDetachHost()
{
    const auto apartment = wil::CoInitializeEx(COINIT_MULTITHREADED);
    GraphicsFixture graphics;
    RequireSucceeded(graphics.Create(), "embedded visual-prepare detach WARP fixture");
    std::shared_ptr<GraphicsDevice> device;
    RequireSucceeded(GraphicsDevice::Create(graphics.device.get(), device), "embedded visual-prepare detach graphics pool");
    VisualCancellationProbeState state;
    EmbeddedHost view;
    RequireSucceeded(view.Attach(device, StoppedTestClock()), "attach visual-prepare detach embedded host");
    auto root = std::make_unique<Panel>();
    root->AddChild<VisualCancellationProbe>(state);
    view.Controls().SetRoot(std::move(root));
    state.onPrepare = [&] { view.Detach(); };

    const HRESULT result = view.Prepare(80u, 80u, 96.0f);

    Require(result == E_ABORT && state.prepared == 1u && state.cancelled == 1u && view.Controls().GetRoot() == nullptr,
            "visual preparation detachment cancels safely and rejects the stale embedded frame");
}

void TestEmbeddedVisualPreparationRejectsReplacedDeviceAndRecovers()
{
    const auto apartment = wil::CoInitializeEx(COINIT_MULTITHREADED);
    GraphicsFixture graphics;
    RequireSucceeded(graphics.Create(), "embedded visual-prepare replacement WARP fixture");
    std::shared_ptr<GraphicsDevice> device;
    RequireSucceeded(GraphicsDevice::Create(graphics.device.get(), device), "embedded visual-prepare replacement graphics pool");
    VisualCancellationProbeState state;
    EmbeddedHost view;
    const EmbeddedCallbacks callbacks{.context = &state, .requestPreparation = &RecordVisualPreparationWake};
    RequireSucceeded(view.Attach(device, StoppedTestClock(callbacks)), "attach visual-prepare replacement embedded host");
    Require(state.preparationRequests == 0u, "initial attachment does not synchronously request preparation");
    auto root = std::make_unique<Panel>();
    root->AddChild<VisualCancellationProbe>(state);
    view.Controls().SetRoot(std::move(root));
    HRESULT replaceResult     = E_PENDING;
    state.onPrepare           = [&] { replaceResult = view.ReplaceDevice(device); };
    state.preparationRequests = 0u;

    const HRESULT staleFrame   = view.Prepare(80u, 80u, 96.0f);
    const size_t deferredWakes = state.preparationRequests;
    const HRESULT recovered    = view.Prepare(80u, 80u, 96.0f);

    RequireSucceeded(replaceResult, "reentrant device replacement succeeds");
    Require(staleFrame == E_ABORT && deferredWakes == 1u && state.preparationRequests == deferredWakes && recovered == S_OK &&
                ! state.requestDuringVisualPreparation && view.GetStatistics().preparations == 1u,
            "replacement invalidates the active frame, sends one deferred wake, and the owner can service the new resource epoch");
    const size_t requestsBeforeOrdinaryReplacement = state.preparationRequests;
    RequireSucceeded(view.ReplaceDevice(device), "ordinary device replacement does not fake a sent wake");
    const size_t requestsAfterOrdinaryReplacement = state.preparationRequests;
    view.Controls().Invalidate();
    Require(requestsAfterOrdinaryReplacement == requestsBeforeOrdinaryReplacement && state.preparationRequests == requestsAfterOrdinaryReplacement + 1u,
            "a later real invalidation still delivers its owner wake after ordinary device replacement");
    const size_t cancellationsBeforeDetach = state.cancelled;
    view.Detach();
    Require(state.cancelled == cancellationsBeforeDetach + 1u && view.Controls().GetRoot() == nullptr,
            "replacement recovery teardown cancels the remaining probe while its state is alive");
}

void TestEmbeddedHideShowDuringVisualPreparationDefersOneWake()
{
    const auto apartment = wil::CoInitializeEx(COINIT_MULTITHREADED);
    GraphicsFixture graphics;
    RequireSucceeded(graphics.Create(), "embedded visual hide-show WARP fixture");
    std::shared_ptr<GraphicsDevice> device;
    RequireSucceeded(GraphicsDevice::Create(graphics.device.get(), device), "embedded visual hide-show graphics pool");
    VisualCancellationProbeState state;
    EmbeddedHost view;
    const EmbeddedCallbacks callbacks{.context = &state, .requestPreparation = &RecordVisualPreparationWake};
    RequireSucceeded(view.Attach(device, StoppedTestClock(callbacks)), "attach visual hide-show embedded host");
    auto root = std::make_unique<Panel>();
    root->AddChild<VisualCancellationProbe>(state);
    view.Controls().SetRoot(std::move(root));
    state.onPrepare = [&]
    {
        view.SetVisible(false);
        view.SetVisible(true);
    };
    state.preparationRequests = 0u;

    const HRESULT staleFrame   = view.Prepare(80u, 80u, 96.0f);
    const size_t deferredWakes = state.preparationRequests;
    const HRESULT recovered    = view.Prepare(80u, 80u, 96.0f);

    Require(staleFrame == E_ABORT && deferredWakes == 1u && state.preparationRequests == deferredWakes && recovered == S_OK &&
                ! state.requestDuringVisualPreparation,
            "hide/show during visual preparation coalesces to one owner wake after the stale frame unwinds");
    const size_t cancellationsBeforeDetach = state.cancelled;
    view.Detach();
    Require(state.cancelled == cancellationsBeforeDetach + 1u && view.Controls().GetRoot() == nullptr,
            "hide/show recovery teardown cancels the remaining probe while its state is alive");
}

void TestHiddenVisualPreparationDoesNotWakeUntilShown()
{
    const auto apartment = wil::CoInitializeEx(COINIT_MULTITHREADED);
    GraphicsFixture graphics;
    RequireSucceeded(graphics.Create(), "embedded hidden visual WARP fixture");
    std::shared_ptr<GraphicsDevice> device;
    RequireSucceeded(GraphicsDevice::Create(graphics.device.get(), device), "embedded hidden visual graphics pool");
    VisualCancellationProbeState state;
    EmbeddedHost view;
    const EmbeddedCallbacks callbacks{.context = &state, .requestPreparation = &RecordVisualPreparationWake};
    RequireSucceeded(view.Attach(device, StoppedTestClock(callbacks)), "attach hidden visual embedded host");
    auto root = std::make_unique<Panel>();
    root->AddChild<VisualCancellationProbe>(state);
    view.Controls().SetRoot(std::move(root));
    state.onPrepare           = [&] { view.SetVisible(false); };
    state.preparationRequests = 0u;

    const HRESULT staleFrame = view.Prepare(80u, 80u, 96.0f);
    const size_t hiddenWakes = state.preparationRequests;
    view.SetVisible(true);
    const size_t shownWakes = state.preparationRequests;
    const HRESULT recovered = view.Prepare(80u, 80u, 96.0f);

    Require(staleFrame == E_ABORT && hiddenWakes == 0u && shownWakes == 1u && recovered == S_OK && ! state.requestDuringVisualPreparation,
            "a hidden replacement frame sends no wake; a later show requests exactly one preparation");
    const size_t cancellationsBeforeDetach = state.cancelled;
    view.Detach();
    Require(state.cancelled == cancellationsBeforeDetach + 1u && view.Controls().GetRoot() == nullptr,
            "shown recovery teardown cancels the remaining probe while its state is alive");
}

void TestButtonContentFontSizeSurvivesEmbeddedMeasureAndRetirementCallbacks()
{
    GraphicsFixture graphics;
    RequireSucceeded(graphics.Create(), "button typography embedded WARP fixture");
    std::shared_ptr<GraphicsDevice> device;
    RequireSucceeded(GraphicsDevice::Create(graphics.device.get(), device), "button typography graphics pool");
    struct CallbackState
    {
        ControlHost* host{};
        Button* button{};
        bool armed{}, retire{};
        HRESULT measured = E_PENDING;
        DesiredSize desired;
    } state;
    EmbeddedHost view;
    state.host = &view.Controls();
    const EmbeddedCallbacks callbacks{.context            = &state,
                                      .requestPreparation = [](void* context) noexcept
    {
        auto& current = *static_cast<CallbackState*>(context);
        if (! current.armed)
            return;
        current.armed = false;
        if (current.retire)
            current.host->SetRoot(nullptr);
        else
            current.measured = current.button->Measure({*current.host}, {}, current.desired);
    }};
    RequireSucceeded(view.Attach(device, StoppedTestClock(callbacks)), "attach button typography callback fixture");
    auto root    = std::make_unique<FlexPanel>();
    state.button = root->AddChild<Button>(L"A caption measured synchronously");
    view.Controls().SetRoot(std::move(root));
    RequireSucceeded(view.Prepare(320u, 160u), "prepare callback fixture before changing typography");
    state.armed = true;
    Require(state.button->SetContentFontSizeDip(14.0f) == S_OK && state.measured == S_OK && state.desired.sizeDip.width > 50.0f,
            "embedded scheduling can synchronously measure the already-published new typography without stale output");
    RequireSucceeded(view.Prepare(320u, 160u), "prepare changed intrinsic typography");
    const auto retiresOnSetter = [&](const std::function<void(Button&)>& change, const char* description)
    {
        state.armed   = false;
        state.retire  = false;
        auto nextRoot = std::make_unique<FlexPanel>();
        state.button  = nextRoot->AddChild<Button>(L"draft");
        view.Controls().SetRoot(std::move(nextRoot));
        RequireSucceeded(view.Prepare(320u, 160u), "prepare a fresh owner-retirement button");
        state.armed = state.retire = true;
        change(*state.button);
        Require(view.Controls().GetRoot() == nullptr, description);
    };
    retiresOnSetter([](Button& button) { button.SetText(L"updated draft"); }, "SetText returns without accessing a button retired by its preparation callback");
    retiresOnSetter([](Button& button) { button.SetVariant(ButtonVariant::IconOnly); },
                    "SetVariant returns without accessing a button retired by its preparation callback");
    retiresOnSetter([](Button& button) { Require(button.SetContentFontSizeDip(18.0f) == S_OK, "set size before retirement"); },
                    "SetContentFontSizeDip returns without accessing a button retired by its preparation callback");
}

void TestLabelAndSeparatorTypographySurviveEmbeddedMeasureAndRetirementCallbacks()
{
    const auto runRetiringSetter =
        []<typename AddChild, typename ChangeTypography>(std::string_view fixtureName, AddChild&& addChild, ChangeTypography&& changeTypography)
    {
        GraphicsFixture graphics;
        RequireSucceeded(graphics.Create(), "embedded WARP fixture for a retiring typography setter");
        std::shared_ptr<GraphicsDevice> device;
        RequireSucceeded(GraphicsDevice::Create(graphics.device.get(), device), "graphics pool for a retiring typography setter");
        struct CallbackState
        {
            ControlHost* host{};
            bool armed{};
        } state;
        EmbeddedHost view;
        state.host = &view.Controls();
        const EmbeddedCallbacks callbacks{.context            = &state,
                                          .requestPreparation = [](void* context) noexcept
        {
            auto& current = *static_cast<CallbackState*>(context);
            if (current.armed)
            {
                current.armed = false;
                current.host->SetRoot(nullptr);
            }
        }};
        RequireSucceeded(view.Attach(device, StoppedTestClock(callbacks)), "attach retiring typography callback fixture");
        auto root              = std::make_unique<FlexPanel>();
        Control* const control = addChild(*root);
        Require(control != nullptr, "create intrinsic child for retiring typography setter");
        view.Controls().SetRoot(std::move(root));
        const std::string prepareMessage = std::string("prepare ") + std::string(fixtureName) + " callback fixture before changing typography";
        RequireSucceeded(PrepareEmbeddedContentForTests(view, 320u, 160u), prepareMessage.c_str());
        Require(! view.NeedsPreparation(), "consume the initial visual continuation before arming a distinct retirement wake");
        state.armed = true;
        changeTypography(control);
        const std::string retirementMessage = std::string(fixtureName) + " setter returns after embedded preparation retires its root";
        Require(view.Controls().GetRoot() == nullptr, retirementMessage.c_str());
    };

    runRetiringSetter("Label font role", [](FlexPanel& root) -> Control* { return root.AddChild<Label>(L"Section heading"); }, [](Control* control) {
        static_cast<Label*>(control)->SetFontRole(FontRole::Title);
    });
    runRetiringSetter("Label text", [](FlexPanel& root) -> Control* { return root.AddChild<Label>(L"Section heading"); }, [](Control* control) {
        static_cast<Label*>(control)->SetText(L"Updated section heading");
    });
    runRetiringSetter("Label multiline", [](FlexPanel& root) -> Control* { return root.AddChild<Label>(L"Section heading"); }, [](Control* control) {
        static_cast<Label*>(control)->SetMultiline(true);
    });
    runRetiringSetter("Label mnemonic", [](FlexPanel& root) -> Control* { return root.AddChild<Label>(L"Section heading"); }, [](Control* control) {
        control->SetMnemonic(L'S');
    });
    runRetiringSetter("Label typography override",
                      [](FlexPanel& root) -> Control* { return root.AddChild<Label>(L"Section heading"); },
                      [](Control* control)
    {
        Require(static_cast<Label*>(control)->SetTypographyOverride(
                    LabelTypography{.fontSizeDip = 16.0f, .fontWeight = DWRITE_FONT_WEIGHT_SEMI_BOLD, .characterSpacingDip = 0.5f}) == S_OK,
                "label typography override is accepted before embedded retirement");
    });
    runRetiringSetter("Separator orientation",
                      [](FlexPanel& root) -> Control*
    {
        auto* separator = root.AddChild<Separator>();
        // Separator intentionally has no intrinsic size; callers supply an explicit layout extent.
        RequireSucceeded(root.SetChildOptions(separator, Fixed(320.0f, 8.0f)), "give the separator an explicit layout extent");
        return separator;
    },
                      [](Control* control) { static_cast<Separator*>(control)->SetOrientation(SeparatorOrientation::Horizontal); });
    const auto addProgress = [](FlexPanel& root) -> Control* { return root.AddChild<ProgressBar>(); };
    runRetiringSetter("progress minimum", addProgress, [](Control* control) { static_cast<ProgressBar*>(control)->SetMinimum(-1.0); });
    runRetiringSetter("progress maximum", addProgress, [](Control* control) { static_cast<ProgressBar*>(control)->SetMaximum(200.0); });
    runRetiringSetter("progress value", addProgress, [](Control* control) { static_cast<ProgressBar*>(control)->SetValue(3.0); });
    runRetiringSetter("progress animation", addProgress, [](Control* control) { static_cast<ProgressBar*>(control)->SetIndeterminate(true); });
    runRetiringSetter("accessible name", addProgress, [](Control* control) { control->SetAccessibleName(L"updated"); });
    runRetiringSetter("accessible help", addProgress, [](Control* control) { control->SetAccessibleHelpText(L"updated"); });
    runRetiringSetter("accessible form", addProgress, [](Control* control) {
        Require(control->SetAccessibleFormProperties(nullptr, true, true) == S_OK, "form metadata is committed before retirement");
    });
    runRetiringSetter("accessible role", addProgress, [](Control* control) { control->SetAccessibilityRole(AccessibilityRole::Status); });
    runRetiringSetter("flow direction", addProgress, [](Control* control) { control->SetFlowDirection(FlowDirection::RightToLeft); });
    runRetiringSetter("density", addProgress, [](Control* control) { control->SetDensity(Density::Compact); });
    runRetiringSetter("toggle labels", [](FlexPanel& root) -> Control* { return root.AddChild<Toggle>(); }, [](Control* control) {
        static_cast<Toggle*>(control)->SetStateLabels(L"off", L"on");
    });
    runRetiringSetter("splitter position",
                      [](FlexPanel& root) -> Control*
    {
        auto* splitter = root.AddChild<Splitter>();
        RequireSucceeded(root.SetChildOptions(splitter, Fixed(200.0f, 80.0f)), "give the splitter a usable explicit extent");
        return splitter;
    },
                      [](Control* control)
    {
        auto* splitter    = static_cast<Splitter*>(control);
        const auto bounds = splitter->GetBounds();
        const auto extent = bounds.right - bounds.left;
        Require(splitter->GetOrientation() == SplitterOrientation::Vertical && splitter->GetPosition() != 64.0f && 64.0f >= splitter->GetMinimumFirstPane() &&
                    64.0f <= extent - splitter->GetThickness() - splitter->GetMinimumSecondPane(),
                "splitter retirement fixture requests a distinct position inside both pane limits");
        splitter->SetPosition(64.0f);
    });
    runRetiringSetter("button multiline", [](FlexPanel& root) -> Control* { return root.AddChild<Button>(L"button"); }, [](Control* control) {
        static_cast<Button*>(control)->SetMultiline(true);
    });
    runRetiringSetter("button disclosure", [](FlexPanel& root) -> Control* { return root.AddChild<Button>(L"button"); }, [](Control* control) {
        static_cast<Button*>(control)->SetDisclosureExpanded(true);
    });
    runRetiringSetter("combo chrome", [](FlexPanel& root) -> Control* { return root.AddChild<ComboBox>(); }, [](Control* control) {
        static_cast<ComboBox*>(control)->SetChromeVisible(false);
    });
    runRetiringSetter("numeric label", [](FlexPanel& root) -> Control* { return root.AddChild<NumericStepper>(); }, [](Control* control) {
        static_cast<NumericStepper*>(control)->SetLabel(L"count", 40.0f);
    });
    runRetiringSetter("numeric unit", [](FlexPanel& root) -> Control* { return root.AddChild<NumericStepper>(); }, [](Control* control) {
        static_cast<NumericStepper*>(control)->SetUnit(L"px", 20.0f);
    });
    runRetiringSetter("text field multiline", [](FlexPanel& root) -> Control* { return root.AddChild<TextField>(L"text"); }, [](Control* control) {
        static_cast<TextField*>(control)->SetMultiline(true);
    });
    runRetiringSetter("text field masking", [](FlexPanel& root) -> Control* { return root.AddChild<TextField>(L"text"); }, [](Control* control) {
        static_cast<TextField*>(control)->SetMasked(true);
    });
    runRetiringSetter("text field change", [](FlexPanel& root) -> Control* { return root.AddChild<TextField>(L"text"); }, [](Control* control) {
        static_cast<TextField*>(control)->SetTextAndNotify(L"changed");
    });
    runRetiringSetter("slider value", [](FlexPanel& root) -> Control* { return root.AddChild<Slider>(); }, [](Control* control) {
        static_cast<Slider*>(control)->SetValue(0.5);
    });
}

void TestFlexFlowWrapGrowthRtlAndOverflow()
{
    ControlHost host;
    FlexPanel row;
    RequireSucceeded(row.SetOrientation(StackOrientation::Horizontal), "horizontal flex");
    RequireSucceeded(row.SetGap(8.0f), "flex gap");
    RequireSucceeded(row.SetWrap(true), "explicit flex wrapping");
    row.SetBounds(D2D1::RectF(10.0f, 20.0f, 180.0f, 120.0f));
    std::array<Panel*, 3> children{};
    for (auto& child : children)
    {
        child = row.AddChild<Panel>();
        RequireSucceeded(row.SetChildOptions(child, Fixed(70.0f, 20.0f)), "explicit fallback for a legacy panel");
    }
    RequireSucceeded(row.ApplyLayout(host), "wrapped flow arrangement");
    Require(Close(children[0]->GetBounds().left, 10.0f) && Close(children[1]->GetBounds().left, 88.0f) && Close(children[2]->GetBounds().top, 48.0f),
            "wrapping maintains logical row order and adds one gap between rows");
    Require(Close(row.GetContentSize().width, 148.0f) && Close(row.GetContentSize().height, 48.0f), "flow reports natural content extent");
    row.SetFlowDirection(FlowDirection::RightToLeft);
    RequireSucceeded(row.ApplyLayout(host), "mirrored flex arrangement");
    Require(Close(children[0]->GetBounds().left, 110.0f) && Close(children[1]->GetBounds().left, 32.0f) && row.GetLogicalChild(0u) == children[0],
            "RTL mirrors rectangles without reordering ownership or navigation");
    FlexPanel grow;
    RequireSucceeded(grow.SetOrientation(StackOrientation::Horizontal), "growing row");
    RequireSucceeded(grow.SetGap(10.0f), "growing row gap");
    grow.SetBounds(D2D1::RectF(0.0f, 0.0f, 200.0f, 50.0f));
    auto* first                        = grow.AddChild<Panel>();
    auto* second                       = grow.AddChild<Panel>();
    auto capped                        = Fixed(30.0f, 20.0f);
    capped.grow                        = 1.0f;
    capped.constraints.maximumWidthDip = 60.0f;
    auto flexible                      = Fixed(30.0f, 20.0f);
    flexible.grow                      = 1.0f;
    RequireSucceeded(grow.SetChildOptions(first, capped), "capped growth");
    RequireSucceeded(grow.SetChildOptions(second, flexible), "remaining growth");
    RequireSucceeded(grow.ApplyLayout(host), "redistribute growth after a maximum");
    Require(Close(first->GetBounds().right, 60.0f) && Close(second->GetBounds().right - second->GetBounds().left, 130.0f),
            "growth honors maximums and redistributes unused room");
    grow.SetBounds(D2D1::RectF(0.0f, 0.0f, 15.0f, 10.0f));
    RequireSucceeded(grow.ApplyLayout(host), "minimum-overflow arrangement");
    Require(grow.HasLayoutOverflow() && first->GetBounds().right - first->GetBounds().left >= 30.0f &&
                first->GetBounds().bottom - first->GetBounds().top >= 20.0f,
            "narrow parents report overflow while preserving child minima");
    const auto oldGap = grow.GetGap();
    Require(grow.SetGap(-1.0f) == E_INVALIDARG && grow.SetPadding(0.0f, 0.0f, std::numeric_limits<float>::infinity(), 0.0f) == E_INVALIDARG &&
                grow.GetGap() == oldGap,
            "invalid layout settings leave accepted settings alone");
}

void TestFlexCacheInvalidationAndCompositeBounds()
{
    ControlHost host;
    auto root    = std::make_unique<FlexPanel>();
    auto* panel  = root.get();
    auto* label  = panel->AddChild<Label>(L"Name");
    auto* field  = panel->AddChild<TextField>(L"1");
    auto* toggle = panel->AddChild<Toggle>();
    toggle->SetStateLabels(L"Off", L"On");
    auto* stepper = panel->AddChild<NumericStepper>();
    host.SetRoot(std::move(root));
    panel->SetBounds(D2D1::RectF(0.0f, 0.0f, 300.0f, 250.0f));
    RequireSucceeded(panel->ApplyLayout(host), "arrange real leaf and composite controls");
    const auto measured = panel->DebugGetMeasureCount();
    Require(measured == 4u && stepper->Field().GetBounds().right > stepper->Field().GetBounds().left, "normal composite descendant arrangement is accepted");
    label->SetTextColor(D2D1::ColorF(D2D1::ColorF::Red));
    field->SetText(L"12345678901234567890");
    toggle->SetChecked(true);
    stepper->SetValue(123.0);
    panel->SetBounds(D2D1::RectF(10.0f, 15.0f, 310.0f, 265.0f));
    RequireSucceeded(panel->ApplyLayout(host), "paint, draft and position-only changes");
    Require(panel->DebugGetMeasureCount() == measured, "color, checked state, values and move-only changes reuse all numeric measures");
    {
        // W6.3: the label's new text is measured once, by the check that resolves its invalidation before the panel reads its
        // measure (the panel then reads the cached result), so the whole-program count is the one to compare.
        const Detail::WorkCounterScope text;
        label->SetText(L"Nom complet du document");
        RequireSucceeded(panel->ApplyLayout(host), "shape one changed label");
        Require(text.Delta().layout.measureOverrideExecutions == 1u, "content mutation dirties only its own cached leaf");
    }
    const auto afterText = panel->DebugGetMeasureCount();
    field->SetVisible(false);
    RequireSucceeded(panel->ApplyLayout(host), "omit hidden editor");
    Require(panel->DebugGetMeasureCount() == afterText, "visibility changes reuse remaining siblings");
    field->SetVisible(true);
    RequireSucceeded(panel->ApplyLayout(host), "restore unchanged editor");
    Require(panel->DebugGetMeasureCount() == afterText + 1u, "restored availability remeasures that leaf once");
    panel->SetDensity(Density::Compact);
    RequireSucceeded(panel->ApplyLayout(host), "density changes inherited typography and chrome");
    Require(panel->DebugGetMeasureCount() == afterText + 5u, "all density-dependent leaves are remeasured once");
}

void TestFlexMeasureCallbacksCannotPublishStaleOwnershipOrGeometry()
{
    for (int scenario = 0; scenario < 5; ++scenario)
    {
        ControlHost host;
        auto root     = std::make_unique<FlexPanel>();
        auto* panel   = root.get();
        auto* probe   = panel->AddChild<MeasuredProbe>();
        auto* sibling = panel->AddChild<MeasuredProbe>();
        probe->SetFocusable(true);
        sibling->SetBounds(D2D1::RectF(70.0f, 80.0f, 90.0f, 100.0f));
        panel->SetBounds(D2D1::RectF(0.0f, 0.0f, 300.0f, 200.0f));
        host.SetRoot(std::move(root));
        ControlHost destination;
        const auto siblingBounds = sibling->GetBounds();
        probe->measureCallback   = [&, scenario]
        {
            if (scenario == 0)
                host.SetRoot({});
            else if (scenario == 1)
                panel->ClearChildren();
            else if (scenario == 2)
                destination.SetRoot(panel->TakeChild(0u));
            else if (scenario == 3)
                sibling->SetBounds(D2D1::RectF(1.0f, 2.0f, 3.0f, 4.0f));
            else
                host.SetFocusControl(probe, false);
        };
        const auto lifetime = GetControlLifetimeToken(*panel);
        Require(panel->ApplyLayout(host) == E_ABORT, "measurement callback retirement, clearing, reparenting and foreign geometry abort stale layout");
        if (! lifetime.expired())
        {
            Require(panel->GetContentSize().width == 0.0f, "aborted measurement cannot publish content extent");
            if (scenario == 2)
                Require(SameBounds(sibling->GetBounds(), siblingBounds), "reparenting fails before any surviving sibling bounds are committed");
        }
    }
}

void TestFlexBoundsCallbacksCannotPublishRetiredOrSupersededPasses()
{
    for (int scenario = 0; scenario < 6; ++scenario)
    {
        ControlHost host;
        auto root    = std::make_unique<FlexPanel>();
        auto* panel  = root.get();
        auto* first  = panel->AddChild<MeasuredProbe>();
        auto* second = panel->AddChild<MeasuredProbe>();
        first->SetFocusable(true);
        host.SetRoot(std::move(root));
        panel->SetBounds(D2D1::RectF(0.0f, 0.0f, 300.0f, 200.0f));
        const auto secondBounds = second->GetBounds();
        bool nested             = false;
        first->boundsCallback   = [&, scenario]
        {
            if (scenario == 0)
                host.SetRoot({});
            else if (scenario == 1)
                panel->ClearChildren();
            else if (scenario == 2 && ! nested)
            {
                nested = true;
                RequireSucceeded(panel->ApplyLayout(host), "nested newer arrangement is authoritative");
            }
            else if (scenario == 3)
                second->SetBounds(D2D1::RectF(1.0f, 2.0f, 3.0f, 4.0f));
            else if (scenario == 4)
                host.SetFocusControl(first, false);
            else if (scenario == 5)
                second->SetVisible(false);
        };
        const auto lifetime = GetControlLifetimeToken(*panel);
        Require(panel->ApplyLayout(host) == E_ABORT, "extensible bounds callbacks cannot publish a retired or superseded pass");
        if (! lifetime.expired() && scenario == 3)
            Require(! SameBounds(second->GetBounds(), secondBounds) && panel->GetContentSize().width == 0.0f,
                    "callback-authored geometry survives while stale content extent is rejected");
        if (! lifetime.expired() && scenario == 2)
            Require(nested && panel->GetContentSize().width > 0.0f && second->GetBounds().top > first->GetBounds().top,
                    "the completed newer arrangement keeps its bounds and extent when its older caller aborts");
        if (! lifetime.expired() && (scenario == 4 || scenario == 5))
            Require(panel->GetContentSize().width == 0.0f, "focus and model callbacks cannot publish stale layout extent");
    }

    ControlHost host;
    auto root   = std::make_unique<Panel>();
    auto* outer = root->AddChild<FlexPanel>();
    auto* first = outer->AddChild<MeasuredProbe>();
    outer->AddChild<MeasuredProbe>();
    auto* foreign = root->AddChild<FlexPanel>();
    foreign->AddChild<MeasuredProbe>();
    host.SetRoot(std::move(root));
    outer->SetBounds(D2D1::RectF(0.0f, 0.0f, 300.0f, 200.0f));
    foreign->SetBounds(D2D1::RectF(400.0f, 0.0f, 700.0f, 200.0f));
    first->boundsCallback = [&]() { RequireSucceeded(foreign->ApplyLayout(host), "newer layout outside the active branch completes"); };
    Require(outer->ApplyLayout(host) == E_ABORT && outer->GetContentSize().width == 0.0f && foreign->GetContentSize().width > 0.0f,
            "a nested foreign layout cannot disguise its geometry changes as accepted descendants of the older caller");
}

void TestFlexNestedMeasureCannotReplaceArrangementSnapshots()
{
    for (const bool attached : {false, true})
    {
        for (const auto orientation : {StackOrientation::Horizontal, StackOrientation::Vertical})
        {
            ControlHost host;
            auto root    = std::make_unique<FlexPanel>();
            auto* panel  = root.get();
            auto* first  = panel->AddChild<MeasuredProbe>();
            auto* second = panel->AddChild<MeasuredProbe>();
            RequireSucceeded(panel->SetOrientation(orientation), "nested measure fixture orientation");
            panel->SetBounds(D2D1::RectF(100.25f, 200.5f, 400.25f, 400.5f));
            second->SetBounds(D2D1::RectF(501.0f, 502.0f, 541.0f, 522.0f));
            if (attached)
                host.SetRoot(std::move(root));
            const auto secondBefore = second->GetBounds();
            bool measured           = false;
            first->boundsCallback   = [&]
            {
                if (measured)
                    return;
                measured = true;
                DesiredSize desired;
                RequireSucceeded(panel->Measure({host}, LayoutConstraints::AtMost(300.0f, 200.0f), desired),
                                 "a nested pure measure can complete during a bounds callback");
                Require(desired.sizeDip.width > 0.0f && desired.sizeDip.height > 0.0f, "nested measure returns usable desired geometry");
            };
            Require(panel->ApplyLayout(host) == E_ABORT && measured,
                    "nested measurement supersedes the shared arrangement snapshot before another child is moved");
            Require(SameBounds(second->GetBounds(), secondBefore) && panel->GetContentSize().width == 0.0f,
                    "the older pass cannot apply local scratch coordinates or publish its extent");
            first->boundsCallback = {};
            RequireSucceeded(panel->ApplyLayout(host), "a fresh arrangement succeeds after nested measurement");
            Require(second->GetBounds().left >= panel->GetBounds().left && second->GetBounds().top >= panel->GetBounds().top &&
                        panel->GetContentSize().width > 0.0f,
                    "the fresh pass translates all children to the nonzero panel origin");
        }
    }
}

void TestFlexClearChildrenPreservesCallbackAuthoredReplacementOptions()
{
    ControlHost host;
    auto root    = std::make_unique<FlexPanel>();
    auto* panel  = root.get();
    auto* sender = panel->AddChild<FlexDetachProbe>();
    RequireSucceeded(panel->SetChildOptions(sender, Fixed(40.0f, 20.0f)), "original unsupported child has an explicit extent");
    panel->SetBounds(D2D1::RectF(12.0f, 20.0f, 312.0f, 220.0f));
    host.SetRoot(std::move(root));
    const auto ownerLifetime = GetControlLifetimeToken(*panel);
    const auto oldLifetime   = GetControlLifetimeToken(*sender);
    Panel* replacement       = nullptr;
    HRESULT callbackResult   = E_UNEXPECTED;
    size_t detachCalls       = 0u;
    sender->onDetach         = std::make_shared<const std::function<void()>>([&]() noexcept
    {
        ++detachCalls;
        if (ownerLifetime.expired())
        {
            callbackResult = E_ABORT;
            return;
        }
        try
        {
            replacement    = panel->AddChild<Panel>();
            callbackResult = replacement ? panel->SetChildOptions(replacement, Fixed(73.0f, 29.0f)) : E_FAIL;
        }
        catch (const std::bad_alloc&)
        {
            Failure::FailAllocation();
        }
    });
    panel->ClearChildren();
    Require(detachCalls == 1u && callbackResult == S_OK && oldLifetime.expired() && replacement && panel->GetLogicalChildCount() == 1u,
            "the original detach callback creates and configures a live replacement");
    RequireSucceeded(panel->ApplyLayout(host), "ClearChildren preserves callback-authored explicit sizing for the unsupported replacement");
    Require(Close(replacement->GetBounds().right - replacement->GetBounds().left, 73.0f) &&
                Close(replacement->GetBounds().bottom - replacement->GetBounds().top, 29.0f),
            "the replacement receives its newer explicit extent after the older clear returns");
}

void TestFlexRepresentedEndpointsPreserveMinimaAndOrder()
{
    const HRESULT arithmetic = HRESULT_FROM_WIN32(ERROR_ARITHMETIC_OVERFLOW);
    for (const bool attached : {false, true})
    {
        for (const auto orientation : {StackOrientation::Horizontal, StackOrientation::Vertical})
        {
            for (const auto flow : {FlowDirection::LeftToRight, FlowDirection::RightToLeft})
            {
                for (const auto origin :
                     {D2D1::Point2F(1.0e20f, 0.0f), D2D1::Point2F(-1.0e20f, 0.0f), D2D1::Point2F(0.0f, 1.0e20f), D2D1::Point2F(0.0f, -1.0e20f)})
                {
                    ControlHost host;
                    auto root    = std::make_unique<FlexPanel>();
                    auto* panel  = root.get();
                    auto* first  = panel->AddChild<MeasuredProbe>();
                    auto* second = panel->AddChild<MeasuredProbe>();
                    RequireSucceeded(panel->SetOrientation(orientation), "extreme-origin orientation");
                    panel->SetFlowDirection(flow);
                    panel->SetBounds(D2D1::RectF(10.25f, 20.5f, 410.25f, 220.5f));
                    if (attached)
                        host.SetRoot(std::move(root));
                    RequireSucceeded(panel->ApplyLayout(host), "extreme-origin fixture has an earlier valid layout");
                    const auto firstBefore  = first->GetBounds();
                    const auto secondBefore = second->GetBounds();
                    const auto content      = panel->GetContentSize();
                    const auto overflow     = panel->HasLayoutOverflow();
                    size_t callbacks        = 0u;
                    first->boundsCallback   = [&] { ++callbacks; };
                    second->boundsCallback  = [&] { ++callbacks; };
                    panel->SetBounds(D2D1::RectF(origin.x, origin.y, origin.x + 400.0f, origin.y + 200.0f));
                    Require(panel->ApplyLayout(host) == arithmetic && callbacks == 0u && SameBounds(first->GetBounds(), firstBefore) &&
                                SameBounds(second->GetBounds(), secondBefore) && panel->GetContentSize().width == content.width &&
                                panel->GetContentSize().height == content.height && panel->HasLayoutOverflow() == overflow,
                            "collapsed positive extents fail before any geometry callback and preserve the earlier published layout");
                }
            }
        }
    }
    for (const auto orientation : {StackOrientation::Horizontal, StackOrientation::Vertical})
    {
        for (const auto flow : {FlowDirection::LeftToRight, FlowDirection::RightToLeft})
        {
            for (const float gap : {0.0f, 6.0f, 12.0f})
            {
                for (const float origin : {1.1f, 15.6f, 1023.2f, 1200.2f, -1.1f, -15.6f, -1023.2f, -1200.2f})
                {
                    ControlHost host;
                    FlexPanel panel;
                    RequireSucceeded(panel.SetOrientation(orientation), "fractional-origin orientation");
                    RequireSucceeded(panel.SetGap(gap), "fractional-origin gap");
                    panel.SetFlowDirection(flow);
                    panel.SetBounds(D2D1::RectF(origin, origin, origin + 400.0f, origin + 200.0f));
                    std::array<MeasuredProbe*, 3> children{};
                    for (auto*& child : children)
                    {
                        child                  = panel.AddChild<MeasuredProbe>();
                        child->desired.sizeDip = D2D1::SizeF(48.001f, 29.3f);
                        FlexChildOptions options;
                        options.alignment              = LayoutAlignment::Start;
                        options.constraints.minimumDip = child->desired.sizeDip;
                        RequireSucceeded(panel.SetChildOptions(child, options), "fractional-origin minima");
                    }
                    RequireSucceeded(panel.ApplyLayout(host), "ordinary fractional origins remain arrangeable");
                    std::array<D2D1_RECT_F, 3> before{};
                    for (size_t index = 0; index < children.size(); ++index)
                    {
                        before[index] = children[index]->GetBounds();
                        Require(before[index].right - before[index].left >= 48.001f && before[index].bottom - before[index].top >= 29.3f,
                                "represented endpoints preserve exact declared minima without an epsilon");
                        if (index == 0u)
                            continue;
                        const float distance = orientation == StackOrientation::Vertical ? before[index].top - before[index - 1u].bottom
                                               : flow == FlowDirection::RightToLeft      ? before[index - 1u].left - before[index].right
                                                                                         : before[index].left - before[index - 1u].right;
                        Require(distance >= gap, "corrected far edges preserve sibling order and the declared gap");
                    }
                    const auto count = panel.DebugGetMeasureCount();
                    RequireSucceeded(panel.ApplyLayout(host), "unchanged fractional arrangement repeats");
                    Require(panel.DebugGetMeasureCount() == count, "endpoint staging reuses unchanged measurement caches");
                    for (size_t index = 0; index < children.size(); ++index)
                        Require(SameBounds(children[index]->GetBounds(), before[index]), "unchanged represented geometry is stable");
                }
            }
        }
    }
    for (const auto orientation : {StackOrientation::Horizontal, StackOrientation::Vertical})
    {
        for (const auto flow : {FlowDirection::LeftToRight, FlowDirection::RightToLeft})
        {
            for (const auto alignment : {LayoutAlignment::Start, LayoutAlignment::Center, LayoutAlignment::End, LayoutAlignment::Stretch})
            {
                for (const float origin : {0.7f, 1.1f, -0.7f, -15.6f})
                {
                    ControlHost host;
                    FlexPanel panel;
                    RequireSucceeded(panel.SetOrientation(orientation), "fractional padded orientation");
                    RequireSucceeded(panel.SetPadding(12.0f, 12.0f, 12.0f, 12.0f), "fractional padded insets");
                    panel.SetFlowDirection(flow);
                    panel.SetBounds(D2D1::RectF(origin, origin, origin + 400.0f, origin + 200.0f));
                    auto* child       = panel.AddChild<Panel>();
                    auto options      = Fixed(48.0f, 20.0f);
                    options.alignment = alignment;
                    RequireSucceeded(panel.SetChildOptions(child, options), "fractional padded child alignment");
                    RequireSucceeded(panel.ApplyLayout(host), "ordinary fractional padded layouts stay arrangeable");
                    const auto bounds = child->GetBounds();
                    const auto parent = panel.GetBounds();
                    Require(static_cast<double>(bounds.left) - parent.left >= 12.0 && static_cast<double>(bounds.top) - parent.top >= 12.0 &&
                                static_cast<double>(parent.right) - bounds.right >= 12.0 && static_cast<double>(parent.bottom) - bounds.bottom >= 12.0 &&
                                ! panel.HasLayoutOverflow(),
                            "exact represented insets remain present without reporting a false fractional-padding overflow");
                }
            }
            for (const float origin : {0.7f, 1.1f, -0.7f, -15.6f})
            {
                ControlHost host;
                FlexPanel panel;
                RequireSucceeded(panel.SetOrientation(orientation), "fractional capped growth orientation");
                RequireSucceeded(panel.SetPadding(12.0f, 12.0f, 12.0f, 12.0f), "fractional capped growth insets");
                panel.SetFlowDirection(flow);
                panel.SetBounds(D2D1::RectF(origin, origin, origin + 400.0f, origin + 200.0f));
                auto* child                          = panel.AddChild<Panel>();
                auto options                         = Fixed(30.0f, 20.0f);
                options.grow                         = 1.0f;
                options.alignment                    = LayoutAlignment::Stretch;
                options.constraints.maximumWidthDip  = 60.0f;
                options.constraints.maximumHeightDip = 60.0f;
                RequireSucceeded(panel.SetChildOptions(child, options), "fractional capped growth and Stretch");
                RequireSucceeded(panel.ApplyLayout(host), "optional capped expansion may round inward above the intrinsic minimum");
                const auto bounds   = child->GetBounds();
                const double width  = static_cast<double>(bounds.right) - bounds.left;
                const double height = static_cast<double>(bounds.bottom) - bounds.top;
                Require(width >= 59.0 && width <= 60.0 && height >= 59.0 && height <= 60.0 && ! panel.HasLayoutOverflow(),
                        "capped growth and Stretch use available represented space while preserving minima and exact caps");
            }
            ControlHost host;
            FlexPanel panel;
            RequireSucceeded(panel.SetOrientation(orientation), "coarse cross-axis orientation");
            panel.SetFlowDirection(flow);
            const auto parent = orientation == StackOrientation::Horizontal ? D2D1::RectF(0.0f, 1.0e8f, 400.0f, 1.0e8f + 128.0f)
                                                                            : D2D1::RectF(1.0e8f, 0.0f, 1.0e8f + 128.0f, 400.0f);
            panel.SetBounds(parent);
            auto* child       = panel.AddChild<Panel>();
            auto options      = Fixed(20.0f, 20.0f);
            options.alignment = LayoutAlignment::End;
            RequireSucceeded(panel.SetChildOptions(child, options), "coarse cross-axis end alignment");
            RequireSucceeded(panel.ApplyLayout(host), "end alignment uses the represented line endpoint");
            const auto before = child->GetBounds();
            Require(before.right - before.left >= 20.0f && before.bottom - before.top >= 20.0f && before.left >= parent.left && before.top >= parent.top &&
                        before.right <= parent.right && before.bottom <= parent.bottom && ! panel.HasLayoutOverflow(),
                    "corrected end alignment preserves minima inside its parent in both logical directions");
            RequireSucceeded(panel.SetPadding(4.0f, 4.0f, 4.0f, 4.0f), "positive padding at coarse coordinates");
            Require(panel.ApplyLayout(host) == arithmetic && SameBounds(child->GetBounds(), before),
                    "collapsed positive padding fails before committing child geometry");
            RequireSucceeded(orientation == StackOrientation::Horizontal ? panel.SetPadding(0.0f, 8.0f, 0.0f, 4.0f) : panel.SetPadding(8.0f, 0.0f, 4.0f, 0.0f),
                             "only the trailing positive inset collapses");
            Require(panel.ApplyLayout(host) == arithmetic && SameBounds(child->GetBounds(), before),
                    "the trailing inset is checked against the represented parent edge before child geometry");
            RequireSucceeded(orientation == StackOrientation::Horizontal ? panel.SetPadding(0.0f, 8.0f, 0.0f, 8.0f) : panel.SetPadding(8.0f, 0.0f, 8.0f, 0.0f),
                             "representable leading and trailing insets");
            RequireSucceeded(panel.ApplyLayout(host), "representable padding retains end alignment");
            const auto padded = child->GetBounds();
            Require(orientation == StackOrientation::Horizontal ? padded.top - parent.top >= 8.0f && parent.bottom - padded.bottom >= 8.0f
                                                                : padded.left - parent.left >= 8.0f && parent.right - padded.right >= 8.0f,
                    "both physical insets survive end alignment in either logical direction");
            Require(! panel.HasLayoutOverflow(), "representable end-aligned padding stays within its allocation");
        }
    }
    for (const bool grown : {false, true})
    {
        for (const bool capped : {false, true})
        {
            ControlHost host;
            FlexPanel panel;
            RequireSucceeded(panel.SetOrientation(StackOrientation::Horizontal), "coarse fractional-origin row");
            RequireSucceeded(panel.SetGap(6.0f), "coarse fractional-origin gap");
            panel.SetBounds(D2D1::RectF(1.0e8f, 0.0f, 1.0e8f + 48.0f, 100.0f));
            auto* first  = panel.AddChild<Panel>();
            auto* second = panel.AddChild<Panel>();
            auto options = Fixed(20.0f, 20.0f);
            options.grow = grown ? 1.0f : 0.0f;
            if (capped)
                options.constraints.maximumWidthDip = 20.0f;
            RequireSucceeded(panel.SetChildOptions(first, options), "coarse fractional-origin first extent");
            RequireSucceeded(panel.SetChildOptions(second, options), "coarse fractional-origin second extent");
            const auto firstBefore  = first->GetBounds();
            const auto secondBefore = second->GetBounds();
            const HRESULT result    = panel.ApplyLayout(host);
            if (capped)
                Require(result == arithmetic && SameBounds(first->GetBounds(), firstBefore) && SameBounds(second->GetBounds(), secondBefore),
                        "an incompatible hard maximum refuses partial inward rounding before geometry");
            else
            {
                RequireSucceeded(result, "uncapped partial inward rounding can be repaired in logical order");
                const auto a = first->GetBounds();
                const auto b = second->GetBounds();
                Require(a.right - a.left >= 20.0f && b.right - b.left >= 20.0f && b.left - a.right >= 6.0f &&
                            panel.GetContentSize().width >= b.right - a.left && panel.HasLayoutOverflow(),
                        "partial rounding preserves minima, spacing and truthful occupied extent/overflow");
            }
        }
    }
    ControlHost host;
    FlexPanel zero;
    auto* child = zero.AddChild<Panel>();
    RequireSucceeded(zero.SetChildOptions(child, Fixed(0.0f, 0.0f)), "zero extent remains a valid explicit size");
    zero.SetBounds(D2D1::RectF(1.1f, 2.2f, 101.1f, 102.2f));
    RequireSucceeded(zero.ApplyLayout(host), "legitimate zero-sized children remain accepted");
    Require(child->GetBounds().left == child->GetBounds().right && child->GetBounds().top == child->GetBounds().bottom,
            "zero-sized children are not expanded into visible targets");
}

void TestFlexBudgetsAndUnsupportedChildrenFailBeforeGeometryCommit()
{
    ControlHost host;
    FlexPanel unsupported;
    auto* child          = unsupported.AddChild<Panel>();
    const auto oldBounds = D2D1::RectF(4.0f, 5.0f, 6.0f, 7.0f);
    child->SetBounds(oldBounds);
    unsupported.SetBounds(D2D1::RectF(0.0f, 0.0f, 100.0f, 100.0f));
    Require(unsupported.ApplyLayout(host) == E_NOTIMPL && SameBounds(child->GetBounds(), oldBounds),
            "missing explicit fallback fails without geometry feedback");
    FlexPanel tooMany;
    for (size_t index = 0u; index <= FlexPanel::kMaxLayoutChildren; ++index)
        tooMany.AddChild<Label>(L"item");
    tooMany.SetBounds(D2D1::RectF(0.0f, 0.0f, 100.0f, 100.0f));
    Require(tooMany.ApplyLayout(host) == HRESULT_FROM_WIN32(ERROR_BUFFER_OVERFLOW) && tooMany.DebugGetMeasureCount() == 0u,
            "oversized child sets are rejected before shaping or arranging");
    FlexPanel tooLarge;
    auto* a = tooLarge.AddChild<Panel>();
    auto* b = tooLarge.AddChild<Panel>();
    RequireSucceeded(tooLarge.SetChildOptions(a, Fixed(1.0f, (std::numeric_limits<float>::max)())), "large finite explicit extent");
    RequireSucceeded(tooLarge.SetChildOptions(b, Fixed(1.0f, (std::numeric_limits<float>::max)())), "second large finite extent");
    tooLarge.SetBounds(D2D1::RectF(0.0f, 0.0f, 100.0f, 100.0f));
    Require(tooLarge.ApplyLayout(host) == HRESULT_FROM_WIN32(ERROR_ARITHMETIC_OVERFLOW) && SameBounds(a->GetBounds(), D2D1::RectF()),
            "aggregate arithmetic overflow fails before first child commit");
    FlexPanel tooMuchText;
    auto* nested            = tooMuchText.AddChild<FlexPanel>();
    auto* nestedLabel       = nested->AddChild<Label>(std::wstring(33'000u, L'x'));
    auto* otherLabel        = tooMuchText.AddChild<Label>(std::wstring(33'000u, L'y'));
    const auto nestedBounds = nested->GetBounds();
    tooMuchText.SetBounds(D2D1::RectF(0.0f, 0.0f, 500.0f, 300.0f));
    Require(tooMuchText.ApplyLayout(host) == HRESULT_FROM_WIN32(ERROR_BUFFER_OVERFLOW) && SameBounds(nested->GetBounds(), nestedBounds),
            "nested containers share one shaping budget instead of resetting the limit for every leaf");
    nestedLabel->SetText(L"Short nested label");
    otherLabel->SetText(L"Short following label");
    RequireSucceeded(tooMuchText.ApplyLayout(host), "shorter current content recovers after a shaping budget failure");
    size_t remaining = 4u;
    // The arrangement left this label's measurement in its measure cache, and a cached result consumes no units (W6.2).
    DesiredSize cached;
    Require(otherLabel->Measure({host, &remaining}, {}, cached) == S_OK && remaining == 4u, "a cached measurement consumes no shaping budget");
    ControlModelQueryAccess::DropMeasureCache(*otherLabel);
    DesiredSize untouched{.sizeDip = D2D1::SizeF(123.0f, 456.0f)};
    Require(otherLabel->Measure({host, &remaining}, {}, untouched) == HRESULT_FROM_WIN32(ERROR_BUFFER_OVERFLOW) && remaining == 4u &&
                untouched.sizeDip.width == 123.0f,
            "an inherited exhausted budget fails atomically before allocating text resources");
}

void TestIntrinsicPreparationIsSharedByNativeAndEmbeddedHosts()
{
    AttachedHostWindow native;
    ShowWindow(native.Hwnd(), SW_SHOWNOACTIVATE);
    auto root   = std::make_unique<FlexPanel>();
    auto* panel = root.get();
    auto* label = panel->AddChild<Label>(L"Première ligne");
    auto* next  = panel->AddChild<Button>(L"Continuer");
    native.Host().SetRoot(std::move(root));
    WindowHostBitmapCapture capture;
    Require(native.Host().DebugCaptureBitmap(capture), "native capture prepares pending intrinsic geometry");
    const auto oldTop = next->GetBounds().top;
    label->SetMultiline(true);
    label->SetText(L"Une explication beaucoup plus longue qui doit se replier et déplacer le bouton suivant lors de la préparation.");
    Require(native.Host().DebugCaptureBitmap(capture), "native preparation reflows changed content");
    Require(next->GetBounds().top > oldTop, "native preparation places following rows after measured wrapped content");
    GraphicsFixture graphics;
    RequireSucceeded(graphics.Create(), "intrinsic embedded WARP fixture");
    std::shared_ptr<GraphicsDevice> device;
    RequireSucceeded(GraphicsDevice::Create(graphics.device.get(), device), "intrinsic shared graphics pool");
    EmbeddedHost view;
    RequireSucceeded(view.Attach(device, StoppedTestClock()), "intrinsic embedded attach");
    auto embeddedRoot   = std::make_unique<FlexPanel>();
    auto* embeddedPanel = embeddedRoot.get();
    auto* embeddedLabel = embeddedPanel->AddChild<Label>(L"Description initiale");
    embeddedLabel->SetMultiline(true);
    auto* embeddedNext = embeddedPanel->AddChild<Button>(L"Terminer");
    view.Controls().SetRoot(std::move(embeddedRoot));
    RequireSucceeded(view.Prepare(240u, 200u, 96.0f), "initial intrinsic embedded preparation");
    const auto initialTop = embeddedNext->GetBounds().top;
    embeddedLabel->SetText(L"Une description traduite très longue qui remplit plusieurs lignes dans la largeur disponible.");
    Require(view.NeedsPreparation(), "intrinsic content invalidation requests embedded preparation");
    RequireSucceeded(view.Prepare(240u, 200u, 96.0f), "embedded retained-content reflow");
    Require(embeddedNext->GetBounds().top > initialTop, "embedded preparation uses the same measured row geometry");
    const auto measured   = embeddedPanel->DebugGetMeasureCount();
    const auto statistics = view.GetStatistics();
    graphics.Bind();
    for (int index = 0; index < 5; ++index)
        RequireSucceeded(view.Composite(graphics.context.get(), graphics.Viewport()), "unchanged intrinsic embedded composition");
    Require(embeddedPanel->DebugGetMeasureCount() == measured && view.GetStatistics().preparations == statistics.preparations,
            "cached composition performs no intrinsic measurement or preparation");
    RequireSucceeded(view.Prepare(360u, 300u, 144.0f), "DPI invalidation of intrinsic caches");
    Require(embeddedPanel->DebugGetMeasureCount() == measured + 2u, "DPI remeasures each visible leaf exactly once");
    view.SetVisible(false);
    Require(view.GetStatistics().surfaceBytes == 0u, "hidden intrinsic view releases its render surface");
    view.SetVisible(true);
    RequireSucceeded(view.Prepare(360u, 300u, 144.0f), "resume intrinsic view after hiding");
    Require(embeddedPanel->DebugGetMeasureCount() == measured + 4u, "hidden containers retire numeric shape entries and reconstruct once on resume");
    // N-17 of the later merges' review: a replaced device brings another text factory, so the next preparation measures
    // each visible leaf again. It kept the old measurements until some other change asked for layout.
    std::shared_ptr<GraphicsDevice> replacement;
    RequireSucceeded(GraphicsDevice::Create(graphics.device.get(), replacement), "intrinsic replacement graphics pool");
    RequireSucceeded(view.ReplaceDevice(replacement), "intrinsic device replacement");
    RequireSucceeded(view.Prepare(360u, 300u, 144.0f), "preparation after the device replacement");
    Require(embeddedPanel->DebugGetMeasureCount() == measured + 6u, "a replaced device remeasures each visible leaf once");
}
void TestIntrinsicReflowPreservesTextDraftAndCancelsMovedPress()
{
    GraphicsFixture graphics;
    RequireSucceeded(graphics.Create(), "reflow text/input WARP fixture");
    std::shared_ptr<GraphicsDevice> device;
    RequireSucceeded(GraphicsDevice::Create(graphics.device.get(), device), "reflow text/input graphics pool");
    EmbeddedHost view;
    RequireSucceeded(view.Attach(device, StoppedTestClock()), "reflow text/input view");
    auto root   = std::make_unique<FlexPanel>();
    auto* panel = root.get();
    auto* label = panel->AddChild<Label>(L"Short description");
    label->SetMultiline(true);
    auto* field        = panel->AddChild<TextField>(L"draft");
    auto* button       = panel->AddChild<Button>(L"Apply");
    size_t invocations = 0u;
    button->SetOnClick([&] { ++invocations; });
    view.Controls().SetRoot(std::move(root));
    RequireSucceeded(view.Prepare(260u, 260u), "prepare intrinsic text/input controls");
    view.Controls().SetFocusControl(field);
    EmbeddedTextInputSnapshot before;
    Require(view.ReadTextInput(before) == S_OK, "read focused application text service");
    auto composition                  = before.state;
    composition.text                  = L"候補";
    composition.caretIndex            = composition.text.size();
    composition.compositionStartIndex = 0u;
    composition.compositionEndIndex   = composition.text.size();
    RequireSucceeded(view.ApplyTextInput(before.revision, composition, EmbeddedTextInputAction::Preview), "preview an application composition draft");
    label->SetText(L"A much longer localized description that reflows several lines above the active editor and changes the following button position.");
    RequireSucceeded(view.Prepare(260u, 260u), "prepare layout while a composition draft is active");
    EmbeddedTextInputSnapshot after;
    Require(view.ReadTextInput(after) == S_OK && after.focusId == before.focusId && after.state.text == composition.text &&
                after.state.compositionStartIndex == composition.compositionStartIndex && after.state.compositionEndIndex == composition.compositionEndIndex &&
                view.Controls().GetFocusControl() == field,
            "intrinsic reflow preserves logical focus and application composition state");
    RequireSucceeded(view.ApplyTextInput(after.revision, {}, EmbeddedTextInputAction::Cancel), "cancel reflowed composition");
    Require(field->GetText() == L"draft", "composition cancellation restores the original draft after reflow");
    RequireSucceeded(view.Prepare(260u, 260u), "prepare canceled draft");
    const auto press = button->GetBounds();
    const auto event = [&](PointerAction action, const D2D1_RECT_F& bounds)
    { return PointerEvent{.action = action, .xPixels = (bounds.left + bounds.right) * 0.5f, .yPixels = (bounds.top + bounds.bottom) * 0.5f}; };
    Require(view.DispatchPointer(event(PointerAction::Down, press)), "start a press on current intrinsic geometry");
    Require(view.Controls().GetCapturedControl() == button, "button holds a logical press before reflow");
    label->SetText(L"Short again");
    RequireSucceeded(view.Prepare(260u, 260u), "reflow a currently pressed control");
    Require(view.Controls().GetCapturedControl() == nullptr, "layout preparation cancels a press whose bounds moved during the traversal");
    static_cast<void>(view.DispatchPointer(event(PointerAction::Up, button->GetBounds())));
    Require(invocations == 0u, "a stale press cannot commit against the new rectangle");
}

// A fixed extent (its minimum equal to its maximum) at an inexact origin has no float endpoint exactly at its span. The
// nearest one is accepted instead of failing the layout at ordinary window widths and offsets.
void TestFlexFixedExtentsArrangeAtInexactOrigins()
{
    for (const auto orientation : {StackOrientation::Horizontal, StackOrientation::Vertical})
    {
        for (const float origin : {0.1f, 0.3f, 1.1f, 10.3f, 100.1f, 250.3f, 1023.7f})
        {
            ControlHost host;
            FlexPanel panel;
            RequireSucceeded(panel.SetOrientation(orientation), "fixed-extent orientation");
            panel.SetBounds(D2D1::RectF(origin, origin, origin + 400.0f, origin + 300.0f));
            std::array<MeasuredProbe*, 3> children{};
            for (auto*& child : children)
            {
                child                  = panel.AddChild<MeasuredProbe>();
                child->desired.sizeDip = D2D1::SizeF(48.0f, 24.0f);
                FlexChildOptions options;
                options.alignment                    = LayoutAlignment::Start;
                options.constraints.minimumDip       = D2D1::SizeF(48.0f, 24.0f);
                options.constraints.maximumWidthDip  = 48.0f;
                options.constraints.maximumHeightDip = 24.0f;
                RequireSucceeded(panel.SetChildOptions(child, options), "fixed-extent options");
            }
            RequireSucceeded(panel.ApplyLayout(host), "fixed extents arrange at an inexact origin");
            for (const auto* child : children)
            {
                const auto bounds = child->GetBounds();
                Require(std::abs((bounds.right - bounds.left) - 48.0f) <= 1.0e-3f && std::abs((bounds.bottom - bounds.top) - 24.0f) <= 1.0e-3f,
                        "a fixed extent keeps its size to within the endpoint's rounding");
            }
        }
    }
}

// A RadioButton measures the chrome it paints beside its label (40 DIP), not a push button's (24 DIP), so its label is
// not clipped at its natural width.
void TestRadioButtonMeasuresTheChromeItPaints()
{
    ControlHost host;
    Button button(L"Option with a longer label");
    RadioButton radio(L"Option with a longer label");
    DesiredSize buttonSize;
    DesiredSize radioSize;
    RequireSucceeded(button.Measure({host}, {}, buttonSize), "the push button measures");
    RequireSucceeded(radio.Measure({host}, {}, radioSize), "the radio button measures");
    Require(radioSize.sizeDip.width >= buttonSize.sizeDip.width + 15.9f && radioSize.sizeDip.width <= buttonSize.sizeDip.width + 16.1f,
            "the radio button's natural width holds its label beside the circle");
}

// A layout that fails (here an unsupported child without an explicit size) keeps its previous geometry and the frame
// still paints; the layout applies once the content is fixed.
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027)
class AllocationRetryLayout final : public Control
{
public:
    AllocationRetryLayout()
    {
        EnableIntrinsicLayout();
    }
    unsigned failures = 0u;
    unsigned attempts = 0u;
    void RetryNewRequest()
    {
        RequestIntrinsicLayout();
    }
    void Paint(ControlHost&) const override
    {
    }

protected:
    HRESULT PrepareIntrinsicLayout(const MeasureContext&) noexcept override
    {
        ++attempts;
        if (failures != 0u)
        {
            --failures;
            return E_OUTOFMEMORY;
        }
        return S_OK;
    }
};
#pragma warning(pop)

void TestIntrinsicLayoutAllocationRetryIsBounded()
{
    // The Debug layout verification (W6.3) lays the tree out again after a successful pass, which meets the injected
    // allocation failure a second time: this count cannot run under it.
    const bool verifyingLayout = DxUi::Detail::LayoutScopeVerificationEnabled();
    static_cast<void>(DxUi::Detail::SetLayoutScopeVerificationForTest(false));
    const auto restoreVerification =
        wil::scope_exit([verifyingLayout] noexcept { static_cast<void>(DxUi::Detail::SetLayoutScopeVerificationForTest(verifyingLayout)); });
    GraphicsFixture graphics;
    RequireSucceeded(graphics.Create(), "allocation retry WARP fixture");
    std::shared_ptr<GraphicsDevice> device;
    RequireSucceeded(GraphicsDevice::Create(graphics.device.get(), device), "allocation retry graphics");
    EmbeddedHost view;
    RequireSucceeded(view.Attach(device, StoppedTestClock()), "allocation retry attach");
    auto owned       = std::make_unique<AllocationRetryLayout>();
    auto* layout     = owned.get();
    layout->failures = 1u;
    view.Controls().SetRoot(std::move(owned));
    Require(view.Prepare(240u, 200u, 96.0f) == S_FALSE && layout->attempts == 1u, "first allocation failure requests one cooperative retry");
    RequireSucceeded(view.Prepare(240u, 200u, 96.0f), "transient allocation retry succeeds");
    Require(layout->attempts == 2u && ! view.NeedsPreparation(), "successful retry settles without an idle loop");
    const auto previousBounds = layout->GetBounds();
    layout->failures          = 4u;
    layout->RetryNewRequest();
    Require(view.Prepare(240u, 200u, 96.0f) == S_FALSE, "new request gets a fresh retry allowance");
    RequireSucceeded(view.Prepare(240u, 200u, 96.0f), "persistent failure retains previous geometry and paints");
    Require(layout->attempts == 4u && ! view.NeedsPreparation() && SameBounds(layout->GetBounds(), previousBounds),
            "persistent allocation failure stops after two attempts and keeps geometry");
    RequireSucceeded(view.Prepare(240u, 200u, 96.0f), "idle preparation remains safe");
    Require(layout->attempts == 4u, "idle frames do not retry persistent allocation failure");
    layout->failures = 0u;
    layout->RetryNewRequest();
    RequireSucceeded(view.Prepare(240u, 200u, 96.0f), "later explicit request can recover");
    Require(layout->attempts == 5u, "later request performs a new layout");
}
void TestIntrinsicLayoutFailureKeepsPaintingThePreviousGeometry()
{
    GraphicsFixture graphics;
    RequireSucceeded(graphics.Create(), "layout failure WARP fixture");
    std::shared_ptr<GraphicsDevice> device;
    RequireSucceeded(GraphicsDevice::Create(graphics.device.get(), device), "layout failure graphics");
    EmbeddedHost view;
    RequireSucceeded(view.Attach(device, StoppedTestClock()), "layout failure attach");
    auto root           = std::make_unique<FlexPanel>();
    auto* panel         = root.get();
    auto* label         = panel->AddChild<Label>(L"Name");
    auto* next          = panel->AddChild<Button>(L"Continue");
    auto* unsupported   = panel->AddChild<Panel>();
    const auto authored = D2D1::RectF(4.0f, 5.0f, 6.0f, 7.0f);
    unsupported->SetBounds(authored);
    view.Controls().SetRoot(std::move(root));
    RequireSucceeded(view.Prepare(240u, 200u, 96.0f), "a failing layout still prepares and paints the frame");
    Require(SameBounds(unsupported->GetBounds(), authored), "the failed pass committed no geometry");
    RequireSucceeded(view.Prepare(240u, 200u, 96.0f), "the next frame paints too, without retrying an unchanged failure");
    RequireSucceeded(panel->SetChildOptions(unsupported, Fixed(20.0f, 20.0f)), "the application gives the child an explicit size");
    RequireSucceeded(view.Prepare(240u, 200u, 96.0f), "the fixed content prepares");
    Require(next->GetBounds().right > next->GetBounds().left && label->GetBounds().bottom <= next->GetBounds().top,
            "the layout applies once the content is fixed");
}

// A layout owner below a plain container that was hidden is laid out when the container is shown, although no owner on
// the container's own ancestor chain asks for it.
void TestIntrinsicLayoutReachesOwnersUnderAShownContainer()
{
    GraphicsFixture graphics;
    RequireSucceeded(graphics.Create(), "shown container WARP fixture");
    std::shared_ptr<GraphicsDevice> device;
    RequireSucceeded(GraphicsDevice::Create(graphics.device.get(), device), "shown container graphics");
    EmbeddedHost view;
    RequireSucceeded(view.Attach(device, StoppedTestClock()), "shown container attach");
    auto root   = std::make_unique<Panel>();
    auto* page  = root->AddChild<Panel>();
    auto* flex  = page->AddChild<FlexPanel>();
    auto* label = flex->AddChild<Label>(L"Name");
    auto* next  = flex->AddChild<Button>(L"Continue");
    page->SetBounds(D2D1::RectF(0.0f, 0.0f, 240.0f, 200.0f));
    flex->SetBounds(D2D1::RectF(0.0f, 0.0f, 240.0f, 200.0f));
    page->SetVisible(false);
    view.Controls().SetRoot(std::move(root));
    RequireSucceeded(view.Prepare(240u, 200u, 96.0f), "the hidden page prepares nothing");
    page->SetVisible(true);
    Require(view.NeedsPreparation(), "showing the page asks for a preparation");
    RequireSucceeded(view.Prepare(240u, 200u, 96.0f), "the shown page prepares");
    Require(next->GetBounds().right > next->GetBounds().left && label->GetBounds().bottom <= next->GetBounds().top,
            "the FlexPanel under the shown page is laid out");
}

void TestTextFieldFontRolePreservesEmbeddedCompositionAndUpdatesGeometry()
{
    using namespace DxUi;
    GraphicsFixture graphics;
    RequireSucceeded(graphics.Create(), "font-role embedded WARP fixture");
    std::shared_ptr<GraphicsDevice> device;
    RequireSucceeded(GraphicsDevice::Create(graphics.device.get(), device), "font-role shared graphics pool");
    EmbeddedHost view;
    RequireSucceeded(view.Attach(device, StoppedTestClock()), "font-role embedded attach");

    auto root   = std::make_unique<FlexPanel>();
    auto* panel = root.get();
    auto* field = panel->AddChild<TextField>(L"iiiiiiiiiiiiiiiiiiiiiiii");
    field->SetMultiline(true);
    // Keep Body's narrow glyphs on one line while a Monospace run exceeds the text viewport,
    // so the same interior ACP proves both the role change and embedded hit-test geometry.
    RequireSucceeded(panel->SetChildOptions(field, Fixed(120.0f, 120.0f)), "font-role embedded editor extent");
    RequireSucceeded(panel->SetOrientation(StackOrientation::Vertical), "font-role embedded editor flow");
    view.Controls().SetRoot(std::move(root));
    RequireSucceeded(view.Prepare(320u, 180u, 96.0f), "prepare embedded Body-role editor");
    view.Controls().SetFocusControl(field);
    RequireSucceeded(view.Prepare(320u, 180u, 96.0f), "prepare embedded Body-role caret geometry after focus changes");

    EmbeddedTextInputSnapshot before;
    Require(view.ReadTextInput(before) == S_OK && before.caretBoundsDip.has_value(), "embedded Body-role text geometry is published");
    NativeTextInputState composition  = before.state;
    composition.selectionAnchorIndex  = 2u;
    composition.caretIndex            = 6u;
    composition.compositionStartIndex = 2u;
    composition.compositionEndIndex   = 6u;
    RequireSucceeded(view.ApplyTextInput(before.revision, composition, EmbeddedTextInputAction::Preview), "preview an embedded composition before role change");
    EmbeddedTextInputSnapshot preview;
    Require(view.ReadTextInput(preview) == S_OK && preview.state.compositionStartIndex == composition.compositionStartIndex,
            "embedded composition is active before changing typography");

    D2D1_RECT_F bodyCaret{};
    Require(field->DebugGetCaretRect(view.Controls(), 18u, bodyCaret), "embedded Body role measures a wrapped caret");
    field->SetFontRole(FontRole::Monospace);
    Require(view.NeedsPreparation(), "font role invalidation requests event-driven embedded preparation");
    RequireSucceeded(view.Prepare(320u, 180u, 96.0f), "prepare embedded Monospace editor");
    EmbeddedTextInputSnapshot after;
    Require(view.ReadTextInput(after) == S_OK && after.state.text == preview.state.text &&
                after.state.selectionAnchorIndex == preview.state.selectionAnchorIndex && after.state.caretIndex == preview.state.caretIndex &&
                after.state.compositionStartIndex == preview.state.compositionStartIndex &&
                after.state.compositionEndIndex == preview.state.compositionEndIndex,
            "font role reflow preserves embedded draft, selection and active composition");
    D2D1_RECT_F monoCaret{};
    Require(field->DebugGetCaretRect(view.Controls(), 18u, monoCaret) && monoCaret.top > bodyCaret.top + 4.0f,
            "embedded caret geometry uses the selected Monospace role");
    size_t hitIndex                = 0u;
    const D2D1_POINT_2F caretPoint = D2D1::Point2F(monoCaret.left + 0.1f, (monoCaret.top + monoCaret.bottom) * 0.5f);
    Require(view.HitTestTextInput(after.revision, caretPoint, hitIndex) == S_OK && hitIndex == 18u,
            "embedded text-service hit testing resolves the refreshed Monospace caret at ACP 18");
    RequireSucceeded(view.ApplyTextInput(after.revision, {}, EmbeddedTextInputAction::Cancel), "cancel embedded composition after typography test");
    Require(field->GetText() == L"iiiiiiiiiiiiiiiiiiiiiiii", "font role and composition cancellation preserve the underlying draft");
}

void TestTextFieldFontRoleReturnsAfterEmbeddedPreparationOwnerRetires()
{
    using namespace DxUi;
    GraphicsFixture graphics;
    RequireSucceeded(graphics.Create(), "font-role retirement WARP fixture");
    std::shared_ptr<GraphicsDevice> device;
    RequireSucceeded(GraphicsDevice::Create(graphics.device.get(), device), "font-role retirement graphics pool");

    struct RetirementContext
    {
        ControlHost* controls = nullptr;
        bool armed            = false;
    } retirement;
    EmbeddedHost view;
    retirement.controls = &view.Controls();
    const EmbeddedCallbacks callbacks{
        .context = &retirement,
        .requestPreparation =
            [](void* context) noexcept
    {
        const auto* state = static_cast<RetirementContext*>(context);
        if (state->armed)
            state->controls->SetRoot(std::unique_ptr<Control>{});
    },
    };
    RequireSucceeded(view.Attach(device, StoppedTestClock(callbacks)), "font-role retirement embedded attach");
    auto root   = std::make_unique<FlexPanel>();
    auto* field = root->AddChild<TextField>(L"draft");
    field->SetMultiline(true);
    view.Controls().SetRoot(std::move(root));
    RequireSucceeded(view.Prepare(240u, 120u, 96.0f), "prepare font-role retirement editor");
    retirement.armed = true;

    // The preparation callback retires the control through its host when the setter invalidates layout.
    // It does not re-enter EmbeddedHost; the setter must observe its expired control lifetime before continuing.
    field->SetFontRole(FontRole::Monospace);
    Require(view.Controls().GetRoot() == nullptr, "font-role setter returns safely after preparation retires its control");
}
} // namespace

// N-17 of the 10 October review: text wrapped to a width measured the space that ends each wrapped line, which hangs past
// that width, so two words wrapped one per line reported overflow at the width that holds either of them.
void TestWrappedTextIgnoresTheSpaceThatEndsEachLine()
{
    ControlHost host;
    Label word(L"Wwwwwww");
    DesiredSize one;
    RequireSucceeded(word.Measure({host}, {}, one), "measure one word");
    Label words(L"Wwwwwww Wwwwwww");
    words.SetMultiline(true);
    DesiredSize wrapped;
    const float width = one.sizeDip.width + 0.5f;
    RequireSucceeded(words.Measure({host}, {.maximumWidthDip = width}, wrapped), "measure two words at the width of one");
    Require(wrapped.sizeDip.height > one.sizeDip.height * 1.5f, "each word takes its own line");
    Require(! wrapped.overflow && wrapped.sizeDip.width <= width, "the wrapped words fit the width that holds either of them");
    words.SetMultiline(false);
    DesiredSize single;
    RequireSucceeded(words.Measure({host}, {}, single), "measure the words on one line");
    Require(single.sizeDip.width > 2.0f * one.sizeDip.width, "one line keeps the space between the words");
}

// Q16 of the 10 October review: a flex panel keeps each child's options in a record matched by index, so compacting
// the slots TakeChild left must move the records with their children; otherwise a child after the slot loses its options.
void TestFlexCompactChildrenKeepsEachChildsOptions()
{
    ControlHost host;
    auto root   = std::make_unique<FlexPanel>();
    auto* panel = root.get();
    auto* left  = panel->AddChild<Panel>();
    auto* gone  = panel->AddChild<Panel>();
    auto* right = panel->AddChild<Panel>();
    RequireSucceeded(panel->SetChildOptions(left, Fixed(40.0f, 20.0f)), "the first child has an explicit extent");
    RequireSucceeded(panel->SetChildOptions(gone, Fixed(50.0f, 20.0f)), "the second child has an explicit extent");
    RequireSucceeded(panel->SetChildOptions(right, Fixed(73.0f, 29.0f)), "the third child has an explicit extent");
    panel->SetBounds(D2D1::RectF(12.0f, 20.0f, 312.0f, 220.0f));
    host.SetRoot(std::move(root));
    RequireSucceeded(panel->ApplyLayout(host), "the three children lay out");
    auto taken = panel->TakeChild(1u);
    Require(taken.get() == gone && panel->CompactChildren() == 1u && panel->GetLogicalChildCount() == 2u, "the empty slot is removed");
    RequireSucceeded(panel->ApplyLayout(host), "the remaining children lay out after the compaction");
    Require(Close(right->GetBounds().right - right->GetBounds().left, 73.0f) && Close(right->GetBounds().bottom - right->GetBounds().top, 29.0f) &&
                Close(left->GetBounds().right - left->GetBounds().left, 40.0f),
            "each child keeps the extent its options give it");
}

namespace
{
// ---- Measure cache (performance and motion plan W6.2; Specs/UI/UI_ControlsAndLayout.md, "Measure cache") ----

void PrintLine(const std::string& text)
{
    std::cerr << text;
}

// Bitwise: the cache must return exactly what MeasureOverride computed.
[[nodiscard]] bool SameMeasure(const DesiredSize& a, const DesiredSize& b) noexcept
{
    const auto bits = [](float value) noexcept { return std::bit_cast<uint32_t>(value); };
    return bits(a.sizeDip.width) == bits(b.sizeDip.width) && bits(a.sizeDip.height) == bits(b.sizeDip.height) &&
           a.baselineDip.has_value() == b.baselineDip.has_value() && (! a.baselineDip || bits(*a.baselineDip) == bits(*b.baselineDip)) &&
           a.overflow == b.overflow;
}

[[nodiscard]] std::string Describe(const DesiredSize& value)
{
    return std::format(
        "{}x{} baseline {} overflow {}", value.sizeDip.width, value.sizeDip.height, value.baselineDip ? *value.baselineDip : -1.0f, value.overflow);
}

// An uncached measurement: the twin's cache is dropped before and after, so it answers from MeasureOverride.
[[nodiscard]] HRESULT MeasureUncached(const Control& control, ControlHost& host, const LayoutConstraints& constraints, DesiredSize& result)
{
    ControlModelQueryAccess::DropMeasureCache(control);
    const HRESULT hr = control.Measure({host}, constraints, result);
    ControlModelQueryAccess::DropMeasureCache(control);
    return hr;
}

struct MeasureCase
{
    const char* name;
    std::function<std::unique_ptr<Control>()> make;
};

// The types that declare MeasureDependsOnMaximum() == false, each in the configurations that do.
[[nodiscard]] std::vector<MeasureCase> MaximumIndependentCases()
{
    std::vector<MeasureCase> cases;
    cases.push_back({"Label", [] { return std::make_unique<Label>(L"Quarterly operations review é"); }});
    cases.push_back({"Label typography override",
                     []
    {
        auto label = std::make_unique<Label>(L"Quarterly operations review");
        static_cast<void>(label->SetTypographyOverride(LabelTypography{22.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD, 1.5f}));
        return label;
    }});
    cases.push_back({"Label empty", [] { return std::make_unique<Label>(); }});
    cases.push_back({"Button", [] { return std::make_unique<Button>(L"Export shipments"); }});
    cases.push_back({"Button shortcut and icon",
                     []
    {
        auto button = std::make_unique<Button>(L"Save site");
        button->SetShortcutText(L"Ctrl+S");
        button->SetLeadingIcon(L"\xE74E");
        return button;
    }});
    cases.push_back({"Button icon only",
                     []
    {
        auto button = std::make_unique<Button>(L"\xE710");
        button->SetVariant(ButtonVariant::IconOnly);
        return button;
    }});
    cases.push_back({"Button multiline drop-down (does not wrap)",
                     []
    {
        auto button = std::make_unique<Button>(L"Open audit log");
        button->SetMultiline(true);
        button->SetVariant(ButtonVariant::DropDown);
        return button;
    }});
    cases.push_back({"Toggle text", [] { return std::make_unique<Toggle>(L"Sync"); }});
    cases.push_back({"Toggle state labels",
                     []
    {
        auto toggle = std::make_unique<Toggle>();
        toggle->SetStateLabels(L"Off", L"Enabled and synchronized");
        return toggle;
    }});
    cases.push_back({"Toggle bare", [] { return std::make_unique<Toggle>(); }});
    cases.push_back({"Checkbox", [] { return std::make_unique<Checkbox>(L"Audited this quarter"); }});
    cases.push_back({"RadioButton", [] { return std::make_unique<RadioButton>(L"Option with a longer label"); }});
    cases.push_back({"TextField", [] { return std::make_unique<TextField>(L"depot.north@example.com"); }});
    cases.push_back({"ComboBox", [] { return std::make_unique<ComboBox>(); }});
    return cases;
}

// Each opted-in type: a sweep of the maximum width across its natural width at 1/64 DIP, maxima of 0 and infinity, a
// maximum height at and just below its natural height and both flow directions, each probe equal to an uncached
// measurement and all but the first answered from the cache.
void TestMeasureCacheWidthSweepEqualsUncachedMeasure()
{
    ControlHost host;
    for (const MeasureCase& entry : MaximumIndependentCases())
        for (const FlowDirection flow : {FlowDirection::LeftToRight, FlowDirection::RightToLeft})
        {
            const auto cached    = entry.make();
            const auto reference = entry.make();
            cached->SetFlowDirection(flow);
            reference->SetFlowDirection(flow);
            DesiredSize natural;
            RequireSucceeded(MeasureUncached(*reference, host, {}, natural), "natural size");
            std::vector<LayoutConstraints> probes{LayoutConstraints{}, LayoutConstraints::AtMost(0.0f), LayoutConstraints::AtMost(0.0f, 0.0f)};
            const float start = std::floor((std::max)(0.0f, natural.sizeDip.width - 2.0f) * 64.0f) / 64.0f;
            for (float width = start; width <= natural.sizeDip.width + 2.0f; width += 1.0f / 64.0f)
                probes.push_back(LayoutConstraints::AtMost(width));
            for (const float height : {natural.sizeDip.height, natural.sizeDip.height - 1.0f / 64.0f, natural.sizeDip.height + 1.0f / 64.0f})
                probes.push_back(LayoutConstraints::AtMost(natural.sizeDip.width, height));
            probes.push_back(LayoutConstraints::AtMost(std::nextafter(natural.sizeDip.width, 0.0f)));
            probes.push_back(LayoutConstraints::AtMost(std::nextafter(natural.sizeDip.width, 1.0e6f)));
            probes.push_back(LayoutConstraints::AtMost((std::numeric_limits<float>::max)()));
            uint64_t executions = 0u;
            size_t overflowing  = 0u;
            for (const LayoutConstraints& constraints : probes)
            {
                DesiredSize expected;
                RequireSucceeded(MeasureUncached(*reference, host, constraints, expected), "uncached probe");
                DesiredSize actual;
                const Detail::WorkCounterScope scope;
                RequireSucceeded(cached->Measure({host}, constraints, actual), "cached probe");
                executions += scope.Delta().layout.measureOverrideExecutions;
                if (! SameMeasure(actual, expected))
                {
                    PrintLine(std::format("    {} {} at maximum {}x{}: cached {}, uncached {}\n",
                                          entry.name,
                                          flow == FlowDirection::RightToLeft ? "RTL" : "LTR",
                                          constraints.maximumWidthDip.value_or(-1.0f),
                                          constraints.maximumHeightDip.value_or(-1.0f),
                                          Describe(actual),
                                          Describe(expected)));
                    Require(false, "a cached maximum-independent measurement equals the uncached one at every probe");
                }
                overflowing += expected.overflow ? 1u : 0u;
            }
            Require(executions == 1u, "one MeasureOverride serves every maximum of a maximum-independent control");
            Require(overflowing > 0u && overflowing < probes.size(), "the sweep crosses the point where the measurement starts to overflow");
            // A different minimum is a different key: measured again, and still equal to the uncached measurement.
            const auto raised = LayoutConstraints{.minimumDip = D2D1::SizeF(natural.sizeDip.width + 3.0f, 0.0f), .maximumWidthDip = 400.0f};
            DesiredSize expected;
            DesiredSize actual;
            RequireSucceeded(MeasureUncached(*reference, host, raised, expected), "uncached raised minimum");
            const Detail::WorkCounterScope scope;
            RequireSucceeded(cached->Measure({host}, raised, actual), "cached raised minimum");
            Require(scope.Delta().layout.measureOverrideExecutions == 1u && SameMeasure(actual, expected), "a new minimum is measured once, as uncached");
        }
}

// Types whose measurement reads the maximum (wrapping text and the layout containers) never reuse a result across maxima:
// every distinct maximum is measured, a repeated one is answered from the cache, and both equal an uncached measurement.
void TestMeasureCacheMaximumDependentTypesKeyEveryMaximum()
{
    ControlHost host;
    std::vector<MeasureCase> cases;
    cases.push_back({"Label multiline",
                     []
    {
        auto label = std::make_unique<Label>(L"This review collects the quarter's operational figures and explains the variances.");
        label->SetMultiline(true);
        return label;
    }});
    cases.push_back({"Button multiline",
                     []
    {
        auto button = std::make_unique<Button>(L"Rebalance carrier contracts before the holiday peak");
        button->SetMultiline(true);
        return button;
    }});
    cases.push_back({"Checkbox multiline",
                     []
    {
        auto checkbox = std::make_unique<Checkbox>(L"Move the weekly audit to Tuesdays so it no longer collides");
        checkbox->SetMultiline(true);
        return checkbox;
    }});
    cases.push_back({"TextField multiline",
                     []
    {
        auto field = std::make_unique<TextField>(L"Figures are provisional until the finance team closes the quarter.");
        field->SetMultiline(true);
        return field;
    }});
    cases.push_back({"NumericStepper", [] { return std::make_unique<NumericStepper>(); }});
    cases.push_back({"FlexPanel",
                     []
    {
        auto panel = std::make_unique<FlexPanel>();
        static_cast<void>(panel->SetOrientation(StackOrientation::Horizontal));
        static_cast<void>(panel->SetWrap(true));
        static_cast<void>(panel->SetGap(8.0f));
        for (const wchar_t* text : {L"Save site", L"Revert changes", L"Export shipments", L"Print summary"})
            panel->AddChild<Button>(text);
        return panel;
    }});
    cases.push_back({"FormField",
                     []
    {
        auto field = std::make_unique<FormField>(L"site.name", L"Site name");
        field->AddEditor<TextField>(L"Northern depot");
        field->SetDescription(L"Regions group sites for the quarterly totals.");
        return field;
    }});
    cases.push_back({"FormPanel",
                     []
    {
        auto form = std::make_unique<FormPanel>();
        static_cast<void>(form->SetColumns(2u));
        for (const wchar_t* label : {L"Site name", L"Manager", L"Address"})
            form->AddField(std::wstring(L"f.") + label, label)->AddEditor<TextField>(L"Value");
        return form;
    }});
    for (const MeasureCase& entry : cases)
        for (const FlowDirection flow : {FlowDirection::LeftToRight, FlowDirection::RightToLeft})
        {
            const auto cached    = entry.make();
            const auto reference = entry.make();
            cached->SetFlowDirection(flow);
            reference->SetFlowDirection(flow);
            for (const float width : {120.0f, 240.0f, 241.0f / 1.0f, 240.0f + 1.0f / 64.0f, 480.0f, 120.0f})
            {
                const auto constraints = LayoutConstraints::AtMost(width);
                DesiredSize expected;
                RequireSucceeded(MeasureUncached(*reference, host, constraints, expected), "uncached probe");
                DesiredSize first;
                DesiredSize second;
                const Detail::WorkCounterScope scope;
                RequireSucceeded(cached->Measure({host}, constraints, first), "first probe");
                const auto afterFirst = scope.Delta().layout.measureCacheHits;
                RequireSucceeded(cached->Measure({host}, constraints, second), "repeated probe");
                Require(SameMeasure(first, expected) && SameMeasure(second, expected), "every probe equals the uncached measurement");
                Require(scope.Delta().layout.measureCacheHits > afterFirst, "a repeated key is answered from the cache");
            }
        }
}

// Each measured input changes through a setter, an inherited setting or the host: the next measurement must equal an
// uncached one (the change reached the key or the measure revision), and differ from before where the input matters.
void TestMeasureCacheEveryMeasuredInputInvalidates()
{
    ControlHost host;
    struct Mutation
    {
        const char* name;
        std::function<std::unique_ptr<Panel>(Control*&)> make;
        std::function<void(Panel&, Control&)> change;
    };
    const auto inPanel = [](auto&& make)
    {
        return [make](Control*& target)
        {
            auto panel = std::make_unique<Panel>();
            target     = make(*panel);
            return panel;
        };
    };
    std::vector<Mutation> mutations;
    mutations.push_back({"Label text",
                         inPanel([](Panel& p) { return p.AddChild<Label>(L"Short"); }),
                         [](Panel&, Control& c) { static_cast<Label&>(c).SetText(L"A considerably longer label"); }});
    mutations.push_back({"Label font role",
                         inPanel([](Panel& p) { return p.AddChild<Label>(L"Heading"); }),
                         [](Panel&, Control& c) { static_cast<Label&>(c).SetFontRole(FontRole::Title); }});
    mutations.push_back({"Label multiline",
                         inPanel([](Panel& p) { return p.AddChild<Label>(L"Wrapping words that do not fit"); }),
                         [](Panel&, Control& c) { static_cast<Label&>(c).SetMultiline(true); }});
    mutations.push_back({"Label typography",
                         inPanel([](Panel& p) { return p.AddChild<Label>(L"Typed"); }),
                         [](Panel&, Control& c)
    { static_cast<void>(static_cast<Label&>(c).SetTypographyOverride(LabelTypography{24.0f, DWRITE_FONT_WEIGHT_BOLD, 2.0f})); }});
    mutations.push_back(
        {"parent density", inPanel([](Panel& p) { return p.AddChild<Button>(L"Dense"); }), [](Panel& p, Control&) { p.SetDensity(Density::Compact); }});
    mutations.push_back({"parent flow",
                         inPanel([](Panel& p) { return p.AddChild<TextField>(L"Flow"); }),
                         [](Panel& p, Control&) { p.SetFlowDirection(FlowDirection::RightToLeft); }});
    mutations.push_back({"Button variant",
                         inPanel([](Panel& p) { return p.AddChild<Button>(L"Variant"); }),
                         [](Panel&, Control& c) { static_cast<Button&>(c).SetVariant(ButtonVariant::DropDown); }});
    mutations.push_back({"Button leading icon",
                         inPanel([](Panel& p) { return p.AddChild<Button>(L"Icon"); }),
                         [](Panel&, Control& c) { static_cast<Button&>(c).SetLeadingIcon(L"\xE74E"); }});
    mutations.push_back({"Button shortcut",
                         inPanel([](Panel& p) { return p.AddChild<Button>(L"Shortcut"); }),
                         [](Panel&, Control& c) { static_cast<Button&>(c).SetShortcutText(L"Ctrl+Shift+S"); }});
    mutations.push_back({"Button content size",
                         inPanel([](Panel& p) { return p.AddChild<Button>(L"Size"); }),
                         [](Panel&, Control& c) { static_cast<void>(static_cast<Button&>(c).SetContentFontSizeDip(20.0f)); }});
    mutations.push_back({"Button first disclosure state",
                         inPanel(
                             [](Panel& p)
    {
        auto* button = p.AddChild<Button>(L"Disclosure");
        static_cast<void>(button->SetContentFontSizeDip(20.0f));
        return button;
    }),
                         [](Panel&, Control& c) { static_cast<Button&>(c).SetDisclosureExpanded(true); }});
    mutations.push_back({"Toggle state labels",
                         inPanel([](Panel& p) { return p.AddChild<Toggle>(); }),
                         [](Panel&, Control& c) { static_cast<Toggle&>(c).SetStateLabels(L"Off", L"On and synchronized"); }});
    mutations.push_back({"Checkbox text",
                         inPanel([](Panel& p) { return p.AddChild<Checkbox>(L"A"); }),
                         [](Panel&, Control& c) { static_cast<Checkbox&>(c).SetText(L"A much longer option"); }});
    mutations.push_back({"TextField padding",
                         inPanel([](Panel& p) { return p.AddChild<TextField>(L"Pad"); }),
                         [](Panel&, Control& c) { static_cast<TextField&>(c).SetHorizontalTextPadding(30.0f, 30.0f); }});
    mutations.push_back({"TextField clear button",
                         inPanel([](Panel& p) { return p.AddChild<TextField>(L"Clear"); }),
                         [](Panel&, Control& c) { static_cast<TextField&>(c).SetClearButtonEnabled(true); }});
    mutations.push_back({"TextField font role",
                         inPanel([](Panel& p) { return p.AddChild<TextField>(L"Role"); }),
                         [](Panel&, Control& c) { static_cast<TextField&>(c).SetFontRole(FontRole::Title); }});
    mutations.push_back({"multiline TextField text",
                         inPanel(
                             [](Panel& p)
    {
        auto* field = p.AddChild<TextField>(L"One line");
        field->SetMultiline(true);
        return field;
    }),
                         [](Panel&, Control& c) { static_cast<TextField&>(c).SetText(L"One line\nTwo lines\nThree lines"); }});
    mutations.push_back({"masked multiline TextField reveal",
                         inPanel(
                             [](Panel& p)
    {
        auto* field = p.AddChild<TextField>(L"secret value that is long");
        field->SetMultiline(true);
        field->SetMasked(true);
        return field;
    }),
                         [](Panel&, Control& c) { static_cast<TextField&>(c).SetPasswordRevealState(PasswordRevealState::Visible); }});
    mutations.push_back({"masked multiline TextField mask policy",
                         inPanel(
                             [](Panel& p)
    {
        auto* field = p.AddChild<TextField>(L"secret value that is long");
        field->SetMultiline(true);
        field->SetMasked(true);
        field->SetPasswordMaskLengthPolicy(PasswordMaskLengthPolicy::Exact);
        return field;
    }),
                         [](Panel&, Control& c) { static_cast<TextField&>(c).SetPasswordMaskLengthPolicy(PasswordMaskLengthPolicy::Concealed); }});
    mutations.push_back({"NumericStepper unit",
                         inPanel([](Panel& p) { return p.AddChild<NumericStepper>(); }),
                         [](Panel&, Control& c) { static_cast<NumericStepper&>(c).SetUnit(L"pallets", 60.0f); }});
    mutations.push_back({"NumericStepper field font role",
                         inPanel([](Panel& p) { return p.AddChild<NumericStepper>(); }),
                         [](Panel&, Control& c) { static_cast<NumericStepper&>(c).Field().SetFontRole(FontRole::Title); }});
    mutations.push_back({"FlexPanel child text",
                         inPanel(
                             [](Panel& p)
    {
        auto* flex = p.AddChild<FlexPanel>();
        flex->AddChild<Label>(L"Child");
        return flex;
    }),
                         [](Panel&, Control& c) { static_cast<Label*>(static_cast<FlexPanel&>(c).GetLogicalChild(0u))->SetText(L"A longer child label"); }});
    mutations.push_back({"FlexPanel child visibility",
                         inPanel(
                             [](Panel& p)
    {
        auto* flex = p.AddChild<FlexPanel>();
        flex->AddChild<Label>(L"Shown");
        flex->AddChild<Label>(L"Hidden later");
        return flex;
    }),
                         [](Panel&, Control& c) { static_cast<FlexPanel&>(c).GetLogicalChild(1u)->SetVisible(false); }});
    mutations.push_back({"FlexPanel child options",
                         inPanel(
                             [](Panel& p)
    {
        auto* flex = p.AddChild<FlexPanel>();
        flex->AddChild<Label>(L"Child");
        return flex;
    }),
                         [](Panel&, Control& c)
    {
        auto& flex = static_cast<FlexPanel&>(c);
        static_cast<void>(flex.SetChildOptions(flex.GetLogicalChild(0u), FlexChildOptions{.constraints = {.minimumDip = D2D1::SizeF(200.0f, 40.0f)}}));
    }});
    mutations.push_back({"FlexPanel added child",
                         inPanel(
                             [](Panel& p)
    {
        auto* flex = p.AddChild<FlexPanel>();
        flex->AddChild<Label>(L"Child");
        return flex;
    }),
                         [](Panel&, Control& c) { static_cast<FlexPanel&>(c).AddChild<Button>(L"Added"); }});
    mutations.push_back({"FormField description",
                         inPanel(
                             [](Panel& p)
    {
        auto* field = p.AddChild<FormField>(L"id", L"Label");
        field->AddEditor<TextField>(L"Value");
        return field;
    }),
                         [](Panel&, Control& c) { static_cast<FormField&>(c).SetDescription(L"A description that wraps under the editor in its lane."); }});
    mutations.push_back({"FormField preferred size",
                         inPanel(
                             [](Panel& p)
    {
        auto* field = p.AddChild<FormField>(L"id", L"Label");
        field->AddEditor<TextField>(L"Value");
        return field;
    }),
                         [](Panel&, Control& c) { static_cast<void>(static_cast<FormField&>(c).SetEditorPreferredSize(D2D1::SizeF(180.0f, 64.0f))); }});
    mutations.push_back({"FormField editor text part",
                         inPanel(
                             [](Panel& p)
    {
        auto* field = p.AddChild<FormField>(L"id", L"Label");
        field->AddEditor<Checkbox>(L"Option");
        return field;
    }),
                         [](Panel&, Control& c) { static_cast<Checkbox*>(static_cast<FormField&>(c).GetEditor())->SetText(L"A much longer option text"); }});
    for (const Mutation& mutation : mutations)
        for (const auto& constraints : {LayoutConstraints{}, LayoutConstraints::AtMost(160.0f)})
        {
            Control* target  = nullptr;
            Control* twin    = nullptr;
            const auto panel = mutation.make(target);
            const auto other = mutation.make(twin);
            DesiredSize before;
            RequireSucceeded(target->Measure({host}, constraints, before), "measure before the change");
            RequireSucceeded(target->Measure({host}, constraints, before), "a warm cache before the change");
            mutation.change(*panel, *target);
            mutation.change(*other, *twin);
            DesiredSize after;
            DesiredSize expected;
            RequireSucceeded(target->Measure({host}, constraints, after), "measure after the change");
            RequireSucceeded(MeasureUncached(*twin, host, constraints, expected), "uncached after the change");
            if (! SameMeasure(after, expected))
            {
                PrintLine(std::format("    {}: cached {}, uncached {}\n", mutation.name, Describe(after), Describe(expected)));
                Require(false, "a change of a measured input reaches the measure cache");
            }
        }
}

// Found by the W6.2 fixture oracle on FX10: a Grid's OnBoundsChanged clamps its scroll through InvalidateGeometry, which a
// FlexPanel arranging it took for a foreign geometry change. The arrangement aborted after the Grid, the host kept that
// failure until something else changed, and every later sibling stayed unarranged. Geometry the arranged branch changes about
// itself is now accepted like its own bounds; a change outside the branch still aborts.
void TestFlexArrangesSiblingsAfterAChildThatInvalidatesItsGeometry()
{
    ControlHost host;
    auto root   = std::make_unique<FlexPanel>();
    auto* panel = root.get();
    RequireSucceeded(panel->SetOrientation(StackOrientation::Horizontal), "a row");
    auto* grid  = panel->AddChild<Grid>();
    auto* after = panel->AddChild<Label>(L"After the grid");
    RequireSucceeded(panel->SetChildOptions(grid, FlexChildOptions{.explicitSizeDip = D2D1::SizeF(120.0f, 80.0f)}), "an explicit grid extent");
    host.SetRoot(std::move(root));
    panel->SetBounds(D2D1::RectF(0.0f, 0.0f, 400.0f, 200.0f));
    RequireSucceeded(panel->ApplyLayout(host), "the row arranges past a child that invalidates its own geometry");
    const auto bounds = after->GetBounds();
    Require(grid->GetBounds().right == 120.0f && bounds.left >= 120.0f && bounds.right > bounds.left, "the sibling after the grid is arranged");
    // Two such children in one row: everything after each is still arranged.
    Label* const outside = after;
    auto* moving         = panel->AddChild<Grid>();
    RequireSucceeded(panel->SetChildOptions(moving, FlexChildOptions{.explicitSizeDip = D2D1::SizeF(60.0f, 40.0f)}), "a second grid");
    panel->SetBounds(D2D1::RectF(0.0f, 0.0f, 410.0f, 200.0f));
    RequireSucceeded(panel->ApplyLayout(host), "the wider row arranges every child");
    Require(outside->GetBounds().right > outside->GetBounds().left && moving->GetBounds().right > moving->GetBounds().left, "both later siblings are arranged");
}

uint64_t g_intendedVerifyMismatches = 0u;

// A consumer control that changes what it measures without InvalidateMeasure breaks the public contract. The cache then
// answers with its earlier size; Debug verification (on in the layout tests) re-runs the measurement on every hit and
// counts the disagreement. Release has no verification.
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027)
class RuleBreakingProbe final : public Control
{
public:
    float width = 40.0f;
    void Paint(ControlHost&) const override
    {
    }

protected:
    HRESULT MeasureOverride(const MeasureContext&, const LayoutConstraints&, DesiredSize& result) const override
    {
        result.sizeDip = D2D1::SizeF(width, 20.0f);
        return S_OK;
    }
};
#pragma warning(pop)

void TestMeasureCacheVerificationCatchesAControlThatSkipsInvalidateMeasure()
{
    ControlHost host;
    RuleBreakingProbe probe;
    DesiredSize size;
    RequireSucceeded(probe.Measure({host}, {}, size), "first measurement");
    probe.width          = 90.0f; // no InvalidateMeasure: the contract is broken
    const bool available = Detail::SetMeasureCacheVerificationForTest(true);
    const Detail::WorkCounterScope scope;
    RequireSucceeded(probe.Measure({host}, {}, size), "cached measurement");
    Require(size.sizeDip.width == 40.0f, "the cache answers the size measured before the unannounced change");
    g_intendedVerifyMismatches += scope.Delta().layout.measureCacheVerifyMismatches;
    Require(scope.Delta().layout.measureCacheVerifyMismatches == (available ? 1u : 0u),
            "Debug verification counts the disagreement on the hit; Release has none");
    probe.width = 40.0f;
    const Detail::WorkCounterScope agreeing;
    RequireSucceeded(probe.Measure({host}, {}, size), "cached measurement that agrees");
    Require(agreeing.Delta().layout.measureCacheVerifyMismatches == 0u, "a control that keeps the rule shows no disagreement");
}

// Every probe of a run, by control and complete key (revision, host, typography, DPI, flow, density, constraints): a
// probe whose key the control was already asked is repeated, any other unique. The measure cache gate (W6.2) is that no
// repeated probe runs MeasureOverride.
class MeasureProbeLedger final
{
public:
    MeasureProbeLedger() noexcept
    {
        _previous = Detail::SetMeasureProbeObserverForTest(&Observe, this, &_previousContext);
    }
    ~MeasureProbeLedger()
    {
        static_cast<void>(Detail::SetMeasureProbeObserverForTest(_previous, _previousContext, nullptr));
    }
    MeasureProbeLedger(const MeasureProbeLedger&)            = delete;
    MeasureProbeLedger& operator=(const MeasureProbeLedger&) = delete;
    MeasureProbeLedger(MeasureProbeLedger&&)                 = delete;
    MeasureProbeLedger& operator=(MeasureProbeLedger&&)      = delete;

    uint64_t unique             = 0u;
    uint64_t repeated           = 0u;
    uint64_t repeatedExecutions = 0u;
    uint64_t executions         = 0u;
    size_t controls             = 0u;
    std::string firstRepeat;

private:
    using Key = std::tuple<const ControlHost*, uint64_t, uint64_t, uint32_t, int, int, uint32_t, uint32_t, uint32_t, uint32_t>;
    static void Observe(const Detail::MeasureProbe& probe, void* context) noexcept
    {
        auto& ledger       = *static_cast<MeasureProbeLedger*>(context);
        const auto maximum = [](const std::optional<float>& value) noexcept { return value ? std::bit_cast<uint32_t>(*value) : 0xFFFFFFFFu; };
        const Key key{probe.host,
                      probe.revision,
                      probe.typography,
                      std::bit_cast<uint32_t>(probe.dpi),
                      static_cast<int>(probe.flow),
                      static_cast<int>(probe.density),
                      std::bit_cast<uint32_t>(probe.constraints.minimumDip.width),
                      std::bit_cast<uint32_t>(probe.constraints.minimumDip.height),
                      maximum(probe.constraints.maximumWidthDip),
                      maximum(probe.constraints.maximumHeightDip)};
        auto& keys          = ledger._seen[probe.control];
        const bool repeated = std::ranges::find(keys, key) != keys.end();
        if (! repeated)
            keys.push_back(key);
        ledger.controls = ledger._seen.size();
        (repeated ? ledger.repeated : ledger.unique) += 1u;
        ledger.executions += probe.executed ? 1u : 0u;
        ledger.repeatedExecutions += repeated && probe.executed ? 1u : 0u;
        if (repeated && probe.executed && ledger.firstRepeat.empty())
            ledger.firstRepeat = std::format("{} at {}x{} min {}x{}, {} keys seen for it",
                                             typeid(*probe.control).name(),
                                             probe.constraints.maximumWidthDip.value_or(-1.0f),
                                             probe.constraints.maximumHeightDip.value_or(-1.0f),
                                             probe.constraints.minimumDip.width,
                                             probe.constraints.minimumDip.height,
                                             keys.size());
    }
    std::map<const Control*, std::vector<Key>> _seen;
    Detail::MeasureProbeObserver _previous = nullptr;
    void* _previousContext                 = nullptr;
};

[[nodiscard]] uint64_t PhaseTotal(const PerformanceFixtures::RunRecord& run, std::string_view phase, std::string_view counter)
{
    return PerformanceFixtures::Summarize(run.Phase(phase), counter).total;
}

// Gate of W6.2 on FX10 (live resize of a library-panel layout, window host, suite variant): no MeasureOverride runs for
// a key its control was already asked, so every repeated probe is a cache hit; unchanged frames measure nothing.
void TestFx10MeasureCacheRunsNoMeasureForAnUnchangedKey()
{
    MeasureProbeLedger ledger;
    const auto run = ::RunWindowFixture(PerformanceFixtures::Fx10::kDefinition, PerformanceFixtures::Fx10::kVariants[0]);
    PrintLine(std::format("    [W6.2] FX10 default (window): {} measured controls, {} unique and {} repeated probes, {} executions; sweep {} hits {} "
                          "misses {} evictions\n",
                          ledger.controls,
                          ledger.unique,
                          ledger.repeated,
                          ledger.executions,
                          PhaseTotal(run, "sweep", "layout.measureCacheHits"),
                          PhaseTotal(run, "sweep", "layout.measureCacheMisses"),
                          PhaseTotal(run, "sweep", "layout.measureCacheEvictions")));
    Require(ledger.unique > 0u && ledger.repeated > 0u, "the live resize measures controls and asks some of them again");
    Require(ledger.repeatedExecutions == 0u, "no MeasureOverride runs for a key the control was already asked (FX10)");
    // A key a control has not been asked can still be a hit: a maximum-independent control reuses its size across maxima.
    Require(ledger.executions <= ledger.unique, "only keys never asked before are measured");
    Require(PhaseTotal(run, "rest", "layout.measureOverrideExecutions") == 0u, "unchanged frames at the final size measure nothing");
    Require(PhaseTotal(run, "sweep", "layout.measureCacheHits") > PhaseTotal(run, "sweep", "layout.measureCacheMisses"),
            "most probes of the resize are answered from the cache");
}

// Gate of W6.2 on FX12. The dense screen and the 10,000-control form are laid out absolutely, so nothing measures. The
// form-layout variants arrange the same rows with the library's FlexPanels: no MeasureOverride runs for a key its control
// was already asked, unchanged frames measure and arrange nothing, and the per-step baselines of measure executions,
// arranged children and paints are printed for W6.3 (invalidation scopes) and W4.8 (culling). The 10,000-control variants
// run in Release only: a Debug window run of them exceeds the suite's 300 s test timeout; their receipts cover them.
void TestFx12MeasureCacheRunsNoMeasureForAnUnchangedKey()
{
#if defined(_DEBUG)
    constexpr std::array kVariants{"default", "form-layout"};
    PrintLine("    [W6.2] FX12 form-10k and form-layout-10k: not run in a Debug build (over the test timeout); see their receipts\n");
#else
    constexpr std::array kVariants{"default", "form-10k", "form-layout", "form-layout-10k"};
#endif
    for (const char* name : kVariants)
    {
        const auto* variant = PerformanceFixtures::Fx12::kDefinition.FindVariant(name);
        Require(variant != nullptr, "the FX12 variant exists");
        MeasureProbeLedger ledger;
        const auto started = std::chrono::steady_clock::now();
        const auto run     = ::RunWindowFixture(PerformanceFixtures::Fx12::kDefinition, *variant);
        PrintLine(std::format("    [W6.2] FX12 {} (window): {} measured controls, {} unique and {} repeated probes, {} executions, {} ms\n",
                              name,
                              ledger.controls,
                              ledger.unique,
                              ledger.repeated,
                              ledger.executions,
                              std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - started).count()));
        for (const auto& phase : PerformanceFixtures::Fx12::kPhases)
        {
            const auto measured = PerformanceFixtures::Summarize(run.Phase(phase.name), "layout.measureOverrideExecutions");
            const auto arranged = PerformanceFixtures::Summarize(run.Phase(phase.name), "layout.arrangedChildren");
            const auto painted  = PerformanceFixtures::Summarize(run.Phase(phase.name), "frame.paintExecutions");
            PrintLine(std::format("      {:<6} per step: measure executions {}-{}, arranged children {}-{}, paints {}-{}\n",
                                  phase.name,
                                  measured.minimum,
                                  measured.maximum,
                                  arranged.minimum,
                                  arranged.maximum,
                                  painted.minimum,
                                  painted.maximum));
        }
        if (ledger.repeatedExecutions != 0u)
            PrintLine(std::format("    first repeated execution: {}\n", ledger.firstRepeat));
        Require(ledger.repeatedExecutions == 0u, "no MeasureOverride runs for an unchanged key (FX12)");
        Require(PhaseTotal(run, "full", "layout.measureOverrideExecutions") == 0u && PhaseTotal(run, "full", "layout.arrangedChildren") == 0u,
                "an unchanged frame measures and arranges nothing");
        if (std::string_view(name).starts_with("form-layout"))
            Require(ledger.executions > 0u && PhaseTotal(run, "width", "layout.arrangedChildren") > 0u, "the library form is measured and arranged");
    }
}

// The local input port is never copied. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027)
// FX12 form-layout's cost to build and lay out, and its memory per control with and without measure caches (embedded host,
// WARP): the build, the first preparation (every measurement and arrangement, and the first paint), and the bytes each
// measured control's cache adds.
void TestFx12FormLayoutBuildAndLayoutCost()
{
#if defined(_DEBUG)
    constexpr std::array kVariants{"form-layout"};
#else
    constexpr std::array kVariants{"form-layout", "form-layout-10k"};
#endif
    for (const char* name : kVariants)
    {
        const auto* variant = PerformanceFixtures::Fx12::kDefinition.FindVariant(name);
        GraphicsFixture graphics;
        RequireSucceeded(graphics.Create(), "FX12 form-layout WARP fixture");
        std::shared_ptr<GraphicsDevice> device;
        RequireSucceeded(GraphicsDevice::Create(graphics.device.get(), device), "FX12 form-layout graphics pool");
        EmbeddedHost view;
        RequireSucceeded(view.Attach(device, StoppedTestClock()), "FX12 form-layout embedded attach");
        class NoInput final : public PerformanceFixtures::HostPort
        {
        public:
            bool Pointer(const PointerEvent&) override
            {
                return false;
            }
            bool Key(UINT, bool, UINT) override
            {
                return false;
            }
            bool Character(wchar_t, UINT) override
            {
                return false;
            }
            void AdvanceTime(uint64_t) override
            {
            }
            void Resize(UINT, UINT, float) override
            {
            }
            [[nodiscard]] uint64_t NowMs() const noexcept override
            {
                return PerformanceFixtures::kClockOriginMs;
            }
        } port;
        auto scenario = PerformanceFixtures::Fx12::kDefinition.create();
        PerformanceFixtures::Context context{PerformanceFixtures::Host::Embedded, *variant, view.Controls(), port};
        const auto started = std::chrono::steady_clock::now();
        RequireSucceeded(scenario->Build(context), "FX12 form-layout builds");
        const auto built = std::chrono::steady_clock::now();
        const Detail::WorkCounterScope scope;
        RequireSucceeded(view.Prepare(variant->width, variant->height, variant->dpi), "FX12 form-layout first preparation");
        const auto prepared                            = std::chrono::steady_clock::now();
        size_t controls                                = 0u;
        size_t cached                                  = 0u;
        size_t bytes                                   = 0u;
        const std::function<void(const Control&)> walk = [&](const Control& control)
        {
            ++controls;
            if (const size_t entries = ControlModelQueryAccess::MeasureCacheEntries(control); entries != 0u)
                ++cached;
            bytes += ControlModelQueryAccess::MeasureCacheBytes(control);
            for (size_t index = 0u; index < control.GetLogicalChildCount(); ++index)
                if (const Control* child = control.GetLogicalChild(index))
                    walk(*child);
        };
        walk(*view.Controls().GetRoot());
        const auto delta = scope.Delta();
        PrintLine(std::format("    [W6.2] FX12 {} (embedded): {} controls; build {} ms; first preparation {} ms ({} measure executions, {} arranged "
                              "children, {} paints); {} controls hold a measure cache: {} bytes, {:.1f} per control in the scene\n",
                              name,
                              controls,
                              std::chrono::duration_cast<std::chrono::milliseconds>(built - started).count(),
                              std::chrono::duration_cast<std::chrono::milliseconds>(prepared - built).count(),
                              delta.layout.measureOverrideExecutions,
                              delta.layout.arrangedChildren,
                              delta.frame.paintExecutions,
                              cached,
                              bytes,
                              static_cast<double>(bytes) / static_cast<double>(controls)));
        Require(cached > 0u && delta.layout.measureOverrideExecutions > 0u, "the library form measures its controls in the first preparation");
        view.Controls().SetRoot(nullptr);
    }
}

void TestMeasureCacheBoundedRetentionAcrossDistinctConstraints()
{
    ControlHost host;
    auto root   = std::make_unique<Panel>();
    auto* label = root->AddChild<Label>(L"A wrapped label measured at many distinct widths to exercise measure cache eviction");
    label->SetMultiline(true);
    auto* button = root->AddChild<Button>(L"Action");
    host.SetRoot(std::move(root));

    for (unsigned step = 0u; step < 64u; ++step)
    {
        const float width  = 60.0f + static_cast<float>(step) * 7.5f;
        const float height = 40.0f + static_cast<float>(step % 7u) * 11.0f;
        LayoutConstraints constraints;
        constraints.maximumWidthDip  = width;
        constraints.maximumHeightDip = height;
        DesiredSize measured{};
        RequireSucceeded(label->Measure({host}, constraints, measured), "wrapped label measurement at distinct constraints");
        RequireSucceeded(button->Measure({host}, constraints, measured), "button measurement at distinct constraints");
    }

    const size_t labelEntries  = ControlModelQueryAccess::MeasureCacheEntries(*label);
    const size_t buttonEntries = ControlModelQueryAccess::MeasureCacheEntries(*button);
    Require(labelEntries > 0u && labelEntries <= 4u && ControlModelQueryAccess::MeasureCacheBytes(*label) <= 160u,
            "DX-05 maximum-dependent MeasureCache retains at most 4 slots (160 B)");
    Require(buttonEntries > 0u && buttonEntries <= 4u && ControlModelQueryAccess::MeasureCacheBytes(*button) <= 160u,
            "DX-05 MeasureCache retention stays bounded across distinct width/height probes");
}
} // namespace

void RunIntrinsicLayoutTests()
{
    // Debug verification of every measure-cache hit is on for the layout tests: a library control whose measured input
    // changes without InvalidateMeasure fails the count at the end.
    const bool verified = Detail::SetMeasureCacheVerificationForTest(true);
    const auto restore  = wil::scope_exit([] { static_cast<void>(Detail::SetMeasureCacheVerificationForTest(false)); });
    const Detail::WorkCounterScope verification;
    DXUI_RUN_TEST(TestIntrinsicMeasurementContainsFailuresAndPreservesOutputs);
    DXUI_RUN_TEST(TestIntrinsicLeavesShapeUnicodeAndKeepEditorsStable);
    DXUI_RUN_TEST(TestLabelTypographyCharacterSpacingUsesRequestedTotal);
    DXUI_RUN_TEST(TestLabelZeroSpacingOverrideMatchesDefaultLayout);
    DXUI_RUN_TEST(TestButtonContentFontSizeDefaultsValidationAndNormalization);
    DXUI_RUN_TEST(TestButtonContentFontSizeShapesIntrinsicVariants);
    DXUI_RUN_TEST(TestButtonContentFontSizeNativeGlyphPaintCacheAndGeneration);
    DXUI_RUN_TEST(TestButtonPreparedIconTextLayoutMatchesDrawTextW);
    DXUI_RUN_TEST(TestButtonPreparedIconTextLayoutHidePreservesWarmSibling);
    DXUI_RUN_TEST(TestHyperlinkInkReadsInHighContrast);
    DXUI_RUN_TEST(TestProgressBarFillShowsInHighContrast);
    DXUI_RUN_TEST(TestProgressBarFillFallsBackToTextWhenTheAccentDoesNotRead);
    DXUI_RUN_TEST(TestProgressBarFillOutsideHighContrastIsTheSelectionFill);
    DXUI_RUN_TEST(TestHyperlinkInkFallsBackToTextWhenTheAccentDoesNotRead);
    DXUI_RUN_TEST(TestHyperlinkInkOutsideHighContrastIsTheSelectionFill);
    DXUI_RUN_TEST(TestHighContrastFocusStrokeReadsOnTheWindow);
    DXUI_RUN_TEST(TestHighContrastMarksKeepASelectionColourThatReads);
    DXUI_RUN_TEST(TestHighContrastFocusStrokeLeavesDerivedColoursAlone);
    DXUI_RUN_TEST(TestHighContrastRowMarksReadOnTheWindow);
    DXUI_RUN_TEST(TestHighContrastRowMarksKeepWhatReadsAndWhatIsOutsideHighContrast);
    DXUI_RUN_TEST(TestEmbeddedVisualSurfaceReleaseCanDetachHost);
    DXUI_RUN_TEST(TestEmbeddedVisualCancellationCanReenterDetach);
    DXUI_RUN_TEST(TestEmbeddedVisualPreparationCanDetachHost);
    DXUI_RUN_TEST(TestEmbeddedVisualPreparationRejectsReplacedDeviceAndRecovers);
    DXUI_RUN_TEST(TestEmbeddedHideShowDuringVisualPreparationDefersOneWake);
    DXUI_RUN_TEST(TestHiddenVisualPreparationDoesNotWakeUntilShown);
    DXUI_RUN_TEST(TestButtonContentFontSizeSurvivesEmbeddedMeasureAndRetirementCallbacks);
    DXUI_RUN_TEST(TestLabelAndSeparatorTypographySurviveEmbeddedMeasureAndRetirementCallbacks);
    DXUI_RUN_TEST(TestFlexFlowWrapGrowthRtlAndOverflow);
    DXUI_RUN_TEST(TestFlexCacheInvalidationAndCompositeBounds);
    DXUI_RUN_TEST(TestFlexMeasureCallbacksCannotPublishStaleOwnershipOrGeometry);
    DXUI_RUN_TEST(TestFlexBoundsCallbacksCannotPublishRetiredOrSupersededPasses);
    DXUI_RUN_TEST(TestFlexNestedMeasureCannotReplaceArrangementSnapshots);
    DXUI_RUN_TEST(TestFlexClearChildrenPreservesCallbackAuthoredReplacementOptions);
    DXUI_RUN_TEST(TestFlexRepresentedEndpointsPreserveMinimaAndOrder);
    DXUI_RUN_TEST(TestFlexBudgetsAndUnsupportedChildrenFailBeforeGeometryCommit);
    DXUI_RUN_TEST(TestIntrinsicPreparationIsSharedByNativeAndEmbeddedHosts);
    DXUI_RUN_TEST(TestIntrinsicReflowPreservesTextDraftAndCancelsMovedPress);
    DXUI_RUN_TEST(TestFlexFixedExtentsArrangeAtInexactOrigins);
    DXUI_RUN_TEST(TestRadioButtonMeasuresTheChromeItPaints);
    DXUI_RUN_TEST(TestIntrinsicLayoutAllocationRetryIsBounded);
    DXUI_RUN_TEST(TestIntrinsicLayoutFailureKeepsPaintingThePreviousGeometry);
    DXUI_RUN_TEST(TestIntrinsicLayoutReachesOwnersUnderAShownContainer);
    DXUI_RUN_TEST(TestWrappedTextIgnoresTheSpaceThatEndsEachLine);
    DXUI_RUN_TEST(TestFlexCompactChildrenKeepsEachChildsOptions);
    DXUI_RUN_TEST(TestTextFieldFontRolePreservesEmbeddedCompositionAndUpdatesGeometry);
    DXUI_RUN_TEST(TestTextFieldFontRoleReturnsAfterEmbeddedPreparationOwnerRetires);
    DXUI_RUN_TEST(TestFlexArrangesSiblingsAfterAChildThatInvalidatesItsGeometry);
    DXUI_RUN_TEST(TestMeasureCacheWidthSweepEqualsUncachedMeasure);
    DXUI_RUN_TEST(TestMeasureCacheMaximumDependentTypesKeyEveryMaximum);
    DXUI_RUN_TEST(TestMeasureCacheEveryMeasuredInputInvalidates);
    DXUI_RUN_TEST(TestMeasureCacheVerificationCatchesAControlThatSkipsInvalidateMeasure);
    DXUI_RUN_TEST(TestFx10MeasureCacheRunsNoMeasureForAnUnchangedKey);
    DXUI_RUN_TEST(TestFx12MeasureCacheRunsNoMeasureForAnUnchangedKey);
    DXUI_RUN_TEST(TestFx12FormLayoutBuildAndLayoutCost);
    DXUI_RUN_TEST(TestMeasureCacheBoundedRetentionAcrossDistinctConstraints);
    // The verification test breaks the rule on purpose once; nothing else may.
    const auto mismatches = verification.Delta().layout.measureCacheVerifyMismatches;
    PrintLine(std::format("    [W6.2] measure-cache verification {}: {} mismatches\n", verified ? "on" : "unavailable in this build", mismatches));
    Require(mismatches == g_intendedVerifyMismatches, "no library control changes a measured input without InvalidateMeasure in the layout tests");
}
#pragma warning(pop)
