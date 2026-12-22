VERYL ?= veryl

SERICON_SRC     := ../sericon/controller_rev1/src
SERICON_F       := $(SERICON_SRC)/controller.f
SERICON         := obj_dir/sericon/sericon
SERICON_EMU_SRC := rtl/sericon.vlt rtl/sericon_stubs.sv ../cpu/simple_timer.sv

# USB ホスト回路は rtl/sericon_stubs.sv の代替部品を使うので除く。（grep -v: マッチしない行を選択）
# controller.f の生成後に評価する必要があるため、:= ではなく = で定義する。（= は変数使用時に評価）
SERICON_SV = $(shell grep -v -e /usb_host.sv -e /usb_bus.sv $(SERICON_F))

.PHONY: all
all: $(SERICON)

$(SERICON_F): $(wildcard $(SERICON_SRC)/veryl/*.veryl) $(SERICON_SRC)/Veryl.toml
	cd $(SERICON_SRC) && $(VERYL) build
	touch $@

$(SERICON): $(SERICON_F) $(SERICON_EMU_SRC) sericon.h sericon.cpp sericon_main.cpp Makefile
	mkdir -p $(@D)
	verilator \
		-Wno-fatal -Wno-lint -Wno-style \
		-O3 --x-assign fast --x-initial fast \
		--cc --exe --build -j 0 \
		--top-module controller_top --prefix Vsericon \
		--Mdir $(@D) -o $(@F) \
		-CFLAGS "-std=c++17 -O2 -DVL_USER_WARN -I$(CURDIR)" \
		$(SERICON_SV) \
		$(SERICON_EMU_SRC) $(abspath sericon.cpp sericon_main.cpp)

.PHONY: test
test: $(SERICON)
	python3 test_sericon.py

.PHONY: clean
clean:
	rm -rf obj_dir
