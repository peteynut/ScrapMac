# Include after win64.mk. Generate the inventory and networking vtables in
# the same directory as the project-specific copy of the Steam runtime.
ifndef SM_INVENTORY_RULES
SM_INVENTORY_RULES := 1
SM_INVENTORY_DIR = $(BUILD)/local/inventory

$(SM_INVENTORY_DIR)/steam.c: $(W64)/runtime/steam.c scripts/steam_inventory.py scripts/steam_inventory.inc \
                               scripts/steam_network.py scripts/steam_network.inc scripts/steam_netutils.inc \
                               scripts/steam_messages.inc inventory.mk
	$(PYTHON) -B scripts/steam_network.py "$<" "$@"

$(SM_INVENTORY_DIR)/steam_slots.h: $(W64)/tools/gen_steam_slots.py inventory.mk
	@mkdir -p $(dir $@)
	$(PYTHON) "$<" 14 96 "$@"

$(BUILD)/fw/steam.o: $(SM_INVENTORY_DIR)/steam.c $(SM_INVENTORY_DIR)/steam_slots.h $(FW_HDR)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c "$<" -o "$@"
endif
