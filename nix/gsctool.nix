# Packaging only: gsctool is upstream Google code from chromiumos/platform/ec.
{ lib, stdenv, fetchgit, pkg-config, openssl, libusb1 }:

stdenv.mkDerivation {
  pname = "gsctool";
  version = "unstable-2025-05-20";

  src = fetchgit {
    url = "https://chromium.googlesource.com/chromiumos/platform/ec";
    rev = "9d3d5a3fd02e387b2547bd7946db8f7d70ffe405";
    sha256 = "sha256-r6cRcfG85Ed2jMaKpW+v7zCnhDKxYqk2EHfSukRq6To=";
  };

  dontUnpack = true;
  phases = [ "buildPhase" "installPhase" ];

  nativeBuildInputs = [ pkg-config ];
  buildInputs = [ openssl libusb1 ];

  buildPhase = ''
    export SRC="$src"
    install -d build
    cd build
    cp -rL --no-preserve=mode "$SRC"/* .
    chmod -R u+w .

    cd extra/usb_updater
    substituteInPlace Makefile --replace-fail "-Werror" ""

    cat > generated_version.h <<'GENDONE'
    /* Generated stub for hermetic Nix build */
    #ifndef __CROS_EC_GENERATED_VERSION_H
    #define __CROS_EC_GENERATED_VERSION_H
    #define VERSION "gsctool_nixos_unstable_2025_05_20"
    #define BUILD_INFO "gsctool built from CrOS EC gsc_utils branch"
    #define DATE "2025-05-20"
    #define BUILDER "nixpkgs"
    #endif
GENDONE

    make -j$NIX_BUILD_CORES
  '';

  installPhase = ''
    mkdir -p $out/bin
    cp "$TMPDIR"/build/extra/usb_updater/gsctool $out/bin/gsctool
  '';

  meta = with lib; {
    description = "Userspace tool for Google Security Chip (Cr50/Ti50)";
    longDescription = ''
      gsctool talks to the Cr50/Ti50 Google Security Chip via /dev/tpm0 or USB.
      Used to open Case-Closed Debugging (CCD), clear hardware write-protect,
      inspect/update GSC firmware, and manage CCD capabilities.

      On the CX34 this must run before any cbi-tool write; see README.md.
    '';
    homepage = "https://chromium.googlesource.com/chromiumos/platform/ec/+/refs/heads/main/extra/usb_updater/";
    license = licenses.bsd3;
    platforms = platforms.linux;
    mainProgram = "gsctool";
  };
}