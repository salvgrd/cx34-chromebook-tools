// SPDX-License-Identifier: BSD-3-Clause
//
// CrOS Board Info host commands. Request layouts follow ec_params_get_cbi and
// ec_params_set_cbi in include/ec_commands.h; all fields are little-endian.
#pragma once

#include "ec_protocol.hpp"
#include "ec_transport.hpp"

#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <vector>

namespace cbi {

enum class CbiTag : std::uint32_t {
    BoardVersion = 0,
    OemId = 1,
    SkuId = 2,
    DramPartNum = 3,
    OemName = 4,
    ModelId = 5,
    FwConfig = 6,
    PcbSupplier = 7,
    Ssfc = 8,
    ReworkId = 9,
    FactoryCalibrationData = 10,
    CommonControl = 11,
    BatteryConfig = 12,
};

[[nodiscard]] constexpr std::optional<CbiTag> to_cbi_tag(std::uint32_t value) noexcept
{
    if (value > static_cast<std::uint32_t>(CbiTag::BatteryConfig)) {
        return std::nullopt;
    }
    return static_cast<CbiTag>(value);
}

inline constexpr std::uint32_t kEcCmdGetCrosBoardInfo = 0x011F;
inline constexpr std::uint32_t kEcCmdSetCrosBoardInfo = 0x0120;

// Response buffer offered to the EC for a get; the C tool used the same.
inline constexpr std::size_t kCbiGetResponseCapacity = 256;

// Returns the tag's raw bytes as stored by the EC.
[[nodiscard]] std::expected<std::vector<std::uint8_t>, EcError> cbi_get(EcTransport& ec,
                                                                       CbiTag tag);

// Writes `data` as the tag's raw bytes. The EC rejects sizes it cannot store.
[[nodiscard]] std::expected<void, EcError> cbi_set(EcTransport& ec, CbiTag tag,
                                                   std::span<const std::uint8_t> data);

} // namespace cbi
