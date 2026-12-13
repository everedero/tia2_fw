# make              firmware for the tia2
# make BOARD=remote same firmware on the remote's board, to test without the tia2
# make ECHO=1       test build: transmits its state (see ../test_remote)
# LOW_BATT=n        ADC threshold of the low battery warning, to test it
BOARD    ?= tia2
ECHO     ?= 0
LOW_BATT ?= 921
TOOLS ?= $(HOME)/Documents/tools
CROSS ?= $(TOOLS)/msp430-gcc-9.3.1.11_linux64/bin/msp430-elf-
INC   ?= $(TOOLS)/msp430-gcc-support-files/include

ifeq ($(filter $(BOARD),tia2 remote),)
$(error BOARD must be tia2 or remote)
endif
DEFS = -DBOARD_$(BOARD) -DECHO=$(ECHO) -DLOW_BATT=$(LOW_BATT)

fw.bin: fw.elf
	$(CROSS)objcopy -O ihex -R .bss -R .noinit -R .heap -R .stack $< fw.hex
	objcopy -I ihex -O binary --gap-fill 0xFF fw.hex $@
	@test $$(stat -c %s $@) -eq 8192 || { echo "$@ is not 8192 bytes"; rm $@; exit 1; }
	@echo "built for: $(DEFS)"

fw.elf: main.c logic.h ../common/cc2500.h ../common/commands.h Makefile .defs
	$(CROSS)gcc -mmcu=msp430g2452 -Os -Wall -Wextra $(DEFS) -I$(INC) -L$(INC) main.c -o $@
	$(CROSS)size $@

# Rebuild when the options change
.defs: FORCE
	@echo '$(DEFS)' | cmp -s - $@ || echo '$(DEFS)' > $@

test: test_logic.c logic.h ../common/commands.h
	gcc -Wall -Wextra test_logic.c -o test_logic && ./test_logic

clean:
	rm -f fw.elf fw.hex fw.bin test_logic .defs

.PHONY: test clean FORCE
