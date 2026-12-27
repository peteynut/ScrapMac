# Rebuilding the graphics libraries

The dxmt directory contains the DXMT source tree used in this build, including the native DirectX headers and the window integration changes. See dxmt/COPYING.LIB for the LGPL terms. The shared libraries can be replaced with locally built copies.

Use the pinned [Recomp-Framework](https://github.com/NightSightProductions/Recomp-Framework/tree/71aa9fae79a0b9bcdca6d847e604cc7819c933ec) with its macOS DXMT build instructions. Use an Apple silicon Mac, Xcode with Metal tools, Ninja, Meson and LLVM 15. The framework/dxmt directory contains the build rules and patches. The source here already includes the window patches. When using pristine upstream sources, apply the patches once as the framework does.

Run `make dxmt` in a configured ScrapMac port directory. Run `python3 ../timing/build.py build` there to add optional presentation timing to winemetal. Replace the winemetal library in the four-file DXMT output with the one in build/local/timing. The launcher packaging tools expect these libraries under the staging directory's graphics subdirectory, with VERSION, PATCHES, THIRD_PARTY.txt and the license files. Repackage the local launcher and increase the native recipe revision to rebuild with the replacement libraries. No game data is included in this archive.
