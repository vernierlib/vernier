function test_vernier(moduleDir)
%TEST_VERNIER Tests of the use of the VERNIER Python bindings from Matlab.
%
%   test_vernier() looks for the pyvernier module in build/python next to the
%   repository, test_vernier(moduleDir) where told. The interpreter can be
%   selected beforehand with vernier_python, or with the environment variable
%   VERNIER_PYTHON (the workflow does that).
%
%   The images are rendered through the Python layouts, so the tests need no
%   fixtures besides the camera images CMake copies next to the module.

% This file is part of the VERNIER Library.
%
% Copyright (c) 2018-2026 CNRS, ENSMM, UMLP.

if nargin < 1 || isempty(moduleDir)
    moduleDir = fullfile(fileparts(mfilename('fullpath')), '..', 'build', 'python');
end
vernier_python(moduleDir, getenv('VERNIER_PYTHON'));
images = moduleDir;

tests = {@testModule, @testPose, @testPeriodicPattern, @testMatlabMatrix, ...
    @testMegarenaPattern, @testCameraImage, @testMarkers, @testErrors, @testBackend};
for k = 1:numel(tests)
    fprintf('%s... ', func2str(tests{k}));
    tests{k}();
    fprintf('ok\n');
end
fprintf('All %d tests passed.\n', numel(tests));

function testModule()
available = py.pyvernier.cudaAvailable();
assert(islogical(available) && isscalar(available));
assert(contains(char(py.str(pyenv().Version)), '.'));
end

function testPose()
p = py.pyvernier.Pose(6, 3, 0.2, 2);
assert(p.x == 6 && p.y == 3 && p.alpha == 0.2 && p.pixelSize == 2);
assert(contains(char(py.repr(p)), 'x=6'));
q = py.pyvernier.Pose(1, 2, 3, 0.1, 0.2, 0.3);
assert(q.z == 3 && q.gamma == 0.3);
end

function testPeriodicPattern()
% an image rendered at a known pose, read back from it
truth = py.pyvernier.Pose(6, 3, 0.2, 2);
layout = py.pyvernier.PeriodicPatternLayout(15, int32(31), int32(31));
image = layout.renderOrthographicProjection(truth, int32(512), int32(512));
detector = py.pyvernier.PeriodicPatternDetector(15);
detector.setSigma(1);
detector.setCropFactor(0.4);
detector.compute(image);
assert(detector.patternFound() && detector.patternCount() == 1);
assertPoseNear(detector.get2DPose(), truth, 0.05);
end

function testMatlabMatrix()
% the same image as a Matlab matrix, as a user would have it, handed to the
% detector through numpy; a row/column mix-up would give a wrong pose
truth = py.pyvernier.Pose(1.5, -2.5, 0.4, 1.2);
layout = py.pyvernier.PeriodicPatternLayout(8, int32(81), int32(61));
image = double(layout.renderOrthographicProjection(truth, int32(300), int32(420)));
assert(isequal(size(image), [300 420]));
detector = py.pyvernier.PeriodicPatternDetector(8);
detector.compute(py.numpy.array(image));
assert(detector.patternFound());
assertPoseNear(detector.get2DPose(), truth, 0.05);
% single precision and integer images are converted on the way
detector.compute(py.numpy.array(double(single(image))));
assertPoseNear(detector.get2DPose(), truth, 0.05);
detector.compute(py.numpy.array(double(uint8(round(255 * image))) / 255));
assertPoseNear(detector.get2DPose(), truth, 0.05);
end

function testMegarenaPattern()
truth = py.pyvernier.Pose(-15 * 400, -15 * 200, 0.2, 1);
% a static method is not reachable through the py. syntax: pyrun does it
layout = pyrun(["import pyvernier", "layout = pyvernier.Layout.loadFromJSON(filename)"], ...
    "layout", filename=fullfile(images, 'megarenaPattern.json'));
image = layout.renderOrthographicProjection(truth, int32(512), int32(512));
detector = py.pyvernier.MegarenaPatternDetector(14, int32(12));   % the period of the JSON layout
detector.compute(image);
assert(detector.patternFound());
assertPoseNear(detector.get2DPose(), truth, 0.05);
end

function testCameraImage()
% a real camera image read by the library, with the pose the C++ library
% estimates from it
image = py.pyvernier.readImage(fullfile(images, 'megarenaPatternImage_12bits_9um.jpg'));
detector = py.pyvernier.MegarenaPatternDetector(9, int32(12));
detector.compute(image);
assert(detector.patternFound());
assertPoseNear(detector.get2DPose(), py.pyvernier.Pose(-34827.3, -26759.6, 2.99895, 0.611845), 0.1);
% the same image read by imread, whose decoding differs a little
rgb = imread(fullfile(images, 'megarenaPatternImage_12bits_9um.jpg'));
gray = double(rgb) / 255;
if ndims(gray) == 3
    gray = 0.299 * gray(:, :, 1) + 0.587 * gray(:, :, 2) + 0.114 * gray(:, :, 3);
end
detector.compute(py.numpy.array(gray));
assert(detector.patternFound());
assertPoseNear(detector.get2DPose(), py.pyvernier.Pose(-34827.3, -26759.6, 2.99895, 0.611845), 1);
end

function testMarkers()
% two HP codes in a real image, keyed by their ids. The OpenCV of each platform
% decodes the image a little differently, which changes the estimated pixel
% size by a fraction of a percent and moves the codes far from the image
% centre by a few micrometres (the periods are 20 um).
image = py.pyvernier.readImage(fullfile(images, 'HPCodeImage_20um.png'));
detector = py.pyvernier.HPCodePatternDetector(20, int32(33), int32(256));
detector.compute(image);
assert(detector.patternCount() == 2);
ids = sort(cellfun(@double, cell(py.list(detector.markers.keys()))));
assert(isequal(ids, [0 1]));
assertPoseNear(detector.get2DPose(int32(0)), py.pyvernier.Pose(325.407, 131.286, 0.0109354, 2.40894), 5);
assertPoseNear(detector.markers.get(int32(1)), py.pyvernier.Pose(107.308, 327.016, 1.58144, 2.40657), 5);

% a stamp in a real image
image = py.pyvernier.readImage(fullfile(images, 'stampPatternImage_15um.jpg'));
detector = py.pyvernier.StampPatternDetector(15, fullfile(images, 'stampPattern.png'), int32(820));
detector.compute(image);
assert(detector.patternFound() && detector.patternCount() == 1);
assertPoseNear(detector.get2DPose(int32(0)), py.pyvernier.Pose(392.09, 11.1902, 0.000135, 0.937845), 5);
end

function testErrors()
% errors of the library and of the bindings come out as Matlab errors
assertError(@() py.pyvernier.StampPatternDetector(5, 'no_such_file.png', int32(460)));
assertError(@() py.pyvernier.readImage('no_such_file.png'));
detector = py.pyvernier.PeriodicPatternDetector(15);
assertError(@() detector.compute(py.numpy.zeros(int32(16))));
assertError(@() detector.compute(rand(4, 4, 2)));
end

function testBackend()
detector = py.pyvernier.PeriodicPatternDetector(15);
assert(char(py.str(detector.getBackend())) == "Backend.CPU");
if ~py.pyvernier.cudaAvailable()
    assertError(@() detector.setBackend(py.pyvernier.Backend.CUDA));
    assert(char(py.str(detector.getBackend())) == "Backend.CPU");
else
    detector.setBackend(py.pyvernier.Backend.CUDA);
    assert(char(py.str(detector.getBackend())) == "Backend.CUDA");
end
end

function assertPoseNear(pose, truth, tolerance)
error = abs([pose.x - truth.x, pose.y - truth.y, pose.alpha - truth.alpha]);
assert(all(error < tolerance), 'estimated pose %s too far from %s', char(py.repr(pose)), char(py.repr(truth)));
end

function assertError(f)
try
    f();
catch
    return;
end
error('test:noError', 'an error was expected');
end

end
