# Keep the replacement local to this port. The framework's .cur loader is a stub.
$(BUILD)/fw/user32.o: CFLAGS += -DI_user32_dll_LoadCursorFromFileW=sm_stock_LoadCursorFromFileW
$(BUILD)/fw/user32.o: cursors.mk
