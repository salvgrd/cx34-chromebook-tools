{
  description = "CBI and GSC tooling for the ASUS Chromebook Plus CX34";

  inputs.nixpkgs.url = "github:NixOS/nixpkgs/nixos-unstable";

  outputs =
    { self, nixpkgs }:
    let
      forAllSystems = nixpkgs.lib.genAttrs [
        "x86_64-linux"
        "aarch64-linux"
      ];
    in
    {
      packages = forAllSystems (
        system:
        let
          pkgs = nixpkgs.legacyPackages.${system};
        in
        {
          cbi-tool = pkgs.callPackage ./cbi-tool { };
          cbi-tool-c = pkgs.callPackage ./original-c { };
          gsctool = pkgs.callPackage ./nix/gsctool.nix { };
          default = self.packages.${system}.cbi-tool;
        }
      );

      checks = forAllSystems (system: {
        inherit (self.packages.${system}) cbi-tool cbi-tool-c;
      });

      devShells = forAllSystems (
        system:
        let
          pkgs = nixpkgs.legacyPackages.${system};
        in
        {
          default = pkgs.mkShell {
            inputsFrom = [ self.packages.${system}.cbi-tool ];
            packages = [ pkgs.gtest ];
          };
        }
      );
    };
}
