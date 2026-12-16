// SPDX-License-Identifier: BSD-3-Clause
#include "ec_protocol.hpp"

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstring>
#include <format>

namespace cbi {

namespace {

constexpr std::array<std::string_view, 21> kResultNames = {
    "SUCCESS",          "INVALID_COMMAND",   "ERROR",
    "INVALID_PARAM",    "ACCESS_DENIED",     "INVALID_RESPONSE",
    "INVALID_VERSION",  "INVALID_CHECKSUM",  "IN_PROGRESS",
    "UNAVAILABLE",      "TIMEOUT",           "OVERFLOW",
    "INVALID_HEADER",   "REQUEST_TRUNCATED", "RESPONSE_TOO_BIG",
    "BUS_ERROR",        "BUSY",              "INVALID_HEADER_VERSION",
    "INVALID_HEADER_CRC", "INVALID_DATA_CRC", "DUP_UNAVAILABLE",
};

std::size_t response_size(int ioctl_ret, std::size_t capacity) noexcept
{
    return std::min(static_cast<std::size_t>(std::max(ioctl_ret, 0)), capacity);
}

} // namespace

std::string_view ec_result_name(EcResult result) noexcept
{
    const auto index = static_cast<std::size_t>(result);
    return index < kResultNames.size() ? kResultNames[index] : "<unknown>";
}

int EcError::legacy_code() const noexcept
{
    return ioctl_failed() ? -1 : -1000 - static_cast<int>(result);
}

CommandV1 encode_v1(std::uint32_t command, std::uint32_t version,
                    std::span<const std::uint8_t> out, std::span<std::uint8_t> in)
{
    return CommandV1{
        .version = version,
        .command = command,
        // The driver only reads through outdata; the ABI just lacks the const.
        .outdata = const_cast<std::uint8_t*>(out.data()),
        .outsize = static_cast<std::uint32_t>(out.size()),
        .indata = in.data(),
        .insize = static_cast<std::uint32_t>(in.size()),
        .result = static_cast<std::uint32_t>(kEcResultUnset),
    };
}

EcResponse decode_v1(const CommandV1& cmd, IoctlResult ioctl_result)
{
    const auto result = static_cast<EcResult>(cmd.result);
    if (!ioctl_result) {
        return std::unexpected(EcError{Protocol::V1, ioctl_result.error(), result});
    }
    if (result != EcResult::Success) {
        return std::unexpected(EcError{Protocol::V1, 0, result});
    }
    return response_size(*ioctl_result, cmd.insize);
}

std::vector<std::uint8_t> encode_v2(std::uint32_t command, std::uint32_t version,
                                    std::span<const std::uint8_t> out, std::size_t insize)
{
    const CommandV2Header header{
        .version = version,
        .command = command,
        .outsize = static_cast<std::uint32_t>(out.size()),
        .insize = static_cast<std::uint32_t>(insize),
        .result = static_cast<std::uint32_t>(kEcResultUnset),
    };
    std::vector<std::uint8_t> buffer(sizeof header + std::max(out.size(), insize));
    std::memcpy(buffer.data(), &header, sizeof header);
    std::ranges::copy(out, buffer.begin() + sizeof header);
    return buffer;
}

EcResponse decode_v2(std::span<const std::uint8_t> buffer, IoctlResult ioctl_result,
                     std::span<std::uint8_t> in)
{
    CommandV2Header header{};
    if (buffer.size() < sizeof header) {
        return std::unexpected(EcError{Protocol::V2, EINVAL, kEcResultUnset});
    }
    std::memcpy(&header, buffer.data(), sizeof header);
    const auto result = static_cast<EcResult>(header.result);

    if (!ioctl_result) {
        return std::unexpected(EcError{Protocol::V2, ioctl_result.error(), result});
    }
    if (result != EcResult::Success) {
        return std::unexpected(EcError{Protocol::V2, 0, result});
    }

    const auto payload = buffer.subspan(sizeof header);
    const auto n = response_size(*ioctl_result, std::min(in.size(), payload.size()));
    std::ranges::copy(payload.first(n), in.begin());
    return n;
}

Protocol select_protocol(IoctlResult v1_probe) noexcept
{
    return !v1_probe && v1_probe.error() == ENOTTY ? Protocol::V2 : Protocol::V1;
}

std::expected<void, std::string> check_driver_version(std::string_view contents)
{
    const auto line = contents.substr(0, contents.find('\n'));
    if (line != kCrosEcDriverVersion) {
        return std::unexpected(std::format("EC version mismatch: got '{}', expected '{}'",
                                           line, kCrosEcDriverVersion));
    }
    return {};
}

} // namespace cbi
