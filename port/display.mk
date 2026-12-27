# Include after the framework makefile. Only this project's display.o sees the
# generated source. With no RT_DESKTOP, or SM_EXACT_DISPLAY=0, behavior is stock.
ifndef SM_DISPLAY_RULES
SM_DISPLAY_RULES := 1
SM_DISPLAY_SOURCE = $(BUILD)/local/display.c

$(SM_DISPLAY_SOURCE): $(W64)/runtime/display.c scripts/exact_display.py display.mk
	$(PYTHON) scripts/exact_display.py "$<" "$@"

$(BUILD)/fw/display.o: $(SM_DISPLAY_SOURCE) $(FW_HDR)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c "$<" -o "$@"
endif
