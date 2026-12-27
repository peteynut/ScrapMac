#!/usr/bin/env python3
"""Generate a Steam runtime with the inventory and session adapters in one build."""

from argparse import ArgumentParser
from pathlib import Path

import steam_inventory


def prepare(original):
    source = steam_inventory.prepare(original)

    def replace(before, after):
        nonlocal source
        if source.count(before) != 1:
            raise ValueError(f"Unexpected Steam runtime revision near {before!r}")
        source = source.replace(before, after)

    replace("    IF_INVENTORY,\n    NIF", "    IF_INVENTORY,\n    IF_SOCKETS,\n    IF_NETUTILS,\n    NIF")
    replace('"ISteamInventory" };', '"ISteamInventory", "ISteamNetworkingSockets", "ISteamNetworkingUtils" };')
    replace("NIF == 12 && NSLOTS == 96", "NIF == 14 && NSLOTS == 96")

    # Socket RunCallbacks must use the calling guest CPU, like SteamAPI_RunCallbacks.
    thread = "static __thread CPU *callback_cpu;"
    replace(thread, "")
    directory = Path(__file__).parent
    modules = [directory / f"steam_{part}.inc" for part in ("messages", "netutils", "network")]
    bridge = "\n".join(path.read_text(encoding="utf-8") for path in modules)
    replace("} S;\n", "} S;\n" + thread + "\n\n" + bridge + "\n")
    replace("    sm_inventory_bind(library);", "    sm_inventory_bind(library);\n    sm_network_bind(library);")
    marker = "    remote_storage_slots();"
    replace(marker, marker + "\n    for (int i = 0; i < NSLOTS; ++i) {\n"
            "        slot_handlers[IF_SOCKETS][i] = sm_network_call;\n"
            "        slot_handlers[IF_NETUTILS][i] = sm_network_call;\n"
            "    }")
    marker = "static int iface_for_version(const char *version) {"
    replace(marker, marker + '\n    if (!strcmp(version, "SteamNetworkingSockets012"))\n'
            '        return IF_SOCKETS;\n    if (!strcmp(version, "SteamNetworkingUtils004"))\n'
            '        return IF_NETUTILS;')

    # The 696-byte connection info block has identical field offsets in both
    # SDKs. It starts at byte 4 on macOS, byte 8 on Windows. The framework's
    # layout converter treats the block as 87 consecutive eight-byte fields.
    marker = "} layouts[] = {"
    replace(marker, marker + '\n    { 1221, "4,8*87,4" },   // SteamNetConnectionStatusChangedCallback_t')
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
