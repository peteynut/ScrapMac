#!/usr/bin/env python3
"""Prepare a project-only Steam runtime with read access to the player's inventory."""

from argparse import ArgumentParser
from pathlib import Path


def prepare(source):
    def replace(before, after):
        nonlocal source
        if source.count(before) != 1:
            raise ValueError(f"Unexpected steam.c revision near {before!r}")
        source = source.replace(before, after)

    # Keep every stock interface index, including IF_GENERIC for unsupported
    # API versions. The adjacent slot header is emitted by the framework.
    if '#define NSLOTS 96\n' not in source or '#include "steam_slots.h"' not in source:
        raise ValueError("Unexpected Steam vtable size or generator")
    replace("    IF_GENERIC,\n    NIF", "    IF_GENERIC,\n    IF_INVENTORY,\n    NIF")
    replace('"ISteamGeneric" };', '"ISteamGeneric", "ISteamInventory" };')
    bridge = Path(__file__).with_suffix(".inc").read_text(encoding="utf-8")
    replace("} S;\n", "} S;\n\n" + bridge + "\n")
    replace("    flat_load(library);", "    flat_load(library);\n    sm_inventory_bind(library);")
    replace("    remote_storage_slots();", "    remote_storage_slots();\n"
            "    for (int i = 0; i < NSLOTS; ++i)\n"
            "        slot_handlers[IF_INVENTORY][i] = sm_inventory_call;")
    marker = "static int iface_for_version(const char *version) {"
    replace(marker, marker + '\n    if (!strcmp(version, "STEAMINVENTORY_INTERFACE_V003"))\n'
            '        return IF_INVENTORY;')
    # SteamAPI_RegisterCallback and RunCallbacks already create real callback
    # objects on the Mac. Specify the exact layouts used by this interface.
    layouts = "} layouts[] = {"
    replace(layouts, layouts + '\n    { 4700, "4,4" },   // SteamInventoryResultReady_t\n'
            '    { 4701, "4" },     // SteamInventoryFullUpdate_t\n'
            '    { 4702, "1" },     // SteamInventoryDefinitionUpdate_t')
    return source


def main():
    parser = ArgumentParser(description=__doc__)
    parser.add_argument("original", type=Path)
    parser.add_argument("destination", type=Path)
    args = parser.parse_args()
    if args.destination.is_symlink() or args.destination.resolve() == args.original.resolve():
        parser.error("Provide a separate build path for the generated Steam runtime.")
    generated = prepare(args.original.read_text(encoding="utf-8"))
    args.destination.parent.mkdir(parents=True, exist_ok=True)
    args.destination.write_text(generated, encoding="utf-8")


if __name__ == "__main__":
    main()
