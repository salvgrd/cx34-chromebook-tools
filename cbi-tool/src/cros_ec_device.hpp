// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include "ec_protocol.hpp"
#include "ec_transport.hpp"
#include "unique_fd.hpp"

#include <expected>
#include <string>

namespace cbi {

// The kernel's /dev/cros_ec character device.
class CrosEcDevice final : public EcTransport {
public:
    static constexpr const char* kDefaultPath = "/dev/cros_ec";

    // Opens the device, checks the driver version and picks the ioctl ABI.
    // On failure the error is a diagnostic line for stderr.
    [[nodiscard]] static std::expected<CrosEcDevice, std::string>
    open(const char* path = kDefaultPath);

    [[nodiscard]] EcResponse command(std::uint32_t command, std::uint32_t version,
                                     std::span<const std::uint8_t> out,
                                     std::span<std::uint8_t> in) override;

private:
    CrosEcDevice(UniqueFd fd, Protocol protocol) noexcept
        : fd_{std::move(fd)}, protocol_{protocol}
    {
    }

    UniqueFd fd_;
    Protocol protocol_;
};

} // namespace cbi
