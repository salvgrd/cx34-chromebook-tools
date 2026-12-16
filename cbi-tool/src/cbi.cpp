// SPDX-License-Identifier: BSD-3-Clause
#include "cbi.hpp"

namespace cbi {

namespace {

constexpr std::uint32_t kCbiFlagNone = 0;

void append_le32(std::vector<std::uint8_t>& buf, std::uint32_t value)
{
    for (int i = 0; i < 4; ++i) {
        buf.push_back(static_cast<std::uint8_t>(value >> (8 * i)));
    }
}

} // namespace

std::expected<std::vector<std::uint8_t>, EcError> cbi_get(EcTransport& ec, CbiTag tag)
{
    std::vector<std::uint8_t> request;
    append_le32(request, static_cast<std::uint32_t>(tag));
    append_le32(request, kCbiFlagNone);

    std::vector<std::uint8_t> response(kCbiGetResponseCapacity);
    return ec.command(kEcCmdGetCrosBoardInfo, 0, request, response)
        .transform([&](std::size_t n) {
            response.resize(n);
            return std::move(response);
        });
}

std::expected<void, EcError> cbi_set(EcTransport& ec, CbiTag tag,
                                     std::span<const std::uint8_t> data)
{
    std::vector<std::uint8_t> request;
    request.reserve(12 + data.size());
    append_le32(request, static_cast<std::uint32_t>(tag));
    append_le32(request, kCbiFlagNone);
    append_le32(request, static_cast<std::uint32_t>(data.size()));
    request.insert(request.end(), data.begin(), data.end());

    return ec.command(kEcCmdSetCrosBoardInfo, 0, request, {}).transform([](std::size_t) {});
}

} // namespace cbi
