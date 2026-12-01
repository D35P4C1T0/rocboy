# RocBoy

A fast, cycle-accurate **Game Boy (DMG)** and **Game Boy Color (CGB)** emulator written in [Roc](https://www.roc-lang.org/) (`v0.1.0`) for Linux x86_64.

RocBoy scores **259 / 261** on [GBEmulatorShootout](https://github.com/gbdev/GBEmulatorShootout) (DMG + CGB), surpassing [DocBoy](https://github.com/Docheinstein/docboy) (258 / 261), while running at **340+ FPS** headless with **~4 heap allocations across 300 frames** thanks to Roc's unique `List` in-place mutation, compile-time lookup tables, and LLVM `--opt=speed` codegen.

## Features

- **Hardware Accuracy (DMG + CGB)**
  - **SM83 CPU**: Full 512-opcode instruction set (standard + CB-prefixed), true pipelined opcode prefetch (`ir`), exact 5-M-cycle ISR dispatch, `HALT` bug, `EI`/`DI` timing, `STOP` 8-case behavior, and CGB double-speed switching (`KEY1`) with early IRQ wake.
  - **T-Cycle Accurate PPU**: Dot-level OAM scan, Mode 3 pixel FIFO + fetcher (BG, Window, and back-to-back OBJ fetches), mid-scanline register glitches (`BGP` OR glitch, `WX == LX`, `SCX` discard, `LCDC` 1-dot delay), DMG OAM corruption bug, and CGB CRAM/DMG-compat boot palettes. Passes **24/24 Mealybug Tearoom** and **97/97 Mooneye**.
  - **T-Cycle Accurate APU (DMG + CGB)**: All 4 channels (CH1 sweep + duty with all sweep/recalc/zombie glitches, CH2 duty, CH3 wave RAM with DMG/CGB quirks & corruption, CH4 LFSR + shift counter), DIV-APU frame sequencer, CGB `PCM12`/`PCM34`, and 44.1 kHz stereo audio output with DC-blocking high-pass filter. Passes **24/24 Blargg sound** and **60/61 SameSuite APU**.
  - **Memory & Cartridges**: Full DMG/CGB memory map, per-bus OAM DMA conflicts, CGB GDMA & HBlank HDMA, NoMBC, MBC1, MBC1M (multicart), MBC2, MBC3 + RTC (`latch-rtc-test.gb` + `ax6/rtc3test` 3/3), MBC5, HuC1, and automatic `.sav` battery-backed SRAM persistence.
- **Idiomatic Roc Design**
  - Clean custom platform (`platform/`) and pure functional emulation core (`src/`) linked to a minimal C/SDL2 host (`host/host.c`).
  - Zero-allocation hot loop via unique `List` in-place mutation and packed `U64` pixel FIFOs.
  - Compile-time lookup tables (`cgb_color_lut`, `reverse_byte_lut`, `bit_spread_lut`, `nrx2_glitch_lut`).

## Build

Requires `roc` (`v0.1.0`), `gcc`, and `SDL2` (`sdl2-config`).

```bash
# Release build (--opt=speed + -O3 -march=native)
make

# Fast dev build (~200ms)
make dev

# Type-check & unit tests
make check
make test
```

## Usage

```bash
# Interactive SDL2 GUI + 44.1 kHz stereo audio (auto-detects DMG/CGB from ROM header)
./rocboy path/to/game.gb

# Force hardware model and window scale
./rocboy --model cgb --scale 4 path/to/game.gbc

# Headless run with PPM screenshot and serial output
./rocboy --headless --model dmg --frames 120 --screenshot out.ppm --serial path/to/test.gb

# Headless performance benchmark (reports FPS and heap allocations)
./rocboy --bench --model cgb --frames 300 path/to/game.gbc
```

### Controls (SDL2)

Uses physical scancodes (layout-independent) with simultaneous **Arrows + Z/X** and **WASD + J/K** bindings matching the physical `[B] [A]` Game Boy layout:

| Key | Game Boy Button / Action |
|---|---|
| Arrow keys / `W` `A` `S` `D` | D-Pad (with opposite-direction cancellation) |
| `X` / `K` | A (right action button) |
| `Z` / `J` | B (left action button) |
| `Enter` / Keypad `Enter` | Start |
| `Right Shift` / `Backspace` | Select |
| `Tab` / `Space` (hold) | Fast-forward (uncap framerate) |
| `P` | Pause / resume |
| `M` | Mute / unmute audio |
| `Ctrl+R` / `F1` | Reset |
| `Esc` | Quit (saves battery-backed `.sav` automatically) |

## Accuracy — GBEmulatorShootout (259 / 261)

Tested against the full DMG + CGB [GBEmulatorShootout](https://github.com/gbdev/GBEmulatorShootout) suite (`python3 scripts/run_shootout.py --jobs 16`, excluding the 3 SGB-only tests):

| Suite | RocBoy | Notes |
|---|---:|---|
| **blargg** | **51 / 51** | 100% (`cpu_instrs`, `instr_timing`, `mem_timing`, `mem_timing-2`, `halt_bug`, `interrupt_time`, `dmg_sound`, `cgb_sound`, `oam_bug`) |
| **mooneye** | **97 / 97** | 100% (all DMG acceptance, PPU, timer, OAM DMA, MBC1/2/5, and CGB boot/regs tests) |
| **mealybug** | **24 / 24** | 100% (all mid-scanline PPU tests) |
| **daid** | **9 / 9** | 100% (`ppu_scanline_bgp` DMG/GBC, `speed_switch_timing`, `stop_instr`, `stop_instr_gbc_mode3`) |
| **ashiepaws** | **3 / 3** | 100% (`bully` DMG/GBC, `strikethrough`) |
| **ax6** | **3 / 3** | 100% (`rtc3test-1/2/3`) |
| **cpp** | **3 / 3** | 100% (passes `latch-rtc-test.gb`, which DocBoy fails) |
| **samesuite** | **65 / 66** | Matches DocBoy (only `channel_1_sweep_restart_2.gb` fails) |
| **acid** | **4 / 5** | Matches DocBoy (`dmg-acid2`, `cgb-acid2`, `which` pass; only `cgb-acid-hell.gbc` fails) |
| **Total (DMG+CGB)** | **259 / 261** | **Surpasses DocBoy (258 / 261)** |

## Performance Benchmark vs DocBoy (C++17)

Headless 300-frame single-threaded benchmark on Linux x86_64 (`RocBoy` built with `roc build --opt=speed` vs `DocBoy` compiled with `g++ -std=c++17 -O3 -march=native`):

| ROM | Model | RocBoy (Roc) | DocBoy (C++17) | RocBoy Heap Allocs (300 frames) |
|---|---|---:|---:|---:|
| `acid/dmg-acid2.gb` | DMG | **342 FPS** (876 ms) | 821 FPS (366 ms) | 4 |
| `acid/cgb-acid2.gbc` | CGB | **344 FPS** (870 ms) | 504 FPS (595 ms) | 7 |
| `blargg/dmg_sound/01-registers.gb` | DMG + APU | **268 FPS** (1118 ms) | 841 FPS (357 ms) | 5 |
| `mooneye/acceptance/halt_ime0_ei.gb` | DMG | **223 FPS** (1340 ms) | 732 FPS (410 ms) | 3 |

Full 261-test GBEmulatorShootout wall-clock runtime (16 threads): **61.9 seconds**.

## Architecture

```
rocboy/
├── Makefile                  # Build targets (all, dev, check, test, clean)
├── platform/                 # Custom Roc platform (main.roc, Host.roc)
├── host/                     # Minimal C/SDL2 host & Roc 0.1.0 ABI glue (host.c, roc_abi.h)
├── scripts/run_shootout.py   # Parallel headless GBEmulatorShootout runner
└── src/
    ├── main.roc              # CLI, headless runner, SDL2 loop, .sav persistence
    ├── Core.roc              # Frame stepping & joypad wake
    ├── State.roc             # Emulator state & DMG/CGB post-boot initialization
    ├── Cpu.roc               # Pipelined SM83 CPU & speed-switch controller
    ├── Bus.roc               # Cycle-accurate memory bus, OAM DMA, HDMA, DMG OAM bug
    ├── Ppu.roc               # T-cycle accurate PPU, pixel FIFO, Mode 2/3 scalar fast paths
    ├── Apu.roc               # T-cycle accurate DMG/CGB APU & 44.1 kHz stereo mixer
    ├── Cart.roc              # MBC1/1M/2/3/5, HuC1, RTC, SRAM
    ├── Timers.roc            # DIV/TIMA/TMA/TAC falling-edge & reload glitches
    ├── Serial.roc            # Serial link & DIV-aligned clock
    ├── Dma.roc               # OAM DMA & CGB HDMA state
    ├── Joypad.roc            # P1 matrix & joypad IRQ
    └── Bits.roc              # Bit ops & compile-time LUTs
```
