# ==============================================================================
# OmniPy STM32F429 End-User Starter SDK Makefile
# ==============================================================================
# Build targets:
#   make            Build bin/$(OUTPUT).elf, .bin, .hex, .lss, .sym
#   make flash      Erase, program via Port 15554 JTAG, CRC-verify & halt at reset
#   make run        Erase, program via Port 15554 JTAG, CRC-verify & run immediately
#   make debug      Open interactive JTAG debugger (step, breakpoints, regs, UART6)
#   make uart       Stream live Debug6 UART (USART6) output
#   make restore    Restore factory 105C firmware on the emulator
#   make clean      Remove build outputs (bin/)
# ==============================================================================

OUTDIR  = bin
OUTPUT  = user_app
TARGET  = $(OUTPUT)

include config.inc
include config.src

CC      = $(TOOLCHAIN)-gcc
OBJCOPY = $(TOOLCHAIN)-objcopy
OBJDUMP = $(TOOLCHAIN)-objdump
SIZE    = $(TOOLCHAIN)-size
NM      = $(TOOLCHAIN)-nm

ALLSRCBASE  = $(notdir $(basename $(SRC)))
ALLASMSBASE = $(notdir $(basename $(ASM_SRC)))

ALLOBJ  = $(addprefix $(OUTDIR)/, $(addsuffix .o, $(ALLSRCBASE)))
ALLOBJ += $(addprefix $(OUTDIR)/, $(addsuffix .o, $(ALLASMSBASE)))

# Resolve JTAG programmer CLI:
#   1. Self-built native C++ CLI in ../tools/bin/stm32_remote_jtag
#   2. Parent repo binary (when building inside full tree)
#   3. Bundled standalone Python 3 CLI (zero-build fallback)
ifneq ($(wildcard ../tools/bin/stm32_remote_jtag),)
  JTAG_CLI ?= ../tools/bin/stm32_remote_jtag
else ifneq ($(wildcard ../../bin/stm32_remote_jtag),)
  JTAG_CLI ?= ../../bin/stm32_remote_jtag
else ifneq ($(wildcard ../bin/stm32_remote_jtag),)
  JTAG_CLI ?= ../bin/stm32_remote_jtag
else
  JTAG_CLI ?= python3 tools/stm32_remote_jtag.py
endif

JTAG_INI  ?= emulator.ini
JTAG_ARGS  = --ini $(JTAG_INI) $(if $(JTAG_HOST),--host $(JTAG_HOST)) $(if $(JTAG_PORT),--port $(JTAG_PORT))

all: createdirs $(ALLOBJ) $(OUTPUT)

$(OUTPUT): $(ALLOBJ) $(LINKERFILE)
	@echo "Linking $(OUTDIR)/$(OUTPUT).elf ..."
	$(CC) $(ALLOBJ) $(LDFLAGS) -Wl,-Map=$(OUTDIR)/$(OUTPUT).map -T $(LINKERFILE) -o $(OUTDIR)/$(OUTPUT).elf
	$(OBJCOPY) -O ihex   $(OUTDIR)/$(OUTPUT).elf $(OUTDIR)/$(OUTPUT).hex
	$(OBJCOPY) -O binary -R .comment $(OUTDIR)/$(OUTPUT).elf $(OUTDIR)/$(OUTPUT).bin
	$(OBJDUMP) -h -S -z  $(OUTDIR)/$(OUTPUT).elf > $(OUTDIR)/$(OUTPUT).lss
	$(NM) -n             $(OUTDIR)/$(OUTPUT).elf > $(OUTDIR)/$(OUTPUT).sym
	@$(SIZE) $(OUTDIR)/$(OUTPUT).elf
	@echo ""
	@echo "=== Key Breakpoint & Watch Symbols ==="
	@$(NM) -n $(OUTDIR)/$(OUTPUT).elf | grep -E " (Reset_Handler|main|demo_blink_once|g_blink_count)$$" | \
		awk '{printf "  %-22s 0x%s\n", $$3, $$1}'
	@echo ""

define COMPILE_C_TEMPLATE
$(OUTDIR)/$(notdir $(basename $(1))).o : $(1) | createdirs
	@echo "Compiling $(1)"
	$(CC) $(CFLAGS) $(INCLUDE_DIR) -MMD -MP -MF $(OUTDIR)/$(notdir $(basename $(1))).d -c "$$<" -o "$$@"
endef
$(foreach src, $(SRC), $(eval $(call COMPILE_C_TEMPLATE, $(src))))

define ASSEMBLE_TEMPLATE
$(OUTDIR)/$(notdir $(basename $(1))).o : $(1) | createdirs
	@echo "Assembling $(1)"
	$(CC) $(ASFLAGS) $(INCLUDE_DIR) -c "$$<" -o "$$@"
endef
$(foreach src, $(ASM_SRC), $(eval $(call ASSEMBLE_TEMPLATE, $(src))))

createdirs:
	@mkdir -p $(OUTDIR)

jtag_program: run

flash: all
	$(JTAG_CLI) $(JTAG_ARGS) flash $(OUTDIR)/$(OUTPUT).bin --addr 0x08000000 --reset-halt

jtag_halt: flash

run: all
	$(JTAG_CLI) $(JTAG_ARGS) flash $(OUTDIR)/$(OUTPUT).bin --addr 0x08000000 --reset

debug: all
	$(JTAG_CLI) $(JTAG_ARGS) debug

uart:
	$(JTAG_CLI) $(JTAG_ARGS) uart --history --follow

restore:
	$(JTAG_CLI) $(JTAG_ARGS) restore

clean:
	rm -rf $(OUTDIR)

-include $(wildcard $(OUTDIR)/*.d)

.PHONY: all createdirs jtag_program jtag_halt flash run debug uart restore clean
