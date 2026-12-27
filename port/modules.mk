# Written by `recomp modules`: the game's DLLs that are translated with it (framework/win64/win64.mk,
# MODULES). Change the list with that command; it writes this file again.
MODULES = concrt140 fmod fmodstudio assimp freeimage d3dcompiler_47
concrt140_FILE = concrt140.dll
concrt140_OPTS = --rebase 160000000
fmod_FILE = fmod.dll
fmod_OPTS = --rebase 160100000
fmodstudio_FILE = fmodstudio.dll
fmodstudio_OPTS = --rebase 160400000
assimp_FILE = assimp.dll
assimp_OPTS = --rebase 160700000
freeimage_FILE = FreeImage.dll
freeimage_OPTS = --rebase 160e00000
d3dcompiler_47_FILE = d3dcompiler_47.dll
d3dcompiler_47_OPTS = --rebase 161600000
