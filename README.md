# TU_GISTDA – STM32F429ZI Firmware

Firmware for a custom STM32F429ZI board, built with
[PlatformIO](https://platformio.org/) and the **STM32Cube HAL** framework.

The current program runs on **FreeRTOS V10.3.1** with two tasks. One blinks the
status LED. The other (`hello`) prints "Hello World" over the debug UART once
a second.

---

## 1. Requirements

| What | Notes |
|---|---|
| [VS Code](https://code.visualstudio.com/) + **PlatformIO IDE** extension | or the PlatformIO CLI only: `pip install platformio` |
| ST-Link programmer (V2 / V3) | connected to the board's SWD header |
| USB-UART adapter (3.3 V) | to read the debug output |
| `make` (optional) | for the `make` shortcuts below |

PlatformIO downloads the ARM GCC toolchain and the STM32Cube F4 framework the
first time you build.

---

## 2. Project layout

Code is split **by subsystem**: `include/<subsystem>/` holds the headers,
`src/<subsystem>/` the sources. `platformio.ini` adds every `include/<subsystem>/`
folder to the include path, so a file just writes `#include "eps_handler.h"`.
To add a subsystem (e.g. ADCS): create `include/adcs/` + `src/adcs/` and add
`-I$PROJECT_INCLUDE_DIR/adcs` to `build_flags`.

```
.
├── platformio.ini              # Build settings (board, framework, include paths, upload)
├── Makefile                    # Shortcuts: build, upload, clean, monitor, test-host
├── boards/
│   └── custom_f429zi.json      # Board definition: STM32F429ZI, 2 MB flash, 192 KB RAM
├── include/                    # Board-level configuration
│   ├── board.h                 # ← Pins & clock source for OUR board (edit here)
│   ├── main.h
│   ├── FreeRTOSConfig.h        # FreeRTOS settings: heap size, tick rate, priorities
│   ├── stm32f4xx_hal_conf.h    # HAL modules enabled (SPI, UART ...)
│   ├── obc/                    # OBC core services
│   │   ├── datapool.h          # ← Latest telemetry of every subsystem (dp_eps_t ...)
│   │   ├── console.h           # Menu / commands on the debug UART
│   │   └── debug_log.h         # dbg_printf(): thread-safe printing
│   ├── comm/                   # Radio transponder (RFM98PW = SX1278)
│   │   ├── radio_config.h      # ← Radio link settings (frequency, bit rate, sync word ...)
│   │   ├── radio.h             # C interface to the radio (RadioLib inside)
│   │   ├── radio_hw.h          # Low-level SPI / pin access to the SX1278
│   │   └── comm.h              # comm_send() / comm_receive(): raw radio packets
│   ├── tctm/                   # Ground commands (TC) and telemetry (TM)
│   │   ├── tc_frame.h          # ← Frame format, command types, NACK codes (= ground ICD)
│   │   └── tc_handler.h        # "tc" task: executes ground commands, HK beacon
│   └── eps/                    # Electrical Power System
│       ├── eps_handler.h       # ← EPS task (1 s) + eps_set_output()
│       └── eps_uart.h          # UART8 byte link to the EPS
├── src/
│   ├── main.c                  # Clock setup, GPIO, UART, start-up tests, task creation
│   ├── bsp/                    # Board support (STM32 HAL glue)
│   │   ├── stm32f4xx_hal_msp.c # Pin / clock setup for each peripheral
│   │   └── stm32f4xx_it.c      # Interrupt handlers (SysTick, faults, UART, EXTI)
│   ├── obc/                    # datapool.c, console.c, debug_log.c
│   ├── comm/                   # radio_hw.c, radio_hal.cpp/.hpp, radio.cpp,
│   │                           # radio_verify.c, comm.c ("comm" task, owns the radio)
│   ├── tctm/                   # tc_frame.c (pure C, host-tested), tc_handler.c ("tc" task)
│   └── eps/                    # eps_handler.c ("eps" task), eps_uart.c (UART8 driver)
├── docs/
│   └── GROUND_EPS_ICD.md       # For the ground team: radio settings, frames, EPS commands
├── tools/
│   └── tusat_gs.py             # Ground tool: build commands, decode replies / beacons
├── test/
│   └── host/tc_frame_test.c    # Runs on the PC: make test-host
├── lib/
│   └── FreeRTOS/               # FreeRTOS kernel V10.3.1 (Cortex-M4F port, heap_4)
└── scripts/
    └── extra_flags.py          # FPU flags for the linker; no exceptions/RTTI for C++
```

---

## 3. Build, upload, clean

### In VS Code

Open the project folder. The PlatformIO toolbar is in the blue status bar at
the bottom of the window:

| Button | Action |
|---|---|
| ✓ | Build |
| → | Build + upload |
| 🗑 | Clean |
| 🔌 | Serial monitor |

You can also open the PlatformIO sidebar (the alien icon) and go to
**Project Tasks → f429zi**.

### From the terminal

| Task | `make` | PlatformIO CLI |
|---|---|---|
| Build | `make` / `make build` | `pio run` |
| Build + upload | `make upload` | `pio run -t upload` |
| Clean | `make clean` | `pio run -t clean` |
| Remove all build files | `make fullclean` | `pio run -t fullclean` |
| Serial monitor | `make monitor` | `pio device monitor` |

Build output is written to `.pio/build/f429zi/`:
- `firmware.elf`: with debug symbols
- `firmware.bin`: raw binary

If `pio` is not on your PATH, the Makefile falls back to
`~/.platformio/penv/bin/pio`, the copy installed by the VS Code extension. You
can also give the path yourself: `make build PIO=/path/to/pio`.

---

## 4. Hardware connections

### Programming (SWD, ST-Link)

| ST-Link | Board |
|---|---|
| SWDIO | PA13 |
| SWCLK | PA14 |
| GND | GND |
| 3.3 V (sense) | VDD |
| NRST (recommended) | NRST |

### Debug UART (USART3, 115200 8N1)

| USB-UART adapter | Board |
|---|---|
| RX | PD8 (TX) |
| TX | PD9 (RX) |
| GND | GND |

### Radio transponder (RFM98PW = SX1278, on board)

Pins from the [OBC + Commu docs](https://northbangkokspace.github.io/tusat-docs/subsystems/obc-commu/):

| Radio pin | MCU pin | Use |
|---|---|---|
| SCK / MISO / MOSI | PA5 / PA6 / PA7 | SPI1, 5.25 MHz, mode 0 |
| NSS | PA4 | Chip select (GPIO, active low) |
| RST | PE2 | Reset (active low) |
| DIO0 | PF2 | Packet sent / packet received |
| DIO1 … DIO4 | PF3, PF4, PE3, PE4 | Not used yet |

At start-up the firmware:
1. runs a radio self-test (`radio_hw_self_test()` in [`src/comm/radio_hw.c`](src/comm/radio_hw.c)),
2. configures the radio with **RadioLib 8.0.0** (`radio_init()` in [`src/comm/radio.cpp`](src/comm/radio.cpp)),
3. reads every setting back and compares it with [`include/comm/radio_config.h`](include/comm/radio_config.h)
   (`radio_verify_config()`).

None of this transmits. After that, the `comm` task puts the radio in receive
mode and the `tc` task handles ground commands (PING, EPS_GET_TM,
EPS_SET_OUTPUT). The OBC **transmits** the reply to every valid command and an
**HK_EPS beacon every 30 s** (`hk off` on the debug console stops the beacon
until the next reset). Frame format and commands for the ground team:
[`docs/GROUND_EPS_ICD.md`](docs/GROUND_EPS_ICD.md).

> ⚠️ Always connect the antenna (or a 50 Ω dummy load) before powering the board.

#### Sending and receiving

```c
#include "comm.h"

/* send: blocks until the packet has left the antenna (≈ 26 ms for 19 bytes) */
comm_status_t r = comm_send(data, len, 1000);           /* len = 1..63 */

/* receive: waits up to 5 s for the next packet (radio CRC already checked) */
uint8_t buf[COMM_MAX_PAYLOAD]; size_t n; comm_rx_info_t info;
if (comm_receive(buf, sizeof buf, &n, &info, 5000) == COMM_OK) { /* info.rssi_dbm ... */ }
```

- The `comm` task owns the radio; never call RadioLib or `radio_*()` from other tasks.
- The radio is half-duplex: while `comm_send()` transmits (≈ 26–65 ms), nothing is received.
- Received packets wait in a queue of 4. If nobody calls `comm_receive()`, newer packets are
  dropped and counted in `comm_get_stats()`.
- DIO0 (PF2) is an interrupt on EXTI2 with priority 6 (it calls FreeRTOS).

#### Link settings (the ground station must match)

| Setting | Value |
|---|---|
| Frequency | 433.500 MHz, uplink = downlink (half-duplex) |
| Modulation | 2-FSK, **no Gaussian shaping** (the team's GS has FSK only) |
| Bit rate | 9600 bps |
| Deviation | ±4.8 kHz (the chip's actual value: 4.76 kHz) |
| Coding | NRZ, MSB first, no whitening, no Manchester |
| Packet | preamble 8 × `AA` · sync `01 23 45 67 89 AB CD EF` · length (1 B) · payload ≤ 63 B · CRC-16 |
| CRC | poly 0x1021, init 0x1D0F, inverted, over length + payload |
| OBC receiver | 125 kHz total bandwidth, AFC off |
| OBC TX power | 12 dBm (PA_BOOST output) |

Expected output after reset:

```
Hello, World from STM32F429ZI!
SYSCLK = 168 MHz (16 MHz HSE crystal), FreeRTOS V10.3.1
[radio] version 0x12 (expect 0x12) | OpMode 0x09 (expect 0x09) | Frf 0x6C8000 = 434000000 Hz (expect 434000000)
[radio] write/read test: wrote 0xA5, read 0xA5 | DIO0 = 0
[radio] SELF-TEST PASSED (code 0)
[radio] radio_init() = 0 (RADIOLIB_ERR_NONE)
[radio] configuration read back from the SX1278:
  Frequency [Hz]          433500000 (expect 433500000 +/- 62)  ok
  Deviation [Hz]               4760 (expect 4800 +/- 96)  ok
  Bit rate [bps]               9600 (expect 9600 +/- 48)  ok
  Rx bandwidth DSB [Hz]      125000 (expect 125000 +/- 12500)  ok
  ...
[radio] CONFIG CHECK PASSED (0 mismatches)
Hello World from FreeRTOS task 'hello' #0 (tick 0 ms)
Hello World from FreeRTOS task 'hello' #1 (tick 1000 ms)
Hello World from FreeRTOS task 'hello' #2 (tick 2000 ms)
...
```

---

## 5. Adapting to the board

All board-specific settings are in [`include/board.h`](include/board.h).

| Setting | Default | Change it when |
|---|---|---|
| `LED_GPIO_PORT` / `LED_PIN` | PG13 | The status LED is on a different pin |
| `DEBUG_UART_*` | USART3 on PD8/PD9 | A different UART is used for debug output |
| `BOARD_USE_HSE` | `1` (16 MHz HSE crystal) | Set it to `0` to use the internal 16 MHz HSI instead, e.g. if the crystal fails. If the crystal changes, set `HSE_VALUE` in `stm32f4xx_hal_conf.h` (whole MHz, 4–26 MHz) |
| `RADIO_*` | SPI1, PA4–PA7, PE2, PF2 | The radio wiring changes |

With either clock source the system clock is **168 MHz**. The APB1 bus runs at
42 MHz, APB2 at 84 MHz and the 48 MHz USB/SDIO clock is available.

### Adding a peripheral (e.g. SPI)

1. Uncomment `#define HAL_SPI_MODULE_ENABLED` in `include/stm32f4xx_hal_conf.h`.
2. Set up its pins and clock in `HAL_SPI_MspInit()` in `src/stm32f4xx_hal_msp.c`.
3. Call `HAL_SPI_Init()` from your code.

---

## 6. EPS handler, datapool and console

### EPS link

| | |
|---|---|
| UART | **UART8**: RX = PE0, TX = PE1, 115200 8N1 (PC104 "EPS TX/RX") |
| Frames | KISS: `C0 00 CMD [PARAM…] C0`, built and decoded by `../tusat-fsw/libs/common` (`kiss.c`, `eps_proto.c`) |
| Docs | <https://northbangkokspace.github.io/tusat-docs/subsystems/eps/> |

Replies, as measured on the real EPS (they differ from what `eps_parse_response()`
in `tusat-fsw` expects, so `eps_handler.c` checks them itself):

| Request | Reply |
|---|---|
| `GET_OUTPUT ch` (`C0 00 03 ch C0`) | `C0 00 89 state ch C0` |
| `GET_ADM1177 ch` | `C0 00 89 mV_lo mV_hi mA_lo mA_hi ch C0` |
| `GET_TEMP_BAT ch` | `C0 00 89 <float32 LE> C0` (no channel byte) |

The reply CMD is always `0x89`. A reply with the wrong length or channel is counted
as `mismatched` and skipped.

`platformio.ini` uses `lib_extra_dirs = ../tusat-fsw/libs`, so **the `tusat-fsw`
repository must sit next to this one** (`~/tusat/tusat-fsw`).

### The `eps` task (every 1 s)

1. Executes queued switch commands (`eps_set_output()`), then reads the output
   state back to confirm.
2. Polls: ON/OFF state and ADM1177 voltage/current of outputs CH0–CH5, and
   battery temperatures 0–1 (14 requests, 60 ms timeout each).
   INA226 (solar/battery inputs) is not polled yet.
3. Writes everything to the datapool and, every 5 s, prints a summary.

If the EPS does not answer for 3 cycles, the link is marked **DOWN** and only one
probe request is sent per cycle until it answers again.

| Channel | Use | Notes |
|---|---|---|
| CH0 | OBC | **Switching it off is refused** (the OBC would cut its own power) |
| CH1 | ADCS | |
| CH2 | Payload | |
| CH3–CH5 | not assigned yet | |

### Datapool

```c
#include "datapool.h"
dp_eps_t eps;
if (datapool_read_eps(&eps) && eps.out_state[2].valid && eps.out_state[2].on) { ... }
```

Each value has a `valid` flag (false = never received, or the last request
failed). `updated_ms` is when the record was last written; `link_up`,
`timeouts`, `bad_frames` and the latency fields describe the link.

### Debug console

Open the debug UART (`make monitor`), type a command and press Enter:

| Command | Does |
|---|---|
| `help` | List the commands |
| `status` | Full EPS report from the datapool |
| `eps on <ch>` | Switch output `<ch>` (0–5) on, e.g. `eps on 2` = Payload |
| `eps off <ch>` | Switch it off (`eps off 0` is refused) |

---

## 7. FreeRTOS

Settings are in [`include/FreeRTOSConfig.h`](include/FreeRTOSConfig.h).

| Setting | Value | Notes |
|---|---|---|
| Tick | 1 ms (`configTICK_RATE_HZ 1000`) | `SysTick_Handler` drives both the HAL tick and the FreeRTOS tick |
| Heap | 64 KB (`heap_4`) | Task stacks, queues and anything made with `pvPortMalloc` / `xTaskCreate` |
| Priorities | 8 task priorities | Higher number = more urgent. Idle task = 0 |
| Stack overflow check | On (method 2) | Stops in `Error_Handler()` via `vApplicationStackOverflowHook` |

**Interrupt priority rule:** an interrupt that calls a FreeRTOS `...FromISR()`
function must have an NVIC priority of **5 to 15**. Priorities 0–4 are never
blocked by FreeRTOS, but they must not call FreeRTOS at all.

**Before the scheduler starts:** creating the first FreeRTOS object (queue,
mutex, task) masks interrupts until `vTaskStartScheduler()`. The HAL tick
stops, so `HAL_Delay()` hangs forever after that point. In `main()`, all
hardware tests that wait come first, and FreeRTOS objects are created after them.

**Printing from tasks:** use `dbg_printf()` (thread-safe), not `printf()`.

**Inside tasks:** use `vTaskDelay()` / `vTaskDelayUntil()` instead of
`HAL_Delay()`. `HAL_Delay()` keeps the CPU busy and blocks lower-priority tasks.

**RAM budget:** the build's `RAM:` line includes the whole 64 KB heap. To see
how much of it is really used, call `xPortGetMinimumEverFreeHeapSize()`. Stack
sizes are given in words (×4 bytes). To check how much of a stack is unused,
call `uxTaskGetStackHighWaterMark()`.

---

## 8. Debugging

The project is set up for on-chip debugging through the ST-Link:

- **VS Code:** press **F5**, or open **Run and Debug → PIO Debug**.
- **CLI:** `pio debug --interface=gdb`

PlatformIO creates `.vscode/launch.json` automatically.

---

## 9. Troubleshooting

| Problem | What to check |
|---|---|
| `Error: init mode failed` / `unable to connect` on upload | SWD wiring, board power, ST-Link drivers. Add NRST, or hold reset while you start the upload. |
| Upload fails with permission denied (Linux) | Install the PlatformIO udev rules: <https://docs.platformio.org/en/latest/core/installation/udev-rules.html> |
| No serial output | TX/RX crossed? Correct port? Baud rate 115200? Shared GND? |
| Serial port name changed (`/dev/ttyUSB0` → `/dev/ttyUSB1`) | Linux numbers USB serial devices in the order they're plugged in. Check with `pio device list` |
| Garbled serial output | Wrong `HSE_VALUE` or `BOARD_USE_HSE` setting, so the clock frequency is wrong |
| Program stops in `Error_Handler()` | Usually a clock setup failure. With `BOARD_USE_HSE 1`, check the crystal, or set it to `0` to test with the internal oscillator. |
| `radio_init()` returns a negative number | RadioLib error code. Look it up in `.pio/libdeps/f429zi/RadioLib/src/TypeDef.h` (e.g. `-2` = chip not found) |
| `[radio] CONFIG CHECK FAILED` | The line marked `MISMATCH` shows which setting differs from `radio_config.h` |
| `[eps] link DOWN` | The EPS does not answer on UART8. Check the PC104 connection, that the EPS is powered, and that EPS TX goes to PE0 and EPS RX to PE1. `timeouts` counts requests without a reply; `bad` counts replies that did not decode. Set `EPS_TRACE_FIRST_CYCLE 1` in `eps_handler.c` to print raw request/reply bytes |
| Firmware hangs in `HAL_Delay()` at start-up | A FreeRTOS object was created before a hardware test that waits. See [FreeRTOS](#7-freertos) |
| `[radio] SELF-TEST FAILED` | Code 4 (`RADIO_HW_ERR_VERSION`) with version `0x00`/`0xFF`: no SPI reply. Check radio power, NSS/SCK/MISO/MOSI wiring and that RST is high. Code 5 (`RADIO_HW_ERR_READBACK`): MOSI or NSS problem |
