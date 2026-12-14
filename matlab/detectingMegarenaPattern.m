function detectingMegarenaPattern(show)
%DETECTINGMEGARENAPATTERN Matlab port of examples/detectingMegarenaPattern.cpp.
%
%   This example shows how to estimate the pose of a megarena pattern in an
%   image, through the Python bindings.
%
%   The method is described in the following papers:
%
%   [1] A. N. Andre, P. Sandoz, B. Mauze, M. Jacquot, and G. J. Laurent,
%   Sensing One Nanometer over Ten Centimeters: A Micro-Encoded Target for
%   Visual In-Plane Position Measurement, IEEE/ASME Transactions on
%   Mechatronics, 2020.
%
%   [2] A. N. Andre, P. Sandoz, B. Mauze, M. Jacquot, and G. J. Laurent,
%   Robust phase-based decoding for absolute (X, Y, Theta) positioning by
%   vision, IEEE Transactions on Instrumentation and Measurement, 2020.
%
%   Build the pyvernier module first (make pyvernier), then from this directory:
%       matlab -batch detectingMegarenaPattern
%   detectingMegarenaPattern(true) also shows the annotated image.

% This file is part of the VERNIER Library.
%
% Copyright (c) 2018-2026 CNRS, ENSMM, UMLP.

if nargin < 1
    show = false;
end
moduleDir = fullfile(fileparts(mfilename('fullpath')), '..', 'build', 'python');
vernier_python(moduleDir, getenv('VERNIER_PYTHON'));

% Loading the image
filename = fullfile(moduleDir, 'megarenaPatternImage_12bits_9um.jpg');
image = py.pyvernier.readImage(filename);

% Detecting the pattern and estimating its pose
physicalPeriod = 9;     % um
codeSize = 12;          % bits
detector = py.pyvernier.MegarenaPatternDetector(physicalPeriod, int32(codeSize));
detector.compute(image);

% Displaying the pose if a pattern has been found
fprintf('Detector: %s\n', char(py.repr(detector)));
if detector.patternFound()
    pose = detector.get2DPose();
    fprintf('Estimated pose: %s\n', char(py.repr(pose)));
    fprintf('x = %.3f um, y = %.3f um, alpha = %.5f rad, pixel size = %.4f um\n', ...
        pose.x, pose.y, pose.alpha, pose.pixelSize);
    % draw() returns an RGB copy of the image with the detection on it
    annotated = uint8(detector.draw(image));
else
    fprintf('Pattern not found...\n');
    annotated = [];
end

% Showing the annotated image
if show && ~isempty(annotated)
    figure('Name', filename);
    imagesc(annotated);
    axis image off;
end
end
