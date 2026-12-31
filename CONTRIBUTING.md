# Contributing to graph-qt

[README.md](README.md) covers building the library and running its tests.

## Golden images

The rendering tests compare widget output with the images in `testdata/`. Text
is drawn with the host's fonts, so each platform has its own set:

| Directory | Compared on |
|---|---|
| `testdata/` | Windows, with the native platform plugin |
| `testdata/windows-offscreen/` | Windows, with `QT_QPA_PLATFORM=offscreen`, as in CI |
| `testdata/linux/` | Linux |

macOS compares with the first set and skips a test whose image differs.

A failing test saves what it drew as `actual_<name>.png` next to the golden
image. In CI, the `goldens-<os>` artifact of the failed run holds the same
files. After an intended visual change:

1. Look at each `actual_<name>.png` and check that it differs only where you
   meant it to.
2. Copy it over `<name>.png` in the same directory.
3. Run the tests again, and commit the new images with the change.

A test writes a golden image itself only when the file is missing, and then
reports itself as skipped. An image that exists but cannot be decoded fails the
test: restore it from git.

The time axis shows local time, so the date labels depend on the time zone. CI
runs in UTC.

## Static analysis (clang-tidy)

`.clang-tidy` configures the checks. Configure the `ninja` preset first, which
writes the compilation database, then name the files to check:

```bash
clang-tidy -p build/ninja graph_line.cpp
```

On macOS, a clang-tidy that did not come with Xcode needs
`SDKROOT=$(xcrun --show-sdk-path)` in the environment to find the C++ headers.
Visual Studio ships `clang-tidy.exe` under `VC\Tools\Llvm\bin` when its Clang
tools are installed.
