# VERNIER from Matlab

Matlab can run Python, so the [Python bindings](../python/README.md) are used as
they are: every class of `pyvernier` is available as `py.pyvernier.<class>`.

```matlab
vernier_python('/path/to/vernier/build/python')            % once per session

image = py.pyvernier.readImage('megarenaPatternImage_12bits_9um.jpg');
detector = py.pyvernier.MegarenaPatternDetector(9, int32(12));   % period (um), code size (bits)
detector.compute(image);
if detector.patternFound()
    pose = detector.get2DPose();
    fprintf('x = %g, y = %g, alpha = %g\n', pose.x, pose.y, pose.alpha);
end
```

## Setup

1. Build the module: `make pyvernier` in the build directory. It lands in
   `build/python`, next to the images of the examples.
2. Matlab must run the Python the module was built for, with NumPy installed.
   If it is not Matlab's default, select it once per session before any use
   of Python: `pyenv('Version', '/usr/bin/python3')`. MathWorks lists the
   Python versions each Matlab release accepts.
3. `vernier_python(moduleDir)` makes the module importable. It can also do step
   2: `vernier_python(moduleDir, python)`.

## Rules

- Images are 2-D `float64` arrays in [0, 1]. `py.pyvernier.readImage` gives
  one from a file; a Matlab matrix goes through `py.numpy.array(image)`, scaled
  to [0, 1] and converted to grayscale first.
- Integer arguments must be `int32`, e.g. `int32(12)`. A Matlab double becomes
  a Python float, which the bindings refuse.
- Poses are Python objects: `pose.x`, `pose.y`, `pose.alpha`, `pose.pixelSize`,
  or `char(py.repr(pose))` as text. The markers of stamp and HP code detectors
  are a dict keyed by id: `detector.get2DPose(int32(id))`.
- Static methods are not reachable with the `py.` syntax, use `pyrun`:
  `pyrun(["import pyvernier", "l = pyvernier.Layout.loadFromJSON(f)"], "l", f='file.json')`.
- Errors of the library come out as Matlab errors.

[vernier_example.m](vernier_example.m) and
[detectingMegarenaPattern.m](detectingMegarenaPattern.m) show all this.

## Speed

Measured on one machine, CPU backend, periodic pattern, best of 20, in ms:

| Image | C++ | Python | Matlab, matrix in, pose out |
| --- | --- | --- | --- |
| 512² | 17.0 | 18.1 | 20.6 |
| 1024² | 65.1 | 68.9 | 66.6 |
| 2048² | 268.2 | 279.3 | 290.6 |

The CUDA backend is selected as in Python:
`detector.setBackend(py.pyvernier.Backend.CUDA)` when `py.pyvernier.cudaAvailable()`.

## Platform notes

Matlab runs Python in its own process, so the module loads into Matlab.

- Linux: Matlab ships its own libstdc++, libcurl and others, and the import can
  fail on a missing symbol version. `matlab_preload.sh` finds the libraries to
  preload: `LD_PRELOAD=$(./matlab_preload.sh ../build/python/pyvernier*.so /usr/local/MATLAB/R2026a) matlab`.
- Windows: Python does not look for DLLs on the `PATH`. `vernier_python`
  registers the directories of the `PATH` holding the OpenCV DLLs.
- macOS: two OpenMP runtimes make Matlab abort. Start it with
  `KMP_DUPLICATE_LIB_OK=TRUE`.

`pyenv('ExecutionMode', 'OutOfProcess')` avoids all three, at the cost of a
copy of each image and a slower call.

## Tests

`cd matlab && matlab -batch test_vernier`. The GitHub workflow runs them with
Matlab on Linux, Windows and macOS.
