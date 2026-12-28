# Сборка без STM32CubeIDE — те же флаги, что в макефайлах Debug/ и Release/, которые генерирует среда.
#
#   make                         — прошивка в build/ (ConverPlusAdapter.elf, .bin, .hex, .map, размер)
#   make OPT=-O0                 — как конфигурация Debug среды (по умолчанию -Os, как Release)
#   make TOOLCHAIN=/путь/к/bin/arm-none-eabi-
#   make clean
#
# Нужен arm-none-eabi-gcc с newlib-nano (specs nano.specs в поставке «GNU Tools for STM32» и в пакетах
# arm-none-eabi-gcc Arch/Homebrew; в gcc-arm-none-eabi Debian/Ubuntu nano.specs ставится отдельно).

TOOLCHAIN ?= arm-none-eabi-
CC      := $(TOOLCHAIN)gcc
OBJCOPY := $(TOOLCHAIN)objcopy
SIZE    := $(TOOLCHAIN)size
OPT     ?= -Os

TARGET   := ConverPlusAdapter
LDSCRIPT := STM32F407VETX_FLASH.ld
BUILD    := build/$(patsubst -%,%,$(OPT))

CPU     := -mcpu=cortex-m4 -mthumb
FLOAT   := -mfpu=fpv4-sp-d16 -mfloat-abi=hard
SPECS   := --specs=nano.specs
DEFS    := -DUSE_HAL_DRIVER -DSTM32F407xx
INCLUDES := -ICore/Inc \
            -IDrivers/STM32F4xx_HAL_Driver/Inc \
            -IDrivers/STM32F4xx_HAL_Driver/Inc/Legacy \
            -IDrivers/CMSIS/Device/ST/STM32F4xx/Include \
            -IDrivers/CMSIS/Include \
            -IMiddlewares/ST/STM32_USB_Device_Library/Core/Inc \
            -IMiddlewares/ST/STM32_USB_Device_Library/Class/CDC/Inc \
            -IUSB_DEVICE/App -IUSB_DEVICE/Target
CFLAGS  := $(CPU) $(FLOAT) $(SPECS) -std=gnu11 $(OPT) $(DEFS) $(INCLUDES) \
           -ffunction-sections -fdata-sections -Wall -MMD -MP
LDFLAGS := $(CPU) $(FLOAT) $(SPECS) --specs=nosys.specs -T$(LDSCRIPT) -Wl,-Map=$(BUILD)/$(TARGET).map \
           -Wl,--gc-sections -static -Wl,--start-group -lc -lm -Wl,--end-group

C_SOURCES := $(wildcard Core/Src/*.c) \
             $(wildcard Drivers/STM32F4xx_HAL_Driver/Src/*.c) \
             $(wildcard Middlewares/ST/STM32_USB_Device_Library/Core/Src/*.c) \
             $(wildcard Middlewares/ST/STM32_USB_Device_Library/Class/CDC/Src/*.c) \
             $(wildcard USB_DEVICE/App/*.c USB_DEVICE/Target/*.c)
ASM_SOURCES := $(wildcard Core/Startup/*.s)

OBJECTS := $(addprefix $(BUILD)/,$(C_SOURCES:.c=.o)) $(addprefix $(BUILD)/,$(ASM_SOURCES:.s=.o))
DEPS    := $(OBJECTS:.o=.d)

.PHONY: all clean size

all: $(BUILD)/$(TARGET).bin $(BUILD)/$(TARGET).hex size

$(BUILD)/$(TARGET).elf: $(OBJECTS) $(LDSCRIPT) Makefile
	@mkdir -p $(dir $@)
	$(CC) $(OBJECTS) $(LDFLAGS) -o $@

$(BUILD)/$(TARGET).bin: $(BUILD)/$(TARGET).elf
	$(OBJCOPY) -O binary $< $@

$(BUILD)/$(TARGET).hex: $(BUILD)/$(TARGET).elf
	$(OBJCOPY) -O ihex $< $@

size: $(BUILD)/$(TARGET).elf
	$(SIZE) $<

$(BUILD)/%.o: %.c Makefile
	@mkdir -p $(dir $@)
	$(CC) $< $(CFLAGS) -c -o $@

$(BUILD)/%.o: %.s Makefile
	@mkdir -p $(dir $@)
	$(CC) $(CPU) $(FLOAT) -x assembler-with-cpp -c $< -o $@

clean:
	rm -rf build

-include $(DEPS)
