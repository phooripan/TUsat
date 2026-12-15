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

```
.
├── platformio.ini              # Build settings (board, framework, upload, monitor)
├── boards/
│   └── custom_f429zi.json      # Board definition: STM32F429ZI, 2 MB flash, 192 KB RAM
├── include/
│   ├── board.h                 # ← Pins & clock source for OUR board (edit here)
│   ├── main.h
│   ├── FreeRTOSConfig.h        # FreeRTOS settings: heap size, tick rate, priorities
│   ├── radio_config.h          # ← Radio link settings (frequency, bit rate, sync word ...)
│   ├── radio.h                 # C interface to the radio (RadioLib inside)
│   ├── radio_hw.h              # Low-level SPI / pin access to the SX1278
│   ├── comm.h                  # ← comm_send() / comm_receive(): use these to talk to the GS
│   └── stm32f4xx_hal_conf.h    # HAL modules enabled (SPI, I2C, CAN, TIM ...)
├── src/
│   ├── main.c                  # Clock setup, GPIO, UART, FreeRTOS tasks
│   ├── stm32f4xx_hal_msp.c     # Pin / clock setup for each peripheral
│   ├── radio_hw.c              # SPI1 driver, reset, self-test
│   ├── radio_hal.cpp/.hpp      # Adapter: runs RadioLib on radio_hw + FreeRTOS
│   ├── radio.cpp               # Configures the SX1278 with RadioLib
│   ├── radio_verify.c          # Reads the configuration back and checks it
│   ├── comm.c                  # "comm" task: owns the radio, DIO0 interrupt, RX queue
│   └── stm32f4xx_it.c          # Interrupt handlers (SysTick, faults)
├── lib/
│   └── FreeRTOS/               # FreeRTOS kernel V10.3.1 (Cortex-M4F port, heap_4)
├── scripts/
│   └── extra_flags.py          # FPU flags for the linker; no exceptions/RTTI for C++
├── test/                       # Unit tests (pio test)
└── Makefile                    # Shortcuts for the PlatformIO CLI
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
1. runs a radio self-test (`radio_hw_self_test()` in [`src/radio_hw.c`](src/radio_hw.c)),
2. configures the radio with **RadioLib 8.0.0** (`radio_init()` in [`src/radio.cpp`](src/radio.cpp)),
3. reads every setting back and compares it with [`include/radio_config.h`](include/radio_config.h)
   (`radio_verify_config()`).

None of this transmits. After that, the `comm` task puts the radio in receive
mode, and the `radiodemo` task **transmits** every 4 s: a 2 s unmodulated
carrier (diagnostic, easy to spot on a waterfall), then a beacon packet
`TUSAT OBC beacon #n`. It also echoes every packet it receives
(see [Sending and receiving](#sending-and-receiving)). To send beacons only,
set `DIAG_CARRIER_MS` to `0` in [`src/main.c`](src/main.c).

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

## 6. FreeRTOS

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

**Inside tasks:** use `vTaskDelay()` / `vTaskDelayUntil()` instead of
`HAL_Delay()`. `HAL_Delay()` keeps the CPU busy and blocks lower-priority tasks.

**RAM budget:** the build's `RAM:` line includes the whole 64 KB heap. To see
how much of it is really used, call `xPortGetMinimumEverFreeHeapSize()`. Stack
sizes are given in words (×4 bytes). To check how much of a stack is unused,
call `uxTaskGetStackHighWaterMark()`.

---

## 7. Debugging

The project is set up for on-chip debugging through the ST-Link:

- **VS Code:** press **F5**, or open **Run and Debug → PIO Debug**.
- **CLI:** `pio debug --interface=gdb`

PlatformIO creates `.vscode/launch.json` automatically.

---

## 8. Troubleshooting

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
| `[radio] SELF-TEST FAILED` | Code 4 (`RADIO_HW_ERR_VERSION`) with version `0x00`/`0xFF`: no SPI reply. Check radio power, NSS/SCK/MISO/MOSI wiring and that RST is high. Code 5 (`RADIO_HW_ERR_READBACK`): MOSI or NSS problem |
