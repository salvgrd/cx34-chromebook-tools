// SPDX-License-Identifier: BSD-3-Clause
#include "cros_ec_device.hpp"

#include <fcntl.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include <array>
#include <cerrno>
#include <cstring>
#include <format>
#include <string_view>

namespace cbi {

namespace {

IoctlResult do_ioctl(int fd, unsigned long request, void* arg) noexcept
{
    const int r = ::ioctl(fd, request, arg);
    if (r < 0) {
        return std::unexpected(errno);
    }
    return r;
}

std::expected<UniqueFd, std::string> open_device(const char* path, std::string_view what)
{
    UniqueFd fd{::open(path, O_RDWR | O_CLOEXEC)};
    if (!fd.valid()) {
        return std::unexpected(std::format("{} {}: {}", what, path, std::strerror(errno)));
    }
    return fd;
}

} // namespace

std::expected<CrosEcDevice, std::string> CrosEcDevice::open(const char* path)
{
    auto fd = open_device(path, "open");
    if (!fd) {
        return std::unexpected(std::move(fd.error()));
    }

    std::array<char, 80> version{};
    const ssize_t n = ::read(fd->get(), version.data(), version.size() - 1);
    if (n <= 0) {
        return std::unexpected("Failed to read EC version");
    }
    if (auto ok = check_driver_version({version.data(), static_cast<std::size_t>(n)}); !ok) {
        return std::unexpected(std::move(ok.error()));
    }

    auto probe = encode_v1(kEcCmdHello, 0, {}, {});
    const auto protocol = select_protocol(do_ioctl(fd->get(), kIoctlXcmdV1, &probe));
    if (protocol == Protocol::V1) {
        // Kept from the C version: a v1 driver gets a fresh descriptor after the probe.
        fd->reset();
        fd = open_device(path, "reopen");
        if (!fd) {
            return std::unexpected(std::move(fd.error()));
        }
    }

    return CrosEcDevice{std::move(*fd), protocol};
}

EcResponse CrosEcDevice::command(std::uint32_t command, std::uint32_t version,
                                 std::span<const std::uint8_t> out,
                                 std::span<std::uint8_t> in)
{
    if (protocol_ == Protocol::V1) {
        auto cmd = encode_v1(command, version, out, in);
        const auto r = do_ioctl(fd_.get(), kIoctlXcmdV1, &cmd);
        return decode_v1(cmd, r);
    }

    auto buffer = encode_v2(command, version, out, in.size());
    const auto r = do_ioctl(fd_.get(), kIoctlXcmdV2, buffer.data());
    return decode_v2(buffer, r, in);
}

} // namespace cbi
