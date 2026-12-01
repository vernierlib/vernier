function test_vernier()
%TEST_VERNIER Tests of the Matlab interface of the VERNIER library.
%
%   Run from the directory holding the interface and the test images
%   (build/matlab after a CMake build and build_interface):
%       matlab -batch "build_interface; test_vernier"
%
%   The images of data/ were rendered from the C++ layouts at known poses (see
%   c/data/README.md): the interface exposes the detectors only, so the tests
%   cannot render their own images.

% This file is part of the VERNIER Library.
%
% Copyright (c) 2018-2026 CNRS, ENSMM, UMLP.

tests = {@testLibrary, @testPose, @testPeriodicPattern, @testNonSquareImage, ...
    @testImageTypes, @testCameraImage, @testParameters, @testMegarenaPattern, ...
    @testStampPattern, @testHPCodePattern, @testMarkersInCameraImages, ...
    @testFactories, @testErrors, @testBackend};
for k = 1:numel(tests)
    fprintf('%s... ', func2str(tests{k}));
    tests{k}();
    fprintf('ok\n');
end
fprintf('All %d tests passed.\n', numel(tests));
end

function testLibrary()
version = clib.vernier.version();
assert(strlength(version) > 0);
available = clib.vernier.cudaAvailable();
assert(islogical(available) && isscalar(available));
end

function testPose()
p = clib.vernier.Pose(6, 3, 0.2, 2);
assert(~p.is3D && p.x == 6 && p.y == 3 && p.alpha == 0.2 && p.pixelSize == 2);
assert(contains(p.toString(), 'x=6'));
q = clib.vernier.Pose(1, 2, 3, 0.1, 0.2, 0.3, 1);
assert(q.is3D && q.z == 3 && q.gamma == 0.3);
cTp = reshape(double(q.getCameraToPatternTransformationMatrix()), 4, 4);
pTc = reshape(double(q.getPatternToCameraTransformationMatrix()), 4, 4);
assert(max(abs(cTp * pTc - eye(4)), [], 'all') < 1e-12);
end

function testPeriodicPattern()
image = imread(fullfile('data', 'periodicPattern.pgm'));
assert(isequal(size(image), [512 512]));
truth = clib.vernier.Pose(6, 3, 0.2, 2);
detector = clib.vernier.PeriodicPatternDetector(15);
detector.setSigma(1);
detector.setCropFactor(0.4);
compute(detector, image);
assert(detector.patternFound() && detector.patternCount() == 1);
assertPoseNear(detector.get2DPose(), truth, 0.05);
poses = detector.getAll3DPoses();
assert(numel(poses) >= 1 && poses(1).is3D);
end

function testNonSquareImage()
% a row/column mix-up would give a wrong pose
image = imread(fullfile('data', 'nonSquarePattern.pgm'));
assert(isequal(size(image), [300 420]));
truth = clib.vernier.Pose(1.5, -2.5, 0.4, 1.2);
detector = clib.vernier.PeriodicPatternDetector(8);
compute(detector, image);
assert(detector.patternFound());
assertPoseNear(detector.get2DPose(), truth, 0.05);
end

function testImageTypes()
image = imread(fullfile('data', 'periodicPattern.pgm'));
truth = clib.vernier.Pose(6, 3, 0.2, 2);
scaled = double(image) / 255;
inputs = {scaled, single(scaled), uint16(round(65535 * scaled)), cat(3, image, image, image)};
detector = clib.vernier.PeriodicPatternDetector(15);
for k = 1:numel(inputs)
    compute(detector, inputs{k});
    assert(detector.patternFound());
    assertPoseNear(detector.get2DPose(), truth, 0.05);
end
end

function testCameraImage()
% a real camera image, straight from imread as an RGB uint8 array
image = imread('megarenaPatternImage_12bits_9um.jpg');
detector = clib.vernier.MegarenaPatternDetector(9, 12);
compute(detector, image);
assert(detector.patternFound());
% the pose the C++ library estimates from the same image
assertPoseNear(detector.get2DPose(), clib.vernier.Pose(-34827.3, -26759.6, 2.99895, 0.611845), 0.1);
end

function testParameters()
detector = clib.vernier.PeriodicPatternDetector(15);
assert(detector.getPhysicalPeriod() == 15);
assert(detector.getClassname() == "PeriodicPattern");
detector.setSigma(2.5);
detector.setCropFactor(0.5);
detector.setMinFrequency(2);
detector.setMaxFrequency(100);
detector.setMinPeakPower(0.1);
detector.setSmoothingKernelSize(3);
detector.setPhysicalPeriod(12);
assert(detector.getPhysicalPeriod() == 12);
assert(strlength(detector.toString()) > 0);
end

function testMegarenaPattern()
image = imread(fullfile('data', 'megarenaPattern.pgm'));
truth = clib.vernier.Pose(-15 * 400, -15 * 200, 0.2, 1);
detector = clib.vernier.MegarenaPatternDetector(10, 12);
assert(isa(detector, 'clib.vernier.PeriodicPatternDetector'));
compute(detector, image);
assert(detector.patternFound());
assertPoseNear(detector.get2DPose(), truth, 0.01);
end

function testStampPattern()
image = imread(fullfile('data', 'stampPattern.pgm'));
truth = clib.vernier.Pose(20, -10, 0.3, 1);
detector = clib.vernier.StampPatternDetector(5, fullfile('data', 'stamp.png'), 460);
assert(isa(detector, 'clib.vernier.BitmapPatternDetector'));
assert(detector.getClassname() == "StampPattern");
compute(detector, image);
assert(detector.patternFound() && detector.patternCount() == 1);
% the stamp has the id of its bitmap, the first one
assert(isequal(markerIds(detector), 0));
assert(detector.patternFound(0) && ~detector.patternFound(7));
assertPoseNear(detector.get2DPose(0), truth, 0.05);
assertPoseNear(detector.get2DPose(), truth, 0.05);
detector.addBitmap(fullfile('data', 'stamp.png'));

% a stamp is a bitmap pattern too
detector = clib.vernier.BitmapPatternDetector(5, fullfile('data', 'stamp.png'));
assert(detector.getClassname() == "BitmapPattern");
compute(detector, image);
assert(detector.patternFound());
assertPoseNear(detector.get2DPose(), truth, 0.05);
end

function testHPCodePattern()
image = imread(fullfile('data', 'hpcodePattern.pgm'));
truth = clib.vernier.Pose(12, -7, 0.5, 1);
detector = clib.vernier.HPCodePatternDetector(8, 33, 256);
assert(detector.getClassname() == "HPCodePattern");
compute(detector, image);
assert(detector.patternFound() && detector.patternCount() == 1);
assert(isequal(markerIds(detector), 0));
assertPoseNear(detector.get2DPose(0), truth, 0.05);
end

function testMarkersInCameraImages()
% two HP codes in a real image, with the poses the C++ library estimates.
% imread and OpenCV decode and convert the image slightly differently, which
% changes the estimated pixel size by a fraction of a percent and moves the
% codes far from the image centre by a few micrometres (the periods are 20 um).
image = imread('HPCodeImage_20um.png');
detector = clib.vernier.HPCodePatternDetector(20, 33, 256);
compute(detector, image);
assert(detector.patternCount() == 2);
assert(isequal(markerIds(detector), [0; 1]));
assertPoseNear(detector.get2DPose(0), clib.vernier.Pose(325.407, 131.286, 0.0109354, 2.40894), 5);
assertPoseNear(detector.get2DPose(1), clib.vernier.Pose(107.308, 327.016, 1.58144, 2.40657), 5);

% a stamp in a real image
image = imread('stampPatternImage_15um.jpg');
detector = clib.vernier.StampPatternDetector(15, 'stampPattern.png', 820);
compute(detector, image);
assert(detector.patternFound() && isequal(markerIds(detector), 0));
assertPoseNear(detector.get2DPose(0), clib.vernier.Pose(392.09, 11.1902, 0.000135, 0.937845), 5);
end

function testFactories()
detector = clib.vernier.newDetector("PeriodicPattern");
assert(isa(detector, 'clib.vernier.PeriodicPatternDetector'));
detector = clib.vernier.newDetector("StampPattern");
assert(detector.getClassname() == "StampPattern");

% the megarena detector reads the code size from 'codeSize'
filename = [tempname() '.json'];
file = fopen(filename, 'w');
fprintf(file, '{ "MegarenaPattern": { "period": 14.0, "codeSize": 12, "description": "test pattern", "unit": "um" } }');
fclose(file);
detector = clib.vernier.loadDetector(filename);
delete(filename);
assert(detector.getClassname() == "MegarenaPattern");
assert(detector.getPhysicalPeriod() == 14);
assert(detector.getDescription() == "test pattern" && detector.getUnit() == "um");
end

function testErrors()
assertError(@() clib.vernier.newDetector("NoSuchPattern"));
assertError(@() clib.vernier.loadDetector("no_such_file.json"));
detector = clib.vernier.PeriodicPatternDetector(15);
assertError(@() detector.compute(toVector(zeros(0, 1)), 0, 0));
assertError(@() detector.compute(toVector(zeros(16, 1)), 4, 8));
assertError(@() clib.vernier.StampPatternDetector(5, 'no_such_file.png', 460));
assertError(@() clib.vernier.HPCodePatternDetector(8, 34, 256));
% only stamp and HP code detectors have markers
assertError(@() detector.getMarkerIds());
end

function testBackend()
detector = clib.vernier.PeriodicPatternDetector(15);
assert(detector.getBackend() == clib.vernier.Backend.CPU);
detector.setBackend(clib.vernier.Backend.CPU);
assert(detector.getBackend() == clib.vernier.Backend.CPU);
detector = clib.vernier.newDetector("MegarenaPattern", clib.vernier.Backend.CPU);
assert(detector.getBackend() == clib.vernier.Backend.CPU);
if ~clib.vernier.cudaAvailable()
    % a rejected backend leaves the current one in place
    assertError(@() detector.setBackend(clib.vernier.Backend.CUDA));
    assert(detector.getBackend() == clib.vernier.Backend.CPU);
    assertError(@() clib.vernier.newDetector("PeriodicPattern", clib.vernier.Backend.CUDA));
else
    detector.setBackend(clib.vernier.Backend.CUDA);
    assert(detector.getBackend() == clib.vernier.Backend.CUDA);
end
end

function compute(detector, image)
% Hands an image of any numeric type, grayscale or RGB, to a detector.
if isinteger(image)
    image = double(image) / double(intmax(class(image)));
else
    image = double(image);
end
if ndims(image) == 3
    image = 0.299 * image(:, :, 1) + 0.587 * image(:, :, 2) + 0.114 * image(:, :, 3);
end
detector.compute(toVector(image), size(image, 1), size(image, 2));
end

function pixels = toVector(image)
% The std::vector<double> argument as Matlab accepts it: a clib array built
% from the pixels in column-major order (what image(:) gives).
pixels = clibConvertArray("clib.vernier.Double", reshape(image, 1, []));
end

function ids = markerIds(detector)
ids = double(int32(detector.getMarkerIds()));
ids = ids(:);
end

function assertPoseNear(pose, truth, tolerance)
error = abs([pose.x - truth.x, pose.y - truth.y, pose.alpha - truth.alpha]);
assert(all(error < tolerance), 'estimated pose %s too far from %s', pose.toString(), truth.toString());
end

function assertError(f)
try
    f();
catch
    return;
end
error('test:noError', 'an error was expected');
end
