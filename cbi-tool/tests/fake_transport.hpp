// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include "ec_transport.hpp"

#include <algorithm>
#include <cstdint>
#include <expected>
#include <vector>

namespace cbi::test {

// Records the last command and replies with a scripted response.
class FakeTransport final : public EcTransport {
public:
    struct Call {
        std::uint32_t command;
        std::uint32_t version;
        std::vector<std::uint8_t> out;
        std::size_t in_capacity;
    };

    std::expected<std::vector<std::uint8_t>, EcError> reply = std::vector<std::uint8_t>{};
    std::vector<Call> calls;

    EcResponse command(std::uint32_t command, std::uint32_t version,
                       std::span<const std::uint8_t> out, std::span<std::uint8_t> in) override
    {
        calls.push_back({command, version, {out.begin(), out.end()}, in.size()});
        if (!reply) {
            return std::unexpected(reply.error());
        }
        const auto n = std::min(reply->size(), in.size());
        std::copy_n(reply->begin(), n, in.begin());
        return n;
    }
};

} // namespace cbi::test
