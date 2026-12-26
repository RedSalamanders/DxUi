#pragma once
#include <array>
#include <cmath>
#include <cstddef>
#include <initializer_list>
#include <limits>
#include <memory>
#include <string>
#include <vector>

namespace DxUi::RichText
{
// Physical page geometry in 96-DPI units. A source range before wideUntil
// uses the entire printable width. Subsequent content reads down each column.
struct PaperLayout
{
    float widthDip{}, heightDip{};
    float leftDip{}, topDip{}, rightDip{}, bottomDip{};
    float columnGapDip{}, pageGapDip{};
    unsigned columns = 1u;
    std::size_t wideUntil{};
    std::size_t abstractFrom    = (std::numeric_limits<std::size_t>::max)();
    std::size_t referencesFrom  = (std::numeric_limits<std::size_t>::max)();
    std::size_t referencesUntil = (std::numeric_limits<std::size_t>::max)();
    float viewScale             = 1.f;
    bool justifyText{};
    bool pageNumbers{};
    bool titleUnderline{};
    bool operator==(const PaperLayout&) const noexcept = default;

    [[nodiscard]] float WidthFor(bool wide) const noexcept
    {
        const auto width = widthDip - leftDip - rightDip;
        return wide || columns == 1u ? width : (width - columnGapDip) * .5f;
    }

    [[nodiscard]] bool IsValid() const noexcept
    {
        const auto extent = [](float value) { return std::isfinite(value) && value >= 0.f && value <= 16384.f; };
        return (columns == 1u || columns == 2u) && extent(widthDip) && extent(heightDip) && extent(leftDip) && extent(topDip) && extent(rightDip) &&
               extent(bottomDip) && extent(columnGapDip) && extent(pageGapDip) && WidthFor(false) >= 1.f && heightDip - topDip - bottomDip >= 1.f &&
               std::isfinite(viewScale) && viewScale >= .125f && viewScale <= 4.f;
    }
};

struct PreparedPaperPages
{
    std::size_t count{};
    float widthDip{}, heightDip{}, strideDip{};
};

enum class PaperCitationStyle
{
    None,
    Apa,
    Ieee,
    Vancouver
};

struct PaperReference
{
    std::wstring key                                      = std::wstring(0u, L' ');
    std::wstring author                                   = std::wstring(0u, L' ');
    std::wstring year                                     = std::wstring(0u, L' ');
    std::wstring entry                                    = std::wstring(0u, L' ');
    bool operator==(const PaperReference&) const noexcept = default;
};

struct PaperHeading
{
    std::wstring title               = std::wstring(0u, L' ');
    std::wstring authors             = std::wstring(0u, L' ');
    std::wstring titleFontFamily     = std::wstring(0u, L' ');
    std::wstring authorDetails       = std::wstring(0u, L' ');
    std::wstring runningTitle        = std::wstring(0u, L' ');
    std::wstring runningFontFamily   = std::wstring(0u, L' ');
    PaperCitationStyle citationStyle = PaperCitationStyle::None;
    // In ascending order of exact key; of records with equal keys, the first is used. RichTextEditor::TrySetAppearance
    // refuses another order, a string that is not valid UTF-16 or holds a NUL, and an unknown citationStyle with
    // SourceResult::InvalidSource. A direct user of SemanticBuilder::SetPaperHeading must supply a valid table: a
    // malformed string that the text cites is a contract failure there.
    std::shared_ptr<const std::vector<PaperReference>> references;
    bool appendReferences{};
    bool operator==(const PaperHeading&) const noexcept = default;
};

// Semantic presentation only. Source text, Markdown parsing and edit history are
// independent of this opt-in document style; Default retains the legacy layout.
enum class MarkdownPresentationStyle
{
    Default,
    Subtle
};

// Opt-in semantic margins. Real blank-source caret lines still fill these minimum gaps.
struct SemanticSpacing final
{
    std::array<float, 6> headingBeforeDip{};
    std::array<float, 6> headingAfterDip{8.f, 8.f, 8.f, 8.f, 8.f, 8.f};
    float containerIndentDip = 16.f;
    [[nodiscard]] bool IsValid() const noexcept
    {
        if (! std::isfinite(containerIndentDip) || containerIndentDip < 0.f || containerIndentDip > 64.f)
            return false;
        for (const auto& values : {headingBeforeDip, headingAfterDip})
            for (const float value : values)
                if (! std::isfinite(value) || value < 0.f || value > 256.f)
                    return false;
        return true;
    }
    bool operator==(const SemanticSpacing&) const noexcept = default;
};
} // namespace DxUi::RichText
