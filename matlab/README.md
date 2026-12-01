# VERNIER Matlab interface

Matlab generates its own bindings to the pattern detectors from one C++ header,
[VernierMatlab.hpp](VernierMatlab.hpp), with its C++ interface generator
(`clibgen`). The result is the `clib.vernier` package: the detectors appear as
Matlab classes with the methods of the header, and nothing is written by hand on
the Matlab side.

It covers detection of every kind of pattern (periodic, megarena, bitmap, stamp
and HP code): build a detector, hand it an image, read back the pose of the
pattern. The layouts, which describe and render patterns and export them for
manufacturing, are only available through the C++ classes and the Python
bindings.

## Installing a packaged interface

The GitHub workflow builds the interface for several Matlab releases on Linux,
Windows and macOS, and publishes each as an artifact of the `matlab` job named
`vernier-matlab-<release>-<platform>`: R2024a, R2025a and R2026a on Linux,
R2026a on Windows and R2026b on macOS (see below). An interface built with a
release runs on later releases too, not on earlier ones. Download the one for
your release or an earlier one, unpack it anywhere, then in Matlab:

```matlab
addpath('/path/to/vernier-matlab-R2026a-linux/vernier')
```

The interface loads `vernier_matlab`, the shared library of the header, which
sits next to the `vernier` folder, and that library loads OpenCV: install OpenCV
with your package manager (see the main README). On Windows, put both the
unpacked folder and the OpenCV `bin` folder on the `PATH` before starting
Matlab. On Linux and macOS, start Matlab with `LD_LIBRARY_PATH` (or
`DYLD_LIBRARY_PATH`) pointing at the unpacked folder, or copy
`libvernier_matlab.so` next to the other libraries of your system.

## Building the interface yourself

CMake builds the shared library (`-DBUILD_MATLAB_BINDINGS=ON`, the default) and
gathers it with the header, the scripts and the test images in `build/matlab`:

```bash
mkdir -p build && cd build
cmake ..
make vernier_matlab
```

Matlab then generates and compiles the interface, which needs a C++ compiler
Matlab supports (`mex -setup C++`), the same one the library was built with.
The parser Matlab reads the header with only knows the system headers of its
time: on Linux, R2024a wants a GCC older than 13; on Windows, releases before
R2026a want the Visual Studio 2022 toolset of their time rather than the
current one; on macOS, releases before R2026b want an Xcode older than 26.

```matlab
cd build/matlab
build_interface          % writes build/matlab/vernier and adds it to the path
```

`build_interface` records where `libvernier_matlab` is, so nothing else is
needed at run time on Linux and macOS as long as the library stays there. After
`make install`, `build_interface('<prefix>/lib', '<somewhere>')` builds an
interface bound to the installed library.

## Usage

```matlab
gray = double(imread('megarenaPatternImage_12bits_9um.jpg')) / 255;   % 2-D matrix in [0, 1]
pixels = clibConvertArray("clib.vernier.Double", gray(:).');

detector = clib.vernier.MegarenaPatternDetector(9, 12);  % physical period (um), code size (bits)
detector.compute(pixels, size(gray, 1), size(gray, 2));
if detector.patternFound()
    disp(detector.get2DPose().toString())
end
```

Images are handed over as the pixels in [0, 1], in the order `image(:)` gives
them, with the number of rows and columns: Matlab and the library both store
images column by column, so no transposition is involved. The pixels go
through `clibConvertArray`, which makes the `clib.array` the `std::vector`
argument stands for. Convert integer images with `double(image) / 255` (or
`65535`) and RGB ones to grayscale first, as `pixelsOf` does in
[vernier_example.m](vernier_example.m).

## Exposed API

Everything in [VernierMatlab.hpp](VernierMatlab.hpp), under `clib.vernier`:

- `Pose` with `x, y, z, alpha, beta, gamma, pixelSize, is3D`, constructors for
  2D and 3D poses, `toString()`, and the two transformation matrices as 16
  values to `reshape(..., 4, 4)`.
- `PatternDetector`, the base class: `compute(image, rows, cols)`,
  `patternFound([id])`, `patternCount()`, `get2DPose([id])`,
  `get3DPose([id])`, `getAll3DPoses([id])`, `getMarkerIds()`,
  `setBackend(backend)`, `getBackend()`, `getClassname()`, `toString()`,
  `getDescription()`, `getAuthor()`, `getDate()`, `getUnit()`.
  - `PeriodicPatternDetector(physicalPeriod)` adds `get3DPosePerspective`,
    `setPhysicalPeriod`, `getPhysicalPeriod`, `setSigma`, `setCropFactor`,
    `setMinFrequency`, `setMaxFrequency`, `setMinPeakPower`,
    `setSmoothingKernelSize`.
  - `MegarenaPatternDetector(physicalPeriod, codeSize)`.
  - `BitmapPatternDetector(physicalPeriod, filename)`.
  - `StampPatternDetector(physicalPeriod, filename, snapshotSize)` adds
    `addBitmap(filename)`.
  - `HPCodePatternDetector(physicalPeriod, numberHalfPeriods, snapshotSize)`.
  - Stamp and HP code detectors locate every marker of an image:
    `getMarkerIds()` lists their ids, to be passed to `patternFound(id)` and
    `get2DPose(id)`.
- `newDetector(classname[, backend])` and `loadDetector(filename[, backend])`,
  the factories, returning a `PeriodicPatternDetector` whatever the kind of
  pattern, as every detector of the library is a periodic one.
- `Backend.CPU` and `Backend.CUDA`, `cudaAvailable()`, `version()`.

Vectors come back as `clib.array.vernier.*` objects: convert them with
`double(...)` or `int32(...)`, or index them directly. Errors raised by the
library are Matlab errors carrying the message of the C++ exception.

## CUDA backend

When the library is built with `-DUSE_CUDA=ON`, the phase computation can run on
a CUDA device. The backend is selected at runtime and the CPU stays the default:

```matlab
detector = clib.vernier.MegarenaPatternDetector(9, 12);
if clib.vernier.cudaAvailable()           % built with CUDA and a device is present
    detector.setBackend(clib.vernier.Backend.CUDA);
end
```

Selecting CUDA without CUDA support or without a device raises an error and
leaves the detector on its current backend.

## Tests

```bash
cd build
ctest -R TestMatlabInterface --output-on-failure
```

or, from `build/matlab`, `matlab -batch "build_interface; test_vernier"`. The
tests detect patterns in the images of `data/`, rendered from the C++ layouts at
known poses (see [../c/data/README.md](../c/data/README.md)), and in the camera
images of the examples. The GitHub workflow runs them with every packaged
release of Matlab on Linux, Windows and macOS (the `matlab` job).

## Troubleshooting

- `build_interface` stops when `clibgen` could not translate a part of the
  header, which would otherwise silently disappear from the interface. The
  output above the error names the construct.
- On Linux, Matlab loads its own copies of common libraries (libstdc++,
  libcurl, libxml2, ...) before the system ones, and loading the interface
  fails with a message such as `version 'CURL_OPENSSL_4' not found` when the
  library or a dependency of OpenCV needs a symbol version Matlab's copy lacks.
  `matlab_preload.sh` finds those libraries, and only those, since preloading
  the others would break Matlab itself:

  ```bash
  LD_PRELOAD=$(./matlab_preload.sh libvernier_matlab.so /usr/local/MATLAB/R2026a) matlab
  ```

  The `matlab` job of the GitHub workflow does the same.
- On macOS, Matlab aborts with `OMP: Error #15` when `vernier_matlab` or the
  Homebrew OpenCV behind it brings a second OpenMP runtime. Start Matlab with
  `KMP_DUPLICATE_LIB_OK=TRUE` in its environment, as the workflow does, or
  build OpenCV and the library without OpenMP.
- Matlab ships its own OpenCV libraries, which may clash with the system ones
  the library is linked against.
