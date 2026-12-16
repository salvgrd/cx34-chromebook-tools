# cx34-chromebook-tools

Small tools for reading and writing CrOS Board Info (CBI) on an ASUS Chromebook
Plus CX34 running NixOS instead of ChromeOS.

| Path | What it is |
|------|------------|
| `cbi-tool/` | C++23 port of `cbi-tool`, with unit tests. The main subject of this repo. |
| `original-c/` | The original C `cbi-tool`, kept as the reference the port was checked against. |
| `nix/gsctool.nix` | A Nix package for Google's `gsctool`. Packaging only: the code is upstream ChromiumOS and none of it lives here. |
| `flake.nix` | Builds all three; `nix build` runs the C++ unit tests. |

## Why this exists

CBI is a small block of board-identity data held in an EEPROM behind the
ChromeOS Embedded Controller (EC): board version, SKU, OEM, and `FW_CONFIG`, a
bit field the firmware reads to decide which optional hardware is fitted. On
the CX34, bit 5 of `FW_CONFIG` (tag 6) is what marks the touchscreen as
present. With it clear, the firmware does not expose the touch controller.

ChromeOS ships `ectool` for this, but it is built from the ChromiumOS EC tree
and its build system. `cbi-tool` is a
standalone replacement for the two `ectool cbi` subcommands that matter here,
talking to the EC through the mainline kernel's `/dev/cros_ec` character
device.

Writing CBI is only half of the job. The EEPROM is protected by the hardware
write-protect line, which is controlled by the Google Security Chip (Cr50/Ti50),
not by anything the operating system can toggle. Clearing it means opening
Case-Closed Debugging (CCD) on the GSC with `gsctool`, which is why that tool is
packaged here too.

## Write-protect ordering

This is the part of the procedure that carries real risk. CBI is EC state; no
NixOS generation or rollback restores it.

1. Read the current value first: `sudo cbi-tool get 6`.
2. Open CCD and disable hardware write-protect with `gsctool`. Opening CCD
   typically requires developer mode and physical-presence confirmation on
   the power button. Check `gsctool --help` for the exact options of the
   build you have.
3. Only then write CBI. `cbi-tool set` writes the whole value, so OR the bit
   into the current value rather than writing `32` on its own:
   `sudo cbi-tool set 6 <current|32> 4`.
4. Re-enable write-protect.
5. Reboot. The EC and firmware read CBI at boot.

If write-protect is still asserted, the EC refuses the write and `cbi-tool`
exits with status 1.

The `FW_CONFIG` write described above has not been performed on the machine
these tools were written for; it was investigated and deliberately left alone.

## cbi-tool usage

```
cbi-tool get <tag>
cbi-tool set <tag> <value> <size>
```

`tag` is 0-12, decimal. `value` accepts decimal, `0x` hex or leading-`0` octal
(the same prefixes as `strtoull(..., 0)`). `size` is the number of bytes to
write, 1-8, stored little-endian. Every error exits with status 1.

| Tag | Name | Tag | Name |
|-----|------|-----|------|
| 0 | `BOARD_VERSION` | 7 | `PCB_SUPPLIER` |
| 1 | `OEM_ID` | 8 | `SSFC` |
| 2 | `SKU_ID` | 9 | `REWORK_ID` |
| 3 | `DRAM_PART_NUM` | 10 | `FACTORY_CALIBRATION_DATA` |
| 4 | `OEM_NAME` | 11 | `COMMON_CONTROL` |
| 5 | `MODEL_ID` | 12 | `BATTERY_CONFIG` |
| 6 | `FW_CONFIG` | | |

## Building and testing

With Nix:

```
nix build .#cbi-tool      # builds and runs the unit tests in checkPhase
nix build .#cbi-tool-c    # the original C version
nix build .#gsctool       # fetches and builds upstream gsctool
nix flake check
```

Without Nix, you need CMake 3.25+, a C++23 compiler and standard library with
`<expected>` and `<format>`, and GoogleTest:

```
cd cbi-tool
cmake -S . -B build
cmake --build build
ctest --test-dir build --output-on-failure
```

The build uses `-Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion
-Wshadow -Werror`. Pass `-DCBI_TOOL_WERROR=OFF` to drop `-Werror` on a
compiler newer than the one this was tested with (GCC 16.2), and
`-DBUILD_TESTING=OFF` to build without GoogleTest.

## Testing status

The C++ port is unit-tested against a fake transport, covering request
and response marshalling for both ioctl ABIs, the ABI selection probe, the
driver version check, argument parsing, the exact text the tool prints, and
the error paths. The tests pin the struct sizes and ioctl request numbers to
the values the kernel's definitions produce.

On a CX34 (kernel 6.18), `get` was run for every tag from 0 to 12 with both
the C and the C++ binary. Tags 0, 2, 3 and 6 returned identical bytes from
both. The other tags are not provisioned on this board: both versions
reported `-1003` and exited with status 1, and the C++ version added the
`EC result: 3 (INVALID_PARAM)` line. `set` has not been run on hardware.

## Design of the C++ port

The C version is one file with a global file descriptor, a function pointer
chosen at start-up, and the ioctl calls mixed in with the command logic. The
port separates those layers so that everything except the `ioctl(2)` call
itself can be tested without hardware.

- `ec_protocol` holds the kernel ABI and pure functions around it:
  `encode_v1`/`decode_v1` and `encode_v2`/`decode_v2` build the ioctl
  argument and interpret the result, `select_protocol` decides between the
  two ABIs from the probe result, and `check_driver_version` validates what
  the device node reports. None of them perform I/O.
- `EcTransport` is a one-method interface: send a host command, get back the
  number of response bytes or an `EcError`. `CrosEcDevice` implements it over
  `/dev/cros_ec`; the tests implement it with a fake that records requests and
  returns scripted replies.
- `cbi` builds the `GET/SET_CROS_BOARD_INFO` requests on top of any
  transport, encoding fields explicitly as little-endian instead of copying a
  packed struct.
- `cli` parses arguments into a `std::variant<GetCommand, SetCommand>` and
  runs a command against a transport, writing to caller-supplied streams so
  output can be compared byte for byte in tests.
- `UniqueFd` owns the descriptor: non-copyable, movable, closes on
  destruction.

Errors are reported with `std::expected` throughout; there are no exceptions
in the tool's own code paths. Kernel-facing structs are filled with `memcpy`
into byte buffers rather than by casting a byte array to a struct pointer.

The ABI selection is the C version's: send `EC_CMD_HELLO` through the legacy
v1 ioctl, and if the kernel answers `ENOTTY`, use the v2 ioctl from then on.
Mainline kernels reject the v1 request number with `ENOTTY`, so in practice
the v2 path is the one that runs.

### Differences from the C version

The CLI, output text and exit codes are the same for every valid invocation.
The differences are all in how invalid input and errors are handled:

- **Arguments are validated before the device is opened.** The C version
  opened `/dev/cros_ec` before checking the subcommand, the `set` argument
  count and the size, so those errors could be masked by a device error.
- **Malformed numbers are rejected.** The C version used `atoi` and
  `strtoull` without error checks, so `cbi-tool set 6 abc 4` wrote 0 to
  `FW_CONFIG`, and `-1` wrapped to `0xffffffffffffffff`. The port rejects
  non-numeric tags, values and sizes with an error message.
- **Values that do not fit in `size` bytes are rejected.** The C version
  silently dropped the high bytes, so `set 6 0x100 1` wrote 0.
- **EC errors name the result code.** After the C version's
  `CBI get failed: -1004` line, the port adds `EC result: 4 (ACCESS_DENIED)`.
- **The device is opened with `O_CLOEXEC`.**

Two defects in the C version did not survive the port: the v2 error path read
the result field after `free()`ing the buffer that held it, and the v1 path
had an `EAGAIN` branch with no effect: it assigned to a local that was then
discarded.

Kept on purpose: the usage text lists tags 0-9 although 10-12 are accepted,
and a leading `0` makes a value octal, as `strtoull` does.

## License

BSD-3-Clause; see `LICENSE`. `cbi-tool` is derived from `ectool` and
`include/ec_commands.h` in
[chromiumos/platform/ec](https://chromium.googlesource.com/chromiumos/platform/ec).
