# Building Air

## 1 Get the source

Air uses DeckCast core as a git submodule in `external/core`. Clone with the submodule:

```sh
git clone --recurse-submodules https://github.com/deckcast/air.git
```

If you cloned without the submodule, run `git submodule update --init --recursive`.

## 2 Build

Air builds with CMake 3.25 or later and a C++20 compiler. The presets are in `CMakePresets.json`.

| Preset | Use |
| --- | --- |
| `dev` | A local build without vcpkg. CMake downloads the libraries that it cannot find. |
| `linux-gcc`, `linux-clang`, `macos-clang` | CI builds with vcpkg. Set `VCPKG_ROOT` first. |
| `windows-msvc-ninja`, `windows-msvc-x86-ninja`, `windows-clang-ninja` | CI builds on Windows with Ninja, so ccache can cache the object files. |
| `asan`, `tsan` | Builds with the address or the thread sanitizer. |
| `linux-bench` | A release build of the benchmarks. |

```sh
cmake --preset dev
cmake --build --preset dev
```

On Linux, the `dev` preset needs the development packages of FFmpeg, libcurl, SQLite, xxHash, FreeType, HarfBuzz, X11, Wayland and xkbcommon.

The options of Air:

| Option | Default | Effect |
| --- | --- | --- |
| `AIR_BUILD_APP` | `ON` | Build the window program `deckcast-air`. |
| `AIR_BUILD_TESTS` | `ON` | Build the GoogleTest programs. |
| `AIR_BUILD_BENCHMARKS` | `OFF` | Build the Google Benchmark programs. The presets set it to `ON`. |

## 3 Test

```sh
ctest --preset dev
```

On Linux without a display, run the window tests on a virtual display: `xvfb-run -a ctest --preset dev`.

## 4 Benchmark

The engine has benchmarks for its hot paths: the program bus on the audio thread, the Auto DJ pick and the queue times.

```sh
cmake --preset linux-bench
cmake --build --preset linux-bench
./build/linux-bench/libs/engine/air_engine_bench
```

## 5 Checks

CI does these checks on each pull request. Do them before you push:

```sh
find libs app \( -name '*.cpp' -o -name '*.hpp' \) -print0 | xargs -0 clang-format --dry-run --Werror
python3 -I external/core/tools/check_doc_summaries.py libs
python3 -I external/core/tools/check_doc_summaries.py app
```

## 6 Continuous integration

The workflow `.github/workflows/ci.yml` builds and tests Air on Windows, Linux and macOS. It caches the vcpkg tool, the vcpkg packages and downloads, the ccache object files and the FetchContent sources. It saves a partial vcpkg cache when a job fails or is cancelled. A new push to a pull request cancels the older run. A change to documentation only does not start the build. The benchmark job compares the results of a pull request with the last results of `main`, and shows a slowdown of more than 15% in the job summary.
