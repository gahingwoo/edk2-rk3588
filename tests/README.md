# Tests without a board

```sh
sudo apt install build-essential acpica-tools   # once
tests/run.sh
```

It takes about a minute and prints a table. `tests/run.sh acpi` runs only the tests with "acpi" in their name. The same script runs for every push and pull request (`.github/workflows/quick-checks.yml`).

| Test | What it catches |
| --- | --- |
| `fwcheck/acpi.py` | ACPI tables that do not compile, a changed address, interrupt or hardware ID, two devices with the same ID, a device without a Windows driver |
| `fwcheck/sources.py` | a platform that will not build, a missing file, a build that takes the newest state of another repository, a Chinese character without a glyph |
| `fwcheck/boards.py` | a board, also a new one, whose image lacks what the Windows drivers need: GPU, video decoder, ACPI on by default, the supplies, an NPU regulator that a device tree confirms; a table of boards in the README that is out of date |
| `misc/gen-settings-guide --check` | a setup option that `docs/settings-guide.md` does not explain, a renamed option or changed default, a help text in only one language. After a change to the menu: edit `misc/settings-guide.toml`, run it without `--check` and commit |
| `*-host/` | a driver's logic, compiled for the PC with made-up hardware |

**You changed an ACPI table on purpose?** Run `python3 tests/fwcheck/acpi.py update`, read `git diff tests/fwcheck/ref` and commit it with your change. A new `_HID` also needs a line in `fwcheck/ids.txt`.

**You added a board, or changed what one has?** Name it in `fwcheck/config.toml`, also under `[npu.on]` or `[npu.off]`, and run `python3 tests/fwcheck/boards.py update`: it writes the table of boards into the README and `docs/boards.zh-CN.md`.

**A line "known: ..."** is a fault that is known and does not fail the run; `fwcheck/config.toml` says why it is there.

**A new test** is a folder here with a `Makefile` that has a `run` target. `eqos-host/` is a small one to copy.
