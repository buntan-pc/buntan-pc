VERYL ?= veryl

SERICON_SRC     := ../sericon/controller_rev1/src
SERICON_F       := $(SERICON_SRC)/controller.f
SERICON         := obj_dir/sericon/sericon
SERICON_EMU_SRC := rtl/sericon.vlt rtl/sericon_stubs.sv ../cpu/simple_timer.sv

# USB ホスト回路は rtl/sericon_stubs.sv の代替部品を使うので除く。（grep -v: マッチしない行を選択）
# controller.f の生成後に評価する必要があるため、:= ではなく = で定義する。（= は変数使用時に評価）
SERICON_SV = $(shell grep -v -e /usb_host.sv -e /usb_bus.sv $(SERICON_F))

BOARD_SRC := ../board/pc_rev2/fpga
BUNTANPC  := obj_dir/buntanpc/buntanpc
BOARD_SV  := $(BOARD_SRC)/src/main.sv $(addprefix ../cpu/, \
	mcu_rev2.sv cpu.sv mem.sv pmem_sim.sv alu.sv stack.sv signals.sv \
	signalizer.sv decoder.sv cdtimer.sv uart.sv uart_mux.sv adc_rev2.sv \
	simple_timer.sv spi.sv i2c.sv) \
	rtl/board.vlt rtl/board_stubs.sv

# 変更の検出は make に任せる。Verilator 独自の検出によるビルドの省略は、
# ライブラリの更新を見落としたり、ターゲットの日時が古いまま残ったりするので、--no-skip-identical で無効にする。
VERILATOR_FLAGS := \
	-Wno-fatal -Wno-lint -Wno-style \
	-O3 --x-assign fast --x-initial fast \
	--cc --exe --build -j 0 --no-skip-identical

GUI      := obj_dir/gui/buntanpc-gui
FONT_TXT := $(SERICON_SRC)/hankaku.txt
MAKEFONT := ../sericon/controller_rev1/makefont.py

TEST_CPU := obj_dir/cpu/test_cpu
CPU_SV   := $(addprefix ../cpu/, cpu.sv alu.sv stack.sv signals.sv signalizer.sv decoder.sv)

.PHONY: all
all: $(SERICON) $(BUNTANPC) dos

$(SERICON_F): $(wildcard $(SERICON_SRC)/veryl/*.veryl) $(SERICON_SRC)/Veryl.toml
	cd $(SERICON_SRC) && $(VERYL) build
	touch $@

$(SERICON): $(SERICON_F) $(SERICON_EMU_SRC) sericon.h sericon.cpp sericon_main.cpp Makefile
	mkdir -p $(@D)
	verilator \
		$(VERILATOR_FLAGS) \
		--top-module controller_top --prefix Vsericon \
		--Mdir $(@D) -o $(@F) \
		-CFLAGS "-std=c++17 -O2 -DVL_USER_WARN -I$(CURDIR)" \
		$(SERICON_SV) \
		$(SERICON_EMU_SRC) $(abspath sericon.cpp sericon_main.cpp)

# sericon は、$(SERICON) のビルドで作られたライブラリとオブジェクトを使う。
# main.sv の `include は $(BOARD_SRC) を起点とする。
$(BUNTANPC): $(SERICON) $(BOARD_SV) ../cpu/common.sv board.h board.cpp cpu.h fast_board.h fast_board.cpp uart_line.h speaker.h system.h system.cpp sericon.h sdcard.h sdcard.cpp buntanpc_main.cpp Makefile
	mkdir -p $(@D)
	verilator \
		$(VERILATOR_FLAGS) \
		--top-module main --prefix Vboard \
		-I$(BOARD_SRC) -I../cpu \
		--Mdir $(@D) -o $(@F) \
		-CFLAGS "-std=c++17 -O2 -DVL_USER_WARN -I$(CURDIR)" \
		$(BOARD_SV) \
		$(abspath board.cpp fast_board.cpp system.cpp sdcard.cpp buntanpc_main.cpp) \
		$(abspath $(addprefix $(dir $(SERICON)), sericon.o Vsericon__ALL.a))

# GUI 版は SDL2 を必要とするので、all には含めない
.PHONY: gui
gui: $(GUI) dos

obj_dir/gui/font.inc: $(FONT_TXT) $(MAKEFONT) Makefile
	mkdir -p $(@D)
	$(MAKEFONT) -o $(@D)/font.hex $<
	sed 's/.*/0x&,/' $(@D)/font.hex > $@

# コアは、$(BUNTANPC) と $(SERICON) のビルドで作られたライブラリとオブジェクトを使う。
$(GUI): $(BUNTANPC) gui_main.cpp obj_dir/gui/font.inc system.h sericon.h speaker.h board.h sdcard.h Makefile
	@pkg-config --exists sdl2 || { \
		echo "error: GUI 版のビルドには SDL2 が必要です（Ubuntu では sudo apt install libsdl2-dev）" >&2; exit 1; }
	$(CXX) -std=c++17 -O2 -I$(@D) $$(pkg-config --cflags sdl2) -o $@ gui_main.cpp \
		$(addprefix $(dir $(BUNTANPC)), board.o fast_board.o system.o sdcard.o verilated*.o Vboard__ALL.a) \
		$(addprefix $(dir $(SERICON)), sericon.o Vsericon__ALL.a) \
		$$(pkg-config --libs sdl2) -pthread -latomic

$(TEST_CPU): $(CPU_SV) ../cpu/common.sv rtl/cpu.vlt cpu.h test_cpu.cpp Makefile
	mkdir -p $(@D)
	verilator \
		$(VERILATOR_FLAGS) \
		--top-module cpu --prefix Vcpu \
		-I../cpu \
		--Mdir $(@D) -o $(@F) \
		-CFLAGS "-std=c++17 -O2 -I$(CURDIR)" \
		$(CPU_SV) rtl/cpu.vlt $(abspath test_cpu.cpp)

.PHONY: dos
dos:
	$(MAKE) -C ../ucc
	$(MAKE) -C ../uas
	$(MAKE) -C ../dos dos.s dos.pmem.hex dos.dmem.hex
	$(MAKE) -C ../dos/apps edit.exe

.PHONY: test
test: $(SERICON) $(BUNTANPC) $(TEST_CPU) dos
	$(TEST_CPU)
	python3 test_sericon.py
	python3 test_buntanpc.py

.PHONY: clean
clean:
	rm -rf obj_dir
