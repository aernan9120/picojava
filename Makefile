# Host (Linux) build of PicoJVM, used for development and tests.
# The device firmware is built with CMake + Pico SDK (see README.md).

CC      ?= gcc
CFLAGS  ?= -O2 -g -Wall -Wextra -Wno-unused-parameter -std=gnu11
BUILD   := build
JAVAC   ?= javac

VM_SRC  := $(wildcard src/vm/*.c)
HOST_SRC:= src/platform/host/platform_host.c src/platform/host/main_host.c src/platform/font_data.c
RT_SRC  := $(shell find runtime/src -name '*.java')

JC_SRC  := $(filter-out src/jc/jc_host.c,$(wildcard src/jc/*.c))

all: $(BUILD)/pjvm $(BUILD)/picocalc-rt.jar $(BUILD)/jc

$(BUILD)/rt.stamp: $(RT_SRC)
	rm -rf $(BUILD)/rt && mkdir -p $(BUILD)/rt
	$(JAVAC) -nowarn -Xlint:-options -source 8 -target 8 -encoding UTF-8 -bootclasspath $(BUILD)/rt -d $(BUILD)/rt $(RT_SRC)
	touch $@

$(BUILD)/rt_image.c $(BUILD)/picocalc-rt.jar: $(BUILD)/rt.stamp tools/mkrt.py
	python3 tools/mkrt.py $(BUILD)/rt $(BUILD)/rt_image.c $(BUILD)/picocalc-rt.jar

src/platform/font_data.c: tools/mkfont.py
	python3 tools/mkfont.py $@ /usr/share/consolefonts/Lat15-Terminus12x6.psf.gz /usr/share/consolefonts/Lat15-Terminus16.psf.gz

$(BUILD)/pjvm: $(VM_SRC) $(HOST_SRC) $(JC_SRC) src/ide/ide.c $(BUILD)/rt_image.c $(wildcard src/vm/*.h src/vm/*.inc src/platform/*.h src/jc/*.h src/ide/*.h)
	$(CC) $(CFLAGS) -o $@ $(VM_SRC) $(HOST_SRC) $(JC_SRC) src/ide/ide.c $(BUILD)/rt_image.c -lm

# on-device Java compiler, host build (for tests):  build/jc DIR
$(BUILD)/jc: $(JC_SRC) src/jc/jc_host.c src/jc/jc.h src/jc/jcint.h src/vm/rtimage.c src/platform/host/platform_host.c $(BUILD)/rt_image.c
	$(CC) $(CFLAGS) -o $@ $(JC_SRC) src/jc/jc_host.c src/vm/rtimage.c src/platform/host/platform_host.c $(BUILD)/rt_image.c -lm

# compile a user program against the PicoCalc runtime:  make app SRC=examples/Hello.java
app: $(BUILD)/picocalc-rt.jar
	mkdir -p $(BUILD)/apps
	$(JAVAC) -Xlint:-options -source 8 -target 8 -bootclasspath $(BUILD)/picocalc-rt.jar -d $(BUILD)/apps $(SRC)

test: all
	./tests/run_tests.sh

clean:
	rm -rf $(BUILD)

.PHONY: all app test clean
