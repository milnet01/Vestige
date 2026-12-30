# Our own build of WiX

WiX makes the Windows `.msi` (3D_E-S0803). Its makers ask a fee for the programs they
built, under an agreement that nobody here has accepted. Programs built from the source
need no agreement, so `scripts/build_wix.py` compiles WiX 7.0.1 from its source, and uses
nothing ready-made from WiX's makers: no tool, NuGet package or extension.

One file in that source is used as it came: `darice.cub`, Microsoft's rules for a package,
with which `wix msi validate` checks the finished `.msi`. Nothing of it is shipped.

- `no-fee-agreement.patch` takes the question for that agreement out of WiX's source,
  and the parts we do not build. It contains WiX's code, so it is under WiX's licence,
  `LICENSE-MS-RL.txt`, © .NET Foundation and contributors.
- The other files here are Vestige's own: project files that need no package.

For a new version of WiX, change its URL and hash in `scripts/build_wix.py`, make the
patch again, and look at each page of the wizard: `scripts/write_msi_files.py` changes
WiX's pages, and stops where they are not as it knows them.
