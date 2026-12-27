# ScrapMechanic on Recomp-Framework (framework/, target win64): a 64-bit Windows game recompiled to native arm64 macOS.
#   make gen           translate orig.exe -> gen/*.c
#   make -j8 build     build build/boot
#   make package       build/ScrapMechanic.app
#   make runtime       compile the framework's runtime and src/ without the game (a quick check)
FW        = framework
D3D11_BACKEND = dxmt
RECOMP_AVX = 1
# Optimized native build with two large translation units compiled separately.
OPT ?= -O1
GEN_CFLAGS = $(OPT) -g0 $(TARGET_FLAGS) $(GEN_WARN) -I$(W64)/runtime
BUILD     = build
GAME_EXE  = orig.exe
APP_NAME  = ScrapMechanic
APP_DISPLAY = ScrapMechanic
BUNDLE_ID = local.scrapmechanic.recomp
GAME_SRC  = $(sort $(wildcard src/*.c))
NATIVE    = native.txt
PATCHES   = patches.txt
# the game's DLLs that are translated with it: written by `recomp modules`
-include modules.mk
LUAJIT_ROOT ?= /opt/homebrew
EXTRA_LIBS += $(LUAJIT_ROOT)/lib/libluajit-5.1.a
include $(FW)/win64/win64.mk

build: $(BUILD)/boot
package: app
.PHONY: build package

# DXMT supplies D3DReflect. Keep the game's shader compiler for compilation and decompression.
$(BUILD)/gen_d3dcompiler_47/tables.o: GEN_CFLAGS += -DI_d3dcompiler_47_dll_D3DReflect=SM_DLL_D3DReflect

# Supply data symbols the C++ standard library exposes to inline facets.
$(BUILD)/fw/rt.o: CFLAGS += -Drt_data_import=sm_data_import
$(BUILD)/fw/rt.o: src/sm_data.c

# These three imports receive __std_type_info_data, one word into TypeDescriptor.
# Leave the framework's internal dynamic_cast descriptor handling unchanged.
$(BUILD)/fw/vcruntime.o: CFLAGS += -DI_vcruntime140_dll___std_type_info_compare=sm_descriptor_compare \
    -DI_vcruntime140_dll___std_type_info_name=sm_descriptor_name \
    -DI_vcruntime140_dll___std_type_info_hash=sm_descriptor_hash
$(BUILD)/fw/vcruntime.o: src/sm_rtti.c
$(BUILD)/fw/handles.o: CFLAGS += -include src/sm_wait_profile.h
$(BUILD)/fw/handles.o: src/sm_wait_profile.h
-include debug.mk

# Only collect buffer dimensions, usage flags and frame counters in this diagnostic build.
BRIDGE_HEADER = $(BUILD)/fw/optional/d3d11_thunks.h
$(BUILD)/fw/optional/sm-target-trace: $(BRIDGE_HEADER) scripts/trace_targets.py scripts/fullscreen.inc
	$(PYTHON) scripts/trace_targets.py $(BRIDGE_HEADER)
	touch $@
$(BUILD)/fw/optional/d3d11_dxmt.o: $(BUILD)/fw/optional/sm-target-trace

$(BUILD)/fw/boot.o: CFLAGS += -Dwin32_init=sm_win32_init
$(BUILD)/fw/boot.o: src/sm_cwd.c

# Only the shader compiler resolves cabinet's three read callbacks.
$(BUILD)/gen_d3dcompiler_47/%.o: GEN_CFLAGS += -DI_kernel32_dll_LoadLibraryExW=sm_shader_load -DI_kernel32_dll_GetProcAddress=sm_shader_proc
LDFLAGS += -larchive

include display.mk
include cursors.mk
$(BUILD)/local/window.c: $(W64)/runtime/window.c scripts/window_cursor.py
	@mkdir -p $(dir $@)
	$(PYTHON) -B scripts/window_cursor.py "$<" "$@"

$(BUILD)/fw/window.o: $(BUILD)/local/window.c $(FW_HDR)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c "$<" -o "$@"
# Preserve shader diagnostics without touching DXMT or original DLLs.
$(BUILD)/gen_d3dcompiler_47/tables.o: GEN_CFLAGS += -DI_d3dcompiler_47_dll_D3DDecompressShaders=SM_Decompress

# Resolve one unimplemented FXSAVE probe in this FMOD version at translation time.
SM_FXSAVE_FILE := $(shell grep -l 'bad_insn.*"fxsave ' gen_fmod/code_*.c 2>/dev/null)
ifneq ($(SM_FXSAVE_FILE),)
$(BUILD)/local/fmod_sse.c: $(SM_FXSAVE_FILE) scripts/fxsave.py
	$(PYTHON) scripts/fxsave.py "$<" "$@"
$(BUILD)/$(SM_FXSAVE_FILE:.c=.o): $(BUILD)/local/fmod_sse.c $(W64)/runtime/cpu.h $(W64)/runtime/tables.h
	@mkdir -p $(dir $@)
	$(CC) $(GEN_CFLAGS) -Igen_fmod -c "$<" -o "$@"
endif
include inventory.mk
# Two units contain unusually large switch tables. Avoid very long clang passes.
$(BUILD)/gen/code_0000.o $(BUILD)/gen/code_0001.o: OPT = -O0
$(BUILD)/game/src/sm_lua.o: CFLAGS += -I$(LUAJIT_ROOT)/include/luajit-2.1

# Joined render jobs write one mapped buffer. Keep TSO elsewhere.
$(BUILD)/local/stream_copy.c: gen/code_0080.c scripts/stream_copy.py
	@mkdir -p $(dir $@)
	$(PYTHON) -B scripts/stream_copy.py "$<" "$@"
$(BUILD)/gen/code_0080.o: $(BUILD)/local/stream_copy.c $(W64)/runtime/cpu.h $(W64)/runtime/tables.h
	@mkdir -p $(dir $@)
	$(CC) $(GEN_CFLAGS) -O2 -Igen -c "$<" -o "$@"

$(BUILD)/local/module_rt.c: $(W64)/runtime/rt.c scripts/module_lookup.py
	@mkdir -p $(dir $@)
	$(PYTHON) -B scripts/module_lookup.py "$<" "$@"
$(BUILD)/fw/rt.o: $(BUILD)/local/module_rt.c src/sm_func_cache.h $(FW_HDR)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -O2 -Isrc -c "$(BUILD)/local/module_rt.c" -o "$@"

# Optional frame diagnostics. No game data or shader content is logged.
$(BUILD)/gen_d3dcompiler_47/tables.o: GEN_CFLAGS += -DI_d3dcompiler_47_dll_D3DCompile=sm_original_compile
$(BUILD)/gen_d3dcompiler_47/tables.o: src/sm_phase.h
$(BUILD)/game/src/sm_phase.o $(BUILD)/game/src/sm_pacing.o: src/sm_phase.h
$(BUILD)/local/frame_phases.c: gen/code_0010.c scripts/frame_phases.py
	@mkdir -p $(dir $@)
	$(PYTHON) -B scripts/frame_phases.py "$<" "$@"
$(BUILD)/gen/code_0010.o: $(BUILD)/local/frame_phases.c src/sm_phase.h $(W64)/runtime/cpu.h $(W64)/runtime/tables.h
	@mkdir -p $(dir $@)
	$(CC) $(GEN_CFLAGS) -Igen -Isrc -c "$<" -o "$@"

# Time host cursor sets. SM_CURSOR_GUARD=1 skips redundant resets.
ifeq ($(HOST_OS),macos)
$(BUILD)/local/host_window.m: $(FW)/host/macos/window.m scripts/host_cursor.py
	@mkdir -p $(dir $@)
	$(PYTHON) -B scripts/host_cursor.py "$<" "$@"
$(BUILD)/host/window.o: $(BUILD)/local/host_window.m src/sm_phase.h $(HOST_HDR)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -Isrc -fobjc-arc -c "$<" -o "$@"
endif
