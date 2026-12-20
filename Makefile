# make jj3 lifts Jazz Jackrabbit 3 once, builds it and starts it; make help lists the rest.
TARGET ?= ubuntu
-include local.mk
# The game's folder, with Maps, Music, System and Textures in it.
GAME ?= games/jj3
GEN := gen-jj3
BUILD := build-jj3/$(TARGET)
.DEFAULT_GOAL := help
.PHONY: help jj3 decompile build clean distclean

help:
	@echo "make jj3 [GAME=DIR]      lift your copy into $(GEN)/ once, build $(BUILD)/jj3 and start it"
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
	$(BUILD)/jj3 $(ARGS) "$(GAME)"

clean:
	rm -rf build-jj3

distclean: clean
	rm -rf $(GEN) work
