# make jj3 lifts Jazz Jackrabbit 3 once, builds it and starts it; make help lists the rest.
TARGET ?= ubuntu
-include local.mk
# The game's folder, with Maps, Music, System and Textures in it.
GAME ?= games/jj3
GEN := gen-jj3
BUILD := build-jj3/$(TARGET)
.DEFAULT_GOAL := help
.PHONY: help jj3 jj3-opengl jj3-fix-splashes decompile build targets levels opengl-test mmx-test clean distclean

help:
	@echo "make jj3 [GAME=DIR]      lift your copy into $(GEN)/ once, build $(BUILD)/jj3 and start it"
	@echo "make jj3-opengl          the same, drawn with OpenGL on the graphics card"
	@echo "make jj3-fix-splashes    the same as jj3, with water splashes that go away; ARGS=--opengl for OpenGL too"
	@echo "make jj3 TARGET=NAME     build for another machine, packaged in build-jj3/NAME/package/:"
	@echo "                         ubuntu raspberrypi windows macos switch webos wasm"
	@echo "make targets             build every target and compare each one that runs here with Ubuntu"
	@echo "make levels              play four levels from start to exit on Ubuntu, Windows (Wine) and in Chrome, and compare"
	@echo "make opengl-test         compare OpenGL ES and WebGL with desktop OpenGL (after building ubuntu and wasm)"
	@echo "make mmx-test            compare the vector code with pcrecomp's MMX (after building ubuntu)"
	@echo "make decompile           lift it again"
	@echo "make build               build only"
	@echo "make clean | distclean   remove the build | also the lifted code and work/"

decompile:
	scripts/decompile.sh "$(GAME)"

$(GEN)/include/program.h:
	scripts/decompile.sh "$(GAME)"

build: $(GEN)/include/program.h
	GEN_DIR=$(CURDIR)/$(GEN) BUILD_DIR=$(CURDIR)/$(BUILD) scripts/recompile.sh $(TARGET)

jj3: build
	$(if $(filter ubuntu,$(TARGET)),$(BUILD)/jj3 $(ARGS) "$(GAME)")

jj3-opengl: build
	$(BUILD)/jj3 --opengl $(ARGS) "$(GAME)"

jj3-fix-splashes: build
	$(BUILD)/jj3 --fix-splashes $(ARGS) "$(GAME)"

targets:
	for t in ubuntu raspberrypi windows macos switch webos wasm; do $(MAKE) --no-print-directory build TARGET=$$t || exit 1; done
	python3 tests/test_targets.py "$(GAME)"

levels:
	for t in ubuntu windows wasm; do $(MAKE) --no-print-directory build TARGET=$$t || exit 1; done
	python3 tests/test_targets.py "$(GAME)" --levels windows wasm
	python3 tests/test_targets.py "$(GAME)" --basement windows wasm

opengl-test:
	python3 tests/test_opengl.py "$(GAME)"

mmx-test:
	$(MAKE) -C $(BUILD) mmx-test && $(BUILD)/mmx-test

clean:
	rm -rf build-jj3

distclean: clean
	rm -rf $(GEN) work
