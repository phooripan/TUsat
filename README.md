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
│   └── stm32f4xx_hal_conf.h    # HAL modules enabled (SPI, I2C, CAN, TIM ...)
├── src/
│   ├── main.c                  # Clock setup, GPIO, UART, FreeRTOS tasks
│   ├── stm32f4xx_hal_msp.c     # Pin / clock setup for each peripheral
│   └── stm32f4xx_it.c          # Interrupt handlers (SysTick, faults)
├── lib/
│   └── FreeRTOS/               # FreeRTOS kernel V10.3.1 (Cortex-M4F port, heap_4)
├── scripts/
│   └── fpu_link_flags.py       # Passes the hardware-FPU flags to the linker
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

Expected output after reset:

```
Hello, World from STM32F429ZI!
SYSCLK = 168 MHz, FreeRTOS V10.3.1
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
| `BOARD_USE_HSE` | `0` (internal 16 MHz HSI) | An external crystal is fitted. Set it to `1` and set `HSE_VALUE` in `stm32f4xx_hal_conf.h` (whole MHz, 4–26 MHz) |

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
| Program stops in `Error_Handler()` | Usually a clock setup failure. With `BOARD_USE_HSE 1`, check the crystal. |
