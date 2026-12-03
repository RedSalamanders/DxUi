#pragma once

#include <dxgi1_2.h>
#include <format>
#include <string>

namespace DxUi::TestSupport
{
[[nodiscard]] constexpr bool IsSoftwareAdapter(const DXGI_ADAPTER_DESC1& description) noexcept
{
    // The Microsoft Basic Render Driver can report an unset software flag.
    return (description.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) != 0u || description.VendorId == 0x1414u;
}

// Match the spelling used by Windows GPU Engine performance counter instances.
[[nodiscard]] inline std::string AdapterLuidText(const LUID& luid)
{
    return std::format("0x{:08x}_0x{:08x}", static_cast<unsigned long>(luid.HighPart), luid.LowPart);
}
} // namespace DxUi::TestSupport
