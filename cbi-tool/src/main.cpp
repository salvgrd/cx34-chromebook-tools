// SPDX-License-Identifier: BSD-3-Clause
#include "cli.hpp"
#include "cros_ec_device.hpp"

#include <iostream>
#include <string_view>
#include <vector>

int main(int argc, char* argv[])
{
    const std::vector<std::string_view> args(argv, argv + argc);

    const auto command = cbi::parse_args(args);
    if (!command) {
        std::cerr << command.error().message;
        return 1;
    }

    auto device = cbi::CrosEcDevice::open();
    if (!device) {
        std::cerr << device.error() << '\n'
                  << "Failed to initialize /dev/cros_ec.\n"
                     "Try: lsmod | grep cros_ec; dmesg | grep cros\n";
        return 1;
    }

    return cbi::run(*command, *device, std::cout, std::cerr);
}
