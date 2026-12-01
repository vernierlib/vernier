% Minimal example of the Matlab interface of the VERNIER library.
%
% Run from the directory holding the interface and the images (build/matlab
% after a CMake build and build_interface):
%     matlab -batch "build_interface; vernier_example"

% This file is part of the VERNIER Library.
%
% Copyright (c) 2018-2026 CNRS, ENSMM, UMLP.

%% Measuring the absolute pose of a megarena pattern in a camera image

[pixels, rows, cols] = pixelsOf(imread('megarenaPatternImage_12bits_9um.jpg'));

detector = clib.vernier.MegarenaPatternDetector(9, 12);  % physical period (um), code size (bits)
if clib.vernier.cudaAvailable()                          % library built with CUDA and a device is present
    detector.setBackend(clib.vernier.Backend.CUDA);
end
detector.compute(pixels, rows, cols);

if detector.patternFound()
    pose = detector.get2DPose();
    fprintf('Megarena pose:  %s\n', pose.toString());
else
    fprintf('Pattern not found...\n');
end

%% Locating HP code markers in a camera image

[pixels, rows, cols] = pixelsOf(imread('HPCodeImage_20um.png'));

detector = clib.vernier.HPCodePatternDetector(20.0, 33, 256);   % physical period (um), code size (half periods), snapshot size (pixels)
detector.compute(pixels, rows, cols);

ids = reshape(int32(detector.getMarkerIds()), 1, []);
fprintf('Found %d HP codes\n', numel(ids));
for id = ids
    fprintf('  Code %d at %s\n', id, detector.get2DPose(id).toString());
end

%% Locating a stamp in a camera image

[pixels, rows, cols] = pixelsOf(imread('stampPatternImage_15um.jpg'));

detector = clib.vernier.StampPatternDetector(15.0, 'stampPattern.png', 820);   % physical period (um), bitmap, snapshot size (pixels)
detector.compute(pixels, rows, cols);

for id = reshape(int32(detector.getMarkerIds()), 1, [])
    fprintf('Stamp %d at %s\n', id, detector.get2DPose(id).toString());
end

%% Measuring the pose of a periodic pattern, modulo its period

[pixels, rows, cols] = pixelsOf(imread(fullfile('data', 'periodicPattern.pgm')));

detector = clib.vernier.PeriodicPatternDetector(15.0);   % physical period
detector.setSigma(1.0);
detector.setCropFactor(0.4);
detector.compute(pixels, rows, cols);

if detector.patternFound()
    pose = detector.get2DPose();
    fprintf('True pose:      %s\n', clib.vernier.Pose(6.0, 3.0, 0.2, 2.0).toString());
    fprintf('Estimated pose: %s\n', pose.toString());
else
    fprintf('Pattern not found...\n');
end

%% The pixels as the interface takes them

function [pixels, rows, cols] = pixelsOf(image)
% Grayscale doubles in [0, 1] as a clib array in column-major order, with the
% size of the image, from whatever imread returned.
if isinteger(image)
    image = double(image) / double(intmax(class(image)));
end
if ndims(image) == 3
    image = 0.299 * image(:, :, 1) + 0.587 * image(:, :, 2) + 0.114 * image(:, :, 3);
end
[rows, cols] = size(image);
pixels = clibConvertArray("clib.vernier.Double", reshape(image, 1, []));
end
