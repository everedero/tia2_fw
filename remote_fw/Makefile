TOOLS ?= $(HOME)/Documents/tools
CROSS ?= $(TOOLS)/msp430-gcc-9.3.1.11_linux64/bin/msp430-elf-
INC   ?= $(TOOLS)/msp430-gcc-support-files/include

fw.bin: fw.elf
	$(CROSS)objcopy -O ihex -R .bss -R .noinit -R .heap -R .stack $< fw.hex
	objcopy -I ihex -O binary --gap-fill 0xFF fw.hex $@
	@test $$(stat -c %s $@) -eq 8192 || { echo "$@ is not 8192 bytes"; rm $@; exit 1; }

fw.elf: main.c logic.h ../common/cc2500.h ../common/commands.h Makefile
	$(CROSS)gcc -mmcu=msp430g2452 -Os -Wall -Wextra -I$(INC) -L$(INC) main.c -o $@
	$(CROSS)size $@

test: test_logic.c logic.h ../common/commands.h
	gcc -Wall -Wextra test_logic.c -o test_logic && ./test_logic

clean:
	rm -f fw.elf fw.hex fw.bin test_logic

.PHONY: test clean
