{
  lib,
  stdenv,
  cmake,
  gtest,
}:

stdenv.mkDerivation (finalAttrs: {
  pname = "cbi-tool";
  version = "1.0.0";

  src = lib.fileset.toSource {
    root = ./.;
    fileset = lib.fileset.unions [
      ./CMakeLists.txt
      ./src
      ./tests
    ];
  };

  nativeBuildInputs = [ cmake ];
  checkInputs = [ gtest ];

  cmakeFlags = [ (lib.cmakeBool "BUILD_TESTING" finalAttrs.doCheck) ];

  doCheck = stdenv.buildPlatform.canExecute stdenv.hostPlatform;
  checkPhase = ''
    runHook preCheck
    ctest --output-on-failure
    runHook postCheck
  '';

  meta = {
    description = "Read and write CrOS Board Info (CBI) through /dev/cros_ec";
    homepage = "https://chromium.googlesource.com/chromiumos/platform/ec";
    license = lib.licenses.bsd3;
    platforms = lib.platforms.linux;
    mainProgram = "cbi-tool";
  };
})
