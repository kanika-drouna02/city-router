# Validation

Built and exercised on Windows with MSYS2 GCC 15.2.0, CMake 4.4, MinGW Makefiles, Release configuration. MSVC and Clang portability is intended but was not tested in this environment.

- CMake configure and build: passed.
- CTest: passed (heap, parser, routing edge cases, reproducibility, independent Floyd-Warshall oracle, reconstructed path validation).
- Sample workload: side 60, seed 42, 100 queries, 5 repetitions; both algorithms agreed on every measured distance.
- Independent repeat with one repetition: query endpoints, distances, and all search counters matched the sample CSV exactly.
- Both sample SVGs parsed successfully as XML with an SVG root.
- Invalid query counts and unsupported option syntax returned error status 1.

The included `sample-results` is an example run, not a portable performance claim. Its timings were collected while automated checks were also running and should not be used as an isolated-machine baseline. Rerun the documented benchmark on the target system for performance comparisons.

The older `C:\mingw` compiler on this machine could not start due to a Windows DLL relocation error. Validation instead used the installed `C:\msys64\mingw64` toolchain. If both exist on PATH, place the newer toolchain first before configuring a fresh build directory.
