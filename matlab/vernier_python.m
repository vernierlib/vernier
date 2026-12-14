function vernier_python(moduleDir, python)
%VERNIER_PYTHON Makes the pyvernier module importable from Matlab.
%
%   vernier_python(moduleDir) adds the directory holding the pyvernier module
%   (build/python after a CMake build) to the Python path of the session.
%
%   vernier_python(moduleDir, python) first selects the Python interpreter,
%   which must be the one the module was built for. Matlab only accepts this
%   before the first use of Python in the session, so it is skipped once
%   Python is loaded.
%
%   Everything else is plain Python from Matlab: py.pyvernier.<class>(...).

% This file is part of the VERNIER Library.
%
% Copyright (c) 2018-2026 CNRS, ENSMM, UMLP.

% the interpreter cannot change once loaded, and Matlab may then report it
% under another path (its framework on macOS), so it is only set beforehand
if nargin >= 2 && ~isempty(python) && pyenv().Status ~= "Loaded"
    pyenv('Version', python);
end

moduleDir = char(moduleDir);
if exist(moduleDir, 'dir') ~= 7
    error('vernier:python', 'The module directory %s does not exist.', moduleDir);
end
% multi-configuration generators (Visual Studio) put the module in a
% subdirectory named after the configuration
folders = {moduleDir, fullfile(moduleDir, 'Release'), fullfile(moduleDir, 'Debug')};
found = '';
for k = 1:numel(folders)
    if ~isempty(dir(fullfile(folders{k}, 'pyvernier*.so'))) || ~isempty(dir(fullfile(folders{k}, 'pyvernier*.pyd')))
        found = folders{k};
        break;
    end
end
if isempty(found)
    error('vernier:python', 'No pyvernier module in %s. Build the pyvernier target first.', moduleDir);
end

path = cellfun(@char, cell(py.sys.path), 'UniformOutput', false);
if ~any(strcmp(path, found))
    insert(py.sys.path, int32(0), found);
end

% on Windows, Python does not look for the DLLs a module needs on the PATH:
% the directories holding OpenCV are registered with it
if ispc
    for folder = strsplit(getenv('PATH'), pathsep)
        if ~isempty(folder{1}) && ~isempty(dir(fullfile(folder{1}, 'opencv_*.dll')))
            py.os.add_dll_directory(folder{1});
        end
    end
end
end
