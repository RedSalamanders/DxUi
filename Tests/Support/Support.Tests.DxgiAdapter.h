#pragma once

#include <dxgi1_2.h>

namespace DxUi::TestSupport
{
[[nodiscard]] constexpr bool IsSoftwareAdapter(const DXGI_ADAPTER_DESC1& description) noexcept
{
    // The Microsoft Basic Render Driver can report an unset software flag.
    return (description.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) != 0u || description.VendorId == 0x1414u;
}
} // namespace DxUi::TestSupport
