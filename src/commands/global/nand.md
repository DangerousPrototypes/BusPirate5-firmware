# `nand` command

Diagnostics, garbage collection, and stress testing for the on-board SPI NAND flash and its Dhara flash translation layer (FTL). Available on hardware with NAND storage (`BP_HW_STORAGE_NAND`).

## Synopsis

```
nand [info|id|raw|regs|gc|scan|stress] [-i <count>] [-n <sectors>] [-y] [-h]
```

If no subcommand is given, `info` is run.

## Subcommands

| Subcommand | Requires mounted NAND | Description |
|------------|:---------------------:|-------------|
| `info` | yes | Show NAND chip info (manufacturer, geometry, capacity) and FTL statistics (sectors used, journal size, utilization). Default when no subcommand is given. |
| `id` | no | Print the raw READ ID bytes captured during detection (3 rows for address-byte offsets 0–2). Works even when chip detection failed. |
| `raw` | no | Bit-bang a READ ID transaction directly on the SPI bus, bypassing the driver, both cold and after a reset. For diagnosing detection problems. |
| `regs` | no | Dump the protect (`A0h`), feature (`B0h`), and status (`C0h`) registers. With `-y`, also clears block protection (`A0h = 0`). |
| `gc` | yes | Force a full garbage collection pass and report steps taken and journal size before/after. |
| `scan` | yes | Read-only surface scan of every sector; reports read errors. Press the button to abort. |
| `stress` | yes | **Destructive** write / GC / verify stress test. Writes a known pattern, forces garbage collection, reads back, and verifies data integrity. Destroys all data — run `format` afterwards. |

## Flags

| Short | Long | Argument | Description |
|:-----:|------|:--------:|-------------|
| `-i` | `--iterations` | `<count>` | Number of write/GC/verify cycles for the `stress` test. Range 1–1000, default 4. |
| `-n` | `--sectors` | `<sectors>` | Number of sectors to exercise per cycle in the `stress` test. Range 1–65535, default 64 (clamped to device capacity). |
| `-y` | `--yes` | — | Skip the confirmation prompt for destructive actions (`stress`), and clear block protection in `regs`. |
| `-h` | `--help` | — | Show auto-generated help (usage, flags, and subcommands). |

Flags accept any of these syntaxes: `-i 4`, `-i=4`, `--iterations 4`, `--iterations=4`.

## Examples

| Goal | Command |
|------|---------|
| Show FTL info and status | `nand info` |
| Dump captured READ ID bytes (even if detection failed) | `nand id` |
| Raw READ ID on the SPI bus, bypassing the driver | `nand raw` |
| Dump protect/feature/status registers | `nand regs` |
| Dump registers and clear block protection | `nand regs -y` |
| Force a full garbage collection pass | `nand gc` |
| Read-only surface scan | `nand scan` |
| Destructive stress test, 4 cycles | `nand stress -i 4` |
| Stress test, 8 cycles over 128 sectors | `nand stress -i 8 -n 128` |
| Stress test without the confirmation prompt | `nand stress -y` |

## Notes

- `id`, `raw`, and `regs` are low-level hardware diagnostics that do not require the NAND to be successfully detected or mounted — useful when the chip reports an unexpected JEDEC ID or fails to initialize.
- `stress` sets storage as unavailable after it runs; run `format` to rebuild the file system before using storage again.
