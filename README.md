# MacOS9-Sleep

Sleep and screen light for the 12" iBook G4 mid 2005 (PowerBook6,7) under Mac OS 9.2.2. Work in progress:
start with `docs/FINDINGS.md`. Written with the help of AI (Claude).

- `tools/patch_cpu_plugins.py` patches your own copy of Apple CPU Plugins 4.0.1 so that the iBook starts with it.
  Two of its three patches come from [mini-9](https://github.com/sethkush/mini-9).
- `video/` is the MacOS9-Video driver plus control of the panel light, to be merged there once it is tested.
- `lighttest/` checks that the Radeon controls the panel's light.

No Apple file is included here.

What to install, and why the CPU plugin is needed: [docs/INSTALL.md](docs/INSTALL.md).
