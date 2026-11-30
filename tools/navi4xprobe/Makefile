# Navi4xProbe.kext - read-only RDNA4 identification kext (x86_64, macOS 11+ ABI).
#   make MKSDK=/path/to/MacKernelSDK
PRODUCT := Navi4xProbe
ARCH    := x86_64
DEPLOY  := 11.0
SDK     := $(shell xcrun --sdk macosx --show-sdk-path)
MKSDK   ?= ../MacKernelSDK
BUILD   := build
KEXT    := $(BUILD)/$(PRODUCT).kext
EXEC    := $(KEXT)/Contents/MacOS/$(PRODUCT)
COMMON  := -arch $(ARCH) -target $(ARCH)-apple-macos$(DEPLOY) -isysroot $(SDK) -I$(MKSDK)/Headers -Isrc -mmacosx-version-min=$(DEPLOY) \
  -DKERNEL -DKERNEL_PRIVATE -DDRIVER_PRIVATE -DAPPLE -DNeXT -D_FORTIFY_SOURCE=0 -nostdinc -fno-builtin -fno-common \
  -fno-stack-protector -mkernel -fapple-kext -Wall -Wextra -Wno-unused-parameter -Os -g
CXXFLAGS := $(COMMON) -std=c++17 -fno-exceptions -fno-rtti -fcheck-new -fno-c++-static-destructors
LDFLAGS  := -arch $(ARCH) -target $(ARCH)-apple-macos$(DEPLOY) -isysroot $(SDK) -nostdlib -Xlinker -kext \
  -L$(MKSDK)/Library/x86_64 -L$(MKSDK)/Library/universal -lkmodc++ -lkmod -Wl,-no_deduplicate
OBJS := $(BUILD)/Navi4xProbe.o $(BUILD)/ipdiscovery.o
all: $(KEXT)
$(BUILD)/%.o: src/%.cpp src/ipdiscovery.hpp
	@mkdir -p $(BUILD)
	clang++ $(CXXFLAGS) -c $< -o $@
$(BUILD)/kmod_info.o: src/kmod_info.c
	@mkdir -p $(BUILD)
	clang $(COMMON) -c $< -o $@
$(KEXT): $(OBJS) $(BUILD)/kmod_info.o Info.plist
	@mkdir -p $(KEXT)/Contents/MacOS
	clang++ $(OBJS) -lkmodc++ $(BUILD)/kmod_info.o -lkmod $(filter-out -lkmodc++ -lkmod,$(LDFLAGS)) -o $(EXEC)
	cp Info.plist $(KEXT)/Contents/Info.plist
	codesign -f -s - $(KEXT)
clean:
	rm -rf $(BUILD)
.PHONY: all clean
