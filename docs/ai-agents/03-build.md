# 03. Сборка, размеры, прошивка платы

## Два способа

* **STM32CubeIDE**: проект `ConverPlusAdapter.ioc`; среда генерирует `Debug/` и `Release/` (макефайлы с абсолютными
  путями — в git их нет, `.gitignore` их исключает). Конфигурация Debug — `-O0 -g3 -DDEBUG`, Release — `-Os`.
* **`make` в корне** (тот же набор флагов, без среды): `build/<OPT>/ConverPlusAdapter.{elf,bin,hex,map}`.

Флаги общие: `-mcpu=cortex-m4 -mthumb -mfpu=fpv4-sp-d16 -mfloat-abi=hard --specs=nano.specs -std=gnu11
-DUSE_HAL_DRIVER -DSTM32F407xx -ffunction-sections -fdata-sections -Wall`; линкер: `--specs=nosys.specs
-T STM32F407VETX_FLASH.ld -Wl,--gc-sections -static -lc -lm`.

Источники: `Core/Src/*.c`, `Core/Startup/startup_stm32f407vetx.s`, `Drivers/STM32F4xx_HAL_Driver/Src/*.c`,
`Middlewares/ST/STM32_USB_Device_Library/{Core,Class/CDC}/Src/*.c`, `USB_DEVICE/{App,Target}/*.c`.

## Тулчейны, на которых проверено (28.12.2026)

| тулчейн | где на Mac автора | `-Os`: text + data (Flash), bss (ОЗУ) |
|---|---|---|
| GNU Tools for STM32 13.3.rel1 | внутри STM32CubeIDE: `…/plugins/com.st.stm32cube.ide.mcu.externaltools.gnu-tools-for-stm32.13.3.rel1.*/tools/bin` | 28 888 + 472, 17 376 |
| arm-none-eabi-gcc 9-2019-q4 (adafruit) | `~/Library/Arduino15/packages/adafruit/tools/arm-none-eabi-gcc/9-2019q4/bin` | 29 236 + 472, 17 400 |
| arm-none-eabi-gcc 15.2 (Homebrew) | `/opt/homebrew/bin` | **не годится**: нет `nano.specs` (сборка падает на `--specs=nano.specs`) |

Сборка средой отличается от `make` на десятки байт (среда добавляет `-g3 -DDEBUG -fstack-usage`).
До удаления текстового протокола (27.12.2026) Flash был 58 547 байт; стало ≈29,7 КБ.

## Ограничения

* Планируемый MCU — **STM32F105**: 64 КБ Flash, 64 КБ ОЗУ. Сейчас 29,7 КБ / 17 КБ — влезает с запасом; буферы
  под F105 не урезать.
* `Makefile` кладётпродукты в `build/` — каталог в `.gitignore`.

## Прошивка платы

`.bin` по адресу `0x08000000` через ST-Link (STM32CubeProgrammer: `STM32_Programmer_CLI -c port=SWD -w build/Os/ConverPlusAdapter.bin 0x08000000 -rst`)
или `.hex` из среды. На этой машине плата к компьютеру не подключалась — способ прошивки описан по документации
инструмента, а не проверен прогоном.

## Размер по компонентам

`python3 fw-sim/tools/mapsize.py build/Os/ConverPlusAdapter.map` — Flash и ОЗУ по объектным файлам.
