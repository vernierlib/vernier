function build_interface(libraryDir, outputDir)
%BUILD_INTERFACE Generates and builds the clib.vernier interface with clibgen.
%
%   build_interface() reads VernierMatlab.hpp and the vernier_matlab library
%   next to this file, writes the interface to a vernier/ folder next to it
%   and adds that folder to the path.
%
%   build_interface(libraryDir, outputDir) says where the library is and where
%   the interface goes.
%
%   A C++ compiler supported by Matlab is needed (mex -setup C++), the same
%   one the library was built with.

% This file is part of the VERNIER Library.
%
% Copyright (c) 2018-2026 CNRS, ENSMM, UMLP.

here = fileparts(mfilename('fullpath'));
if nargin < 1 || isempty(libraryDir)
    libraryDir = here;
end
if nargin < 2 || isempty(outputDir)
    outputDir = here;
end

header = fullfile(here, 'VernierMatlab.hpp');
if ispc
    library = fullfile(libraryDir, 'vernier_matlab.lib');
elseif ismac
    library = fullfile(libraryDir, 'libvernier_matlab.dylib');
else
    library = fullfile(libraryDir, 'libvernier_matlab.so');
end
if exist(library, 'file') ~= 2
    error('vernier:build', 'The library %s was not found. Build the vernier_matlab target first.', library);
end

% the interface has to find the library at run time: Windows searches the PATH,
% the others get the directory recorded in the interface
options = {'Libraries', library, 'PackageName', 'vernier', 'OutputFolder', outputDir, ...
    'OverwriteExistingDefinitionFiles', true, 'Verbose', true};
if ispc
    setenv('PATH', [libraryDir pathsep getenv('PATH')]);
else
    options = [options, {'AdditionalLinkerFlags', ['-Wl,-rpath,' libraryDir]}];
end

macros = string.empty;
try
    clibgen.generateLibraryDefinition(header, options{:});
catch err
    % the parser of Matlab releases up to R2024a does not know the _FloatN types
    % of recent glibc headers, which these macros replace with the usual types
    if ~contains(err.message, '_Float')
        rethrow(err);
    end
    macros = ["_Float32=float", "_Float64=double", "_Float32x=double", ...
        "_Float64x=double", "_Float128=double"];
    clibgen.generateLibraryDefinition(header, options{:}, 'DefinedMacros', macros);
end

% clibgen comments out the definitions it could not complete, with placeholders
% to fill in: such a construct would silently vanish from the interface
definition = fullfile(outputDir, 'definevernier.m');
text = fileread(definition);
incomplete = regexp(text, '^\s*%\s*\w+\(.*<(SHAPE|MLTYPE|DIRECTION)>', 'match', 'lineanchors');
if ~isempty(incomplete)
    error('vernier:build', 'Some definitions in %s need completing, see the output of clibgen above:\n%s', ...
        definition, strjoin(incomplete, newline));
end

previous = cd(outputDir);
restore = onCleanup(@() cd(previous));
definition = definevernier;
if ~isempty(macros)
    % the compiler knows the types, and its own headers break with the macros
    definition.DefinedMacros = string.empty;
end
build(definition);
addpath(fullfile(outputDir, 'vernier'));
end
