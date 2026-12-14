% Minimal example of the VERNIER library in Matlab, through its Python bindings.
%
% Build the pyvernier module first (make pyvernier), then from this directory:
%     matlab -batch vernier_example
% The module is looked for in ../build/python; see vernier_python to point
% Matlab at another location or another Python interpreter.

% This file is part of the VERNIER Library.
%
% Copyright (c) 2018-2026 CNRS, ENSMM, UMLP.

moduleDir = fullfile(fileparts(mfilename('fullpath')), '..', 'build', 'python');
vernier_python(moduleDir, getenv('VERNIER_PYTHON'));

%% Measuring the absolute pose of a megarena pattern in a camera image

image = py.pyvernier.readImage(fullfile(moduleDir, 'megarenaPatternImage_12bits_9um.jpg'));

detector = py.pyvernier.MegarenaPatternDetector(9, int32(12));   % physical period (um), code size (bits)
if py.pyvernier.cudaAvailable()                                  % library built with CUDA and a device is present
    detector.setBackend(py.pyvernier.Backend.CUDA);
end
detector.compute(image);

if detector.patternFound()
    pose = detector.get2DPose();
    fprintf('Megarena pose:  %s\n', char(py.repr(pose)));
    fprintf('x = %.3f um, y = %.3f um, alpha = %.5f rad\n', pose.x, pose.y, pose.alpha);
else
    fprintf('Pattern not found...\n');
end

%% The same from an image Matlab read itself

rgb = imread(fullfile(moduleDir, 'megarenaPatternImage_12bits_9um.jpg'));
gray = double(rgb) / 255;
if ndims(gray) == 3
    gray = 0.299 * gray(:, :, 1) + 0.587 * gray(:, :, 2) + 0.114 * gray(:, :, 3);
end
detector.compute(py.numpy.array(gray));                          % any 2-D double matrix in [0, 1]
fprintf('From imread:    %s\n', char(py.repr(detector.get2DPose())));

%% Measuring the pose of a periodic pattern rendered at a known pose

truth = py.pyvernier.Pose(6, 3, 0.2, 2);                          % x, y (periods), alpha (rad), pixel size
layout = py.pyvernier.PeriodicPatternLayout(15, int32(31), int32(31));   % period, rows, columns of dots
image = layout.renderOrthographicProjection(truth, int32(512), int32(512));

detector = py.pyvernier.PeriodicPatternDetector(15);
detector.setSigma(1);
detector.setCropFactor(0.4);
detector.compute(image);

fprintf('True pose:      %s\n', char(py.repr(truth)));
fprintf('Estimated pose: %s\n', char(py.repr(detector.get2DPose())));
