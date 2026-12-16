// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include "ec_protocol.hpp"

#include <cstdint>
#include <span>

namespace cbi {

// Sends one EC host command. Implemented by the real device and by test fakes.
class EcTransport {
public:
    virtual ~EcTransport() = default;

    // `out` is the request payload. At most in.size() response bytes are
    // written to `in`; the number written is returned.
    [[nodiscard]] virtual EcResponse command(std::uint32_t command, std::uint32_t version,
                                             std::span<const std::uint8_t> out,
                                             std::span<std::uint8_t> in) = 0;

protected:
    EcTransport() = default;
    EcTransport(const EcTransport&) = default;
    EcTransport(EcTransport&&) = default;
    EcTransport& operator=(const EcTransport&) = default;
    EcTransport& operator=(EcTransport&&) = default;
};

} // namespace cbi
