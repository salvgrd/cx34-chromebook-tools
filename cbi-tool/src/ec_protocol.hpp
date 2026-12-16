// SPDX-License-Identifier: BSD-3-Clause
//
// The /dev/cros_ec character device ABI and EC host command result codes.
// Struct layouts and ioctl numbers must match the kernel driver exactly;
// result codes come from include/ec_commands.h in chromiumos/platform/ec.
#pragma once

#include <sys/ioctl.h>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace cbi {

enum class EcResult : std::uint32_t {
    Success = 0,
    InvalidCommand = 1,
    Error = 2,
    InvalidParam = 3,
    AccessDenied = 4,
    InvalidResponse = 5,
    InvalidVersion = 6,
    InvalidChecksum = 7,
    InProgress = 8,
    Unavailable = 9,
    Timeout = 10,
    Overflow = 11,
    InvalidHeader = 12,
    RequestTruncated = 13,
    ResponseTooBig = 14,
    BusError = 15,
    Busy = 16,
    InvalidHeaderVersion = 17,
    InvalidHeaderCrc = 18,
    InvalidDataCrc = 19,
    DupUnavailable = 20,
};

// The driver leaves this in the result field when it fails before reaching the EC.
inline constexpr auto kEcResultUnset = static_cast<EcResult>(0xff);

[[nodiscard]] std::string_view ec_result_name(EcResult result) noexcept;

enum class Protocol { V1, V2 };

[[nodiscard]] constexpr int protocol_number(Protocol p) noexcept
{
    return p == Protocol::V1 ? 1 : 2;
}

struct EcError {
    Protocol protocol;
    int sys_errno;     // non-zero when the ioctl itself failed
    EcResult result;

    [[nodiscard]] bool ioctl_failed() const noexcept { return sys_errno != 0; }

    // The negative status the C cbi-tool printed: -1 for a failed ioctl,
    // -1000 - result for an EC-reported error.
    [[nodiscard]] int legacy_code() const noexcept;
};

// Number of response bytes written, or why the command failed.
using EcResponse = std::expected<std::size_t, EcError>;

// ioctl(2) return value, or errno on failure.
using IoctlResult = std::expected<int, int>;

// Legacy interface (kernels before 4.4): the payloads are passed by pointer.
struct CommandV1 {
    std::uint32_t version;
    std::uint32_t command;
    std::uint8_t* outdata;
    std::uint32_t outsize;
    std::uint8_t* indata;
    std::uint32_t insize;
    std::uint32_t result;
};

// Upstream interface: the payload follows this header in the same buffer.
// The ioctl size field encodes the header alone, as the kernel's flexible
// array member contributes nothing to sizeof.
struct CommandV2Header {
    std::uint32_t version;
    std::uint32_t command;
    std::uint32_t outsize;
    std::uint32_t insize;
    std::uint32_t result;
};

inline const unsigned long kIoctlXcmdV1 = _IOW(':', 0, CommandV1);
inline const unsigned long kIoctlXcmdV2 = _IOWR(0xEC, 0, CommandV2Header);

inline constexpr std::uint32_t kEcCmdHello = 0x0001;

[[nodiscard]] CommandV1 encode_v1(std::uint32_t command, std::uint32_t version,
                                  std::span<const std::uint8_t> out,
                                  std::span<std::uint8_t> in);
[[nodiscard]] EcResponse decode_v1(const CommandV1& cmd, IoctlResult ioctl_result);

// Header followed by room for max(out.size(), insize) payload bytes.
[[nodiscard]] std::vector<std::uint8_t> encode_v2(std::uint32_t command, std::uint32_t version,
                                                  std::span<const std::uint8_t> out,
                                                  std::size_t insize);
[[nodiscard]] EcResponse decode_v2(std::span<const std::uint8_t> buffer,
                                   IoctlResult ioctl_result, std::span<std::uint8_t> in);

// A v1 probe that fails with ENOTTY means the driver only speaks v2.
[[nodiscard]] Protocol select_protocol(IoctlResult v1_probe) noexcept;

inline constexpr std::string_view kCrosEcDriverVersion = "1.0.0";

// `contents` is what read(2) returned from the device node.
[[nodiscard]] std::expected<void, std::string> check_driver_version(std::string_view contents);

} // namespace cbi
