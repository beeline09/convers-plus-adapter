# 03. Сборка, размеры, прошивка платы

## Два способа

* **STM32CubeIDE — основной способ** (решение автора, 28.12.2026: «это проект для STM32 CubeIDE и он должен без
  проблем собираться в нем»): File → Import → Existing Projects into Workspace → каталог проекта → Project → Build
  Project. Среда сама генерирует `Debug/` и `Release/` (макефайлы с абсолютными путями — в git их нет, `.gitignore`
  их исключает) и сама подхватывает новые файлы в `Core/`, `Drivers/`, `Middlewares/`, `USB_DEVICE/` — это записи
  источников в `.cproject`; `fw-sim/` и `docs/` в сборку среды не попадают. Конфигурация Debug — `-O0 -g3 -DDEBUG`,
  Release — `-Os`.
* **`make` в корне** — дополнение для машины без среды (тот же набор флагов): `build/<OPT>/ConverPlusAdapter.{elf,bin,hex,map}`.
  Собранное им ничего не говорит о сборке средой — её проверяют отдельно, командой ниже.

Флаги общие: `-mcpu=cortex-m4 -mthumb -mfpu=fpv4-sp-d16 -mfloat-abi=hard --specs=nano.specs -std=gnu11
-DUSE_HAL_DRIVER -DSTM32F407xx -ffunction-sections -fdata-sections -Wall`; линкер: `--specs=nosys.specs
-T STM32F407VETX_FLASH.ld -Wl,--gc-sections -static -lc -lm`.

Источники: `Core/Src/*.c`, `Core/Startup/startup_stm32f407vetx.s`, `Drivers/STM32F4xx_HAL_Driver/Src/*.c`,
`Middlewares/ST/STM32_USB_Device_Library/{Core,Class/CDC}/Src/*.c`, `USB_DEVICE/{App,Target}/*.c`.

## Сборка самой средой без открытия окна (проверено 28.12.2026)

Свежий клон с GitHub импортируется в пустое рабочее пространство и собирается обеими конфигурациями:

```
/Applications/STM32CubeIDE.app/Contents/MacOS/STM32CubeIDE --launcher.suppressErrors -nosplash \
  -application org.eclipse.cdt.managedbuilder.core.headlessbuild -data /tmp/ide-ws \
  -import /path/to/convers-plus-adapter -cleanBuild ConverPlusAdapter/Debug
# затем, с тем же -data и без -import: … -cleanBuild ConverPlusAdapter/Release
```

Результат: Debug — 0 ошибок, text 54 160 + data 480, bss 17 368; Release — 0 ошибок, text 28 872 + data 472, bss 17 360.
Предупреждения и их происхождение:

* `aux_worker.c`: неиспользуемые `arr01…arr04` — эксперименты автора с закомментированными `sendToCan1`; не трогать.
* `codetable.c:25`: `0xEFBD89` в `uint16_t` — таблица автора.
* линкер GNU ld 13.3: «LOAD segment with RWX permissions» — стандартный скрипт CubeMX и новая проверка ld; на код
  не влияет (при желании гасится флагом `-Wl,--no-warn-rwx-segments`).
* `reverse_channel.c`: `implicit declaration of function 'absolute'` — было из-за отсутствующего `#include "defs.h"`
  (28.12.2026 исправлено).

**Генерация кода из `.ioc` (CubeMX).** Вся логика адаптера лежит внутри секций `USER CODE BEGIN … END` (сверено
сравнением с первым коммитом по каждой изменённой строке сгенерированных файлов); вне секций менялось только то, что
соответствует текущему `.ioc` — код, какой даёт генерация из него: ADC1 убран (в `.ioc` его нет с 23.12.2026, в
`stm32f4xx_hal_conf.h` модуль закомментирован), у CAN1/CAN2 включён `AutoBusOff`, у PA3 (USART2_RX) — подтяжка, — и один
комментарий в шапке `CDC_Transmit_FS` (`usbd_cdc_if.c`). `.mxproject` ещё перечисляет файлы HAL ADC — при следующей
генерации он перепишется, на сборку не влияет. Новые файлы адаптера (`link_v2.c`, `reverse_channel.c`,
`message_parser.c`, `*_worker.c`) среда не генерирует — при повторной генерации они остаются, но в `.ioc` их нет.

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
* `Makefile` кладёт продукты в `build/` — каталог в `.gitignore`.

## Прошивка платы

`.bin` по адресу `0x08000000` через ST-Link (STM32CubeProgrammer: `STM32_Programmer_CLI -c port=SWD -w build/Os/ConverPlusAdapter.bin 0x08000000 -rst`)
или `.hex` из среды. На этой машине плата к компьютеру не подключалась — способ прошивки описан по документации
инструмента, а не проверен прогоном.

## Размер по компонентам

`python3 fw-sim/tools/mapsize.py build/Os/ConverPlusAdapter.map` — Flash и ОЗУ по объектным файлам.
