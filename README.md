# MacOS9-Sleep

> [!CAUTION]
> ### 🤖 AI-Generated Code Ahead
> **This entire repository was crafted with the help of AI.**
>
> If you are allergic to neural networks, synthesized functions, or autocomplete on steroids, **this repository is not for you**.
> You are kindly invited to close this page and write your code line-by-line in `ed` or `vim`. Everyone else, enjoy!

**Sleep Support** is an extension that lets the 12" iBook G4 mid 2005 (PowerBook6,7) sleep and wake under Mac OS 9.2.2.
The Mac OS ROM file stays as installed. Tested on one machine.

What to install, and in which order: [docs/INSTALL.md](docs/INSTALL.md). Sleep Support needs
[Monitor Support](https://github.com/brunocastello/MacOS9-Video) and a changed `Apple CPU Plugins`
(`tools/patch_cpu_plugins.py` changes your own copy of version 4.0.1).

- `sleepsupport/`: the extension. `sleeplog/`: SleepLog, for bug reports.
- `docs/`: how it was found out. `docs/EXTENSIONS.md` is the latest; tools named there that are gone are in the history.

License: GPL-2.0 (`radeonwake.c` comes from Linux). `usbwake.c` and the changes to the power plugin come from
[mini-9](https://github.com/sethkush/mini-9) (ISC), `video/ndrv.lds` from classicvirtio (MIT).
