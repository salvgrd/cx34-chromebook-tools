{ lib, stdenv }:

stdenv.mkDerivation {
  pname = "cbi-tool-c";
  version = "unstable-2026-05-11";

  src = ./cbi-tool.c;
  dontUnpack = true;

  buildPhase = ''
    runHook preBuild
    $CC -std=gnu11 -O2 -Wall -o cbi-tool $src
    runHook postBuild
  '';

  installPhase = ''
    runHook preInstall
    install -Dm755 cbi-tool $out/bin/cbi-tool
    runHook postInstall
  '';

  meta = {
    description = "Original C cbi-tool, kept as the reference for the C++ port";
    homepage = "https://chromium.googlesource.com/chromiumos/platform/ec";
    license = lib.licenses.bsd3;
    platforms = lib.platforms.linux;
    mainProgram = "cbi-tool";
  };
}
