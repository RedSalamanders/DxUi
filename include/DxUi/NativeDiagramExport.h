#pragma once
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#define DXUI_HAS_DIAGRAM_EXPORT_BACKGROUND 1
#include <d2d1_1.h>
#include <string>

#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027 4820 28182)
#include <wil/com.h>
#pragma warning(pop)

namespace DxUi::RichText
{
struct DiagramColors
{
    D2D1_COLOR_F text{}, stroke{}, fill{};
};

// Owner-thread drawing of one acknowledged native diagram at intrinsic DIP size.
// The command list retains resources from the recording device. The owner
// retires views on document or device changes. It contains diagram ink only.
struct DiagramDrawing
{
    wil::com_ptr_nothrow<ID2D1CommandList> content;
    D2D1_SIZE_F size{};
};

// Call outside paint. Success replaces bytes with one complete output.
// SVG uses vector outlines, including shaped glyphs, and has no external assets.
// PNG uses bounded off-screen rendering with transparent premultiplied input.
// A background with nonzero alpha is painted behind the whole diagram, so the
// output stays readable on any page. The default leaves it transparent.
[[nodiscard]] HRESULT EncodeDiagramSvg(const DiagramDrawing& diagram, std::string& bytes, const D2D1_COLOR_F& background = {});
[[nodiscard]] HRESULT EncodeDiagramPng(ID2D1DeviceContext* owner, const DiagramDrawing& diagram, std::string& bytes, const D2D1_COLOR_F& background = {});
} // namespace DxUi::RichText
