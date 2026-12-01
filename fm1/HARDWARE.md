# FM-1 hardware facts

What GlyphBox's own board layer (P0, commit 2ce1897, since replaced by fm1-base) was written from, kept for reference
when reading or debugging what runs under the app. Each fact is followed by where it came from. Register *names* follow JieLi's AC79 SDK header `WL82.h`
(Apache-2.0); the addresses and values are facts about the chip and the board, not anyone's code.

Sources:
- **[emu]** fm1-emu (MIT, Joakim Eriksson): its peripheral models and notes.
- **[V15]** M-VAVE's FM-1 V15 recovery image (Apache-2.0), run in fm1-emu with a register-write log.
- **[obs]** A community firmware that plays on real units, run in fm1-emu and observed (register writes only;
  none of its code is used).
- **[sdk]** JieLi's AC79 SDK headers (Apache-2.0): `WL82.h`, `hwi.h`, `irq.h`.

## Memory

| What | Where | Source |
|---|---|---|
| Flash, executed in place | `0x02000000`; the app is entered at `0x02000120` | [emu] |
| RAM | `0x01C00000`..`0x01C80000` (512 KiB). The top from `0x01C7FD50` holds the boot object, a mailbox and the vector table | [emu] |
| Vector table | `0x01C7FE00`, one word per interrupt number | [emu] |
| Core 1 entry word | `0x01C7FFF8` | [emu] |

The app is entered in user mode with r0 = `0x01C7FE08` (the boot object), at 360 MHz as the loader leaves it
([emu] isa-notes, measured on an FM-1).

## Interrupts

- Numbers [sdk] `hwi.h`: 4..7 TIMER0..3, 11 ALNK0, 16 SPI1, 20 UART1, 24 SARADC, 63 TIMER5.
- Enable and priority, core 0: a nibble per source at `0x01EEF100 + (n / 8) * 4`, bits `(n % 8) * 4`:
  bit 0 enable, bits 1..3 priority (higher wins). Core 1's bank is at `0x01EEF300`. [emu]
- `icfg` bit 8 is the master enable besides `sti`/`cli`. [emu]
- On entry the hardware puts the interrupted pc in `reti` and, from user mode, moves to `ssp`. A handler saves
  what it uses and returns with `rti`; the compiler's `__attribute__((interrupt("")))` does that. [emu] [sdk]
- An interrupt nests into another only while that one has saved `reti`. [emu]

## Clocks and timers

- TIMER4 `0x10800` (CON, CNT, PRD): free-running at 24 MHz with CON = `0x4009`, PRD = `0xFFFFFFFF`. [obs] [emu]
- TIMER5 `0x10900`: a periodic tick from 6 MHz; PRD = 600 gives 10 kHz; CON = `0xC019`. Pending is CON bit 15,
  cleared by writing bit 14. IRQ 63. [obs] [emu]
- `0x10008` (named `SYS_DIV` in `WL82.h`): writing bit 3 starts core 1, at the address in the word at
  `0x01C7FFF8`. Working firmwares write 8 then 0 at start-up to run both cores. [V15] [obs] [emu]
- `0x10010` (`CLK_CON1`) = `0x400` selects the 48 MHz PLL output for the UART (MIDI in). [obs] [emu]

## Screen: ST7789-class, 240x240, RGB565 big-endian on the wire

| Signal | Pin | Source |
|---|---|---|
| SPI1 clock / data | PC9 / PC10, routed by `JL_IOMAP->CON1` = `0x10` | [emu] [V15] |
| Chip select | PC7 (low = selected) | [emu] |
| Data / command | PC8 (high = data) | [emu] |
| Backlight | PA2 | [emu] |

- SPI1 `0x11D00`: CON = `0x4021`, BAUD = `4`. A byte goes through BUF (`+0x08`); a block by DMA through ADR
  (`+0x0C`) and CNT (`+0x10`). CON bit 15 = done, write bit 14 to clear it. [V15] [emu]
- Panel commands used: `0x11` sleep out, `0x21` invert on, `0x29` display on, `0x2A`/`0x2B` window,
  `0x2C` write pixels. (Standard ST7789 commands.)

## Keys, encoders and LEDs

- An 11-column matrix driven by two 74HC595s: PA4 data, PA3 shift clock, PA1 latch, MSB first; a low bit
  selects a column. Rows read on PA0, PA5..PA8 and PB7, pulled up: low = closed. [emu]
- Ids 0..13 are the buttons and 14..40 the note keys (F3..G5); seven encoders on quadrature contact pairs.
  The full map of (column, row) to id is in fm1-emu's `periph.rs` (`KEYMAP`, `ENC`). [emu]
- LED lines PH6, PH9, PA9, PA10 light the LED in the selected column on rows PA7, PA8, PA5, PA6. [emu]
- Port set-up a working firmware leaves: PA DIR `0x1E1`, PU `0x1E1`, DIE `0x7FB`, HD0/HD `0x600`;
  PB DIR `0xC2`, PU/DIE `0x80`; PH DIR `0x100`, PU `0x100`, DIE `0x340`, HD0/HD `0x240`. [obs]
- MASTER is SARADC channel 4 (`0x13100`: CON, RES at `+4`; start bit 6 with enable bit 4; done bit 7). [emu]

## Audio: ALNK0 (I2S out) by DMA, 44.1 kHz

- ALNK0 `0x12E00`: CON0, CON1 (`+4`), CON2 (`+8`), CON3 (`+0x0C`), ADR3 (`+0x1C`), LEN (`+0x20`). [sdk] [emu]
- Set-up a working firmware leaves: `JL_IOMAP->CON2` = `0x3100`, `CON3` = `0x50`; CON3 = `0x83`, CON1 = `0x5000`,
  LEN, ADR3, then CON0 = `0x980` (bit 11 runs it). [obs] [V15]
- The buffer is two halves of LEN 32-bit words each (L, R, L, R...), each a signed 24-bit sample sign-extended
  to 32 bits (full scale is +-2^23). When a half finishes, CON2 bit 7 is set (write `0x88` to clear) and IRQ 11 is raised. CON0 bit 15 reads
  the half now playing; the other one is refilled. [emu]
- No other set-up is needed for sound: a working firmware writes nothing to the analog or Wi-Fi blocks. [obs]

## Flash

- SPI0 `0x11C00` talks to the 1 MiB NOR chip (JEDEC `85 60 14` or `B3 60 14`), chip select PD0 as a GPIO, with
  the XIP window off while it does. Commands: `9F`, `05`, `06`, `03`, `20` (4 KiB erase), `02` (page program).
  Code that runs during a flash access must run from RAM. [emu]

## Power

- P33, the power domain, through a byte-serial port at `0x13E08` (CON) / `0x13E0C` (DAT); its watchdog at
  P33 register `0x80` (bit 6 written = feed) and a software reset at `0xA0` bit 4. [emu]
