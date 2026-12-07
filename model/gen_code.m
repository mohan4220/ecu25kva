function gen_code(names, mode)
%GEN_CODE  Generate C from each model into firmware/gen/<model>/.
%   gen_code() does every model; gen_code({'ecu_gov'}) just one. The shared
%   utility files (rtwtypes.h, the lookup routine ...) go to
%   firmware/gen/shared/. The generated files are committed, so the
%   firmware builds without MATLAB.
%
%   gen_code({}, 'check') generates every model into a scratch folder and
%   compares the result with firmware/gen instead of replacing it: the
%   flashed image is built from firmware/gen, so it must be what these
%   models generate. Only the stamp lines at the top of each file may
%   differ: when, from which model version, and, in a shared file, which
%   model first needed it. verify.sh --matlab runs it.
%
%   Each run starts from an empty work folder, so what is generated
%   depends on the models alone, never on an earlier run (decisions log
%   54). Constants stay in each model's own files (GenerateSharedConstants
%   off, lib/mb.m): generating one model cannot take another's away.
here = fileparts(mfilename('fullpath'));
addpath(fullfile(here, 'lib'));
check = nargin > 1 && strcmp(mode, 'check');
if nargin < 1 || isempty(names) || check, names = model_list(); end
gen = fullfile(fileparts(here), 'firmware', 'gen');
tmp = tempname;
work = fullfile(tmp, 'work');
if check
    fprintf('gen_code: generating the %d models to compare with firmware/gen\n', numel(names));
    out = fullfile(tmp, 'gen');
else
    out = gen;
end
% A model open in Simulink is generated as it is in memory: unsaved edits
% would reach the C but not the .slx, and closing it would lose them.
loaded = names(cellfun(@bdIsLoaded, names));
unsaved = loaded(cellfun(@(m) strcmp(get_param(m, 'Dirty'), 'on'), loaded));
if ~isempty(unsaved)
    error('gen_code:unsaved', ['gen_code: unsaved changes in %s. Save them, or close ' ...
        'without saving, then generate: the code must come from the saved model.'], ...
        strjoin(unsaved, ', '));
end
mkdir(work);
old = cd(work); restore = onCleanup(@() leave(old));
Simulink.fileGenControl('set', 'CacheFolder', work, 'CodeGenFolder', work, 'createDir', true);
for i = 1:numel(names)
    m = names{i};
    load_system(fullfile(here, [m '.slx']));
    slbuild(m);
    src = fullfile(work, [m '_ert_rtw']);
    dst = fullfile(out, m);
    if exist(dst, 'dir'), rmdir(dst, 's'); end
    mkdir(dst);
    for f = [dir(fullfile(src, '*.c')); dir(fullfile(src, '*.h'))]'
        if ~strcmp(f.name, 'rtmodel.h')       % only a sample main uses it
            copyfile(fullfile(src, f.name), dst);
        end
    end
    if ~any(strcmp(m, loaded))
        close_system(m, 0);                  % only what this run opened
    end
    fprintf('generated %s -> %s\n', m, dst);
end
sh = fullfile(work, 'slprj', 'ert', '_sharedutils');
dsh = fullfile(out, 'shared');
if numel(names) == numel(model_list()) && exist(dsh, 'dir')
    rmdir(dsh, 's');                         % every model: shared/ is exactly what they need
end
if ~exist(dsh, 'dir'), mkdir(dsh); end
for f = [dir(fullfile(sh, '*.c')); dir(fullfile(sh, '*.h'))]'
    copyfile(fullfile(sh, f.name), dsh);
end
% rtwtypes.h lands in each build folder; keep one copy in shared.
if ~exist(fullfile(dsh, 'rtwtypes.h'), 'file')
    copyfile(fullfile(work, [names{1} '_ert_rtw'], 'rtwtypes.h'), dsh);
end
for i = 1:numel(names)
    f = fullfile(out, names{i}, 'rtwtypes.h');
    if exist(f, 'file'), delete(f); end
end
clear restore                                % back out of the work folder before deleting it
bad = {};
if check
    bad = compare(out, gen);
end
rmdir(tmp, 's');
if ~isempty(bad)
    error('gen_code:check', ['gen_code: %d file(s) in firmware/gen are not what the models ' ...
        'generate:\n  %s\nPress Generate code (or run gen_code), then build and test.'], ...
        numel(bad), strjoin(bad, '\n  '));
end
if check
    fprintf('gen_code: firmware/gen is what the %d models generate\n', numel(names));
end
end

function leave(old)
% Back to the starting folder, and Simulink's own file settings: also when
% a model fails to generate.
cd(old);
Simulink.fileGenControl('reset');
end

function bad = compare(new, gen)
% The files of two generated trees that differ, ignoring the stamp lines.
a = files(new);
b = files(gen);
bad = {};
for k = setdiff(b, a)
    bad{end + 1} = [k{1} ' (in firmware/gen, not generated)']; %#ok<AGROW>
end
for k = setdiff(a, b)
    bad{end + 1} = [k{1} ' (generated, not in firmware/gen)']; %#ok<AGROW>
end
for k = intersect(a, b)
    if ~isequal(body(fullfile(new, k{1})), body(fullfile(gen, k{1})))
        bad{end + 1} = k{1}; %#ok<AGROW>
    end
end
end

function f = files(root)
% Every .c and .h under root, as 'model/file.c'.
d = [dir(fullfile(root, '**', '*.c')); dir(fullfile(root, '**', '*.h'))];
f = cell(1, numel(d));
for i = 1:numel(d)
    f{i} = regexprep(fullfile(d(i).folder, d(i).name), '^.*[\\/]gen[\\/]', '');
    f{i} = strrep(f{i}, '\', '/');
end
f = sort(f);
end

function t = body(p)
% A file's lines without the ones every regeneration changes.
t = strsplit(strrep(fileread(p), sprintf('\r'), ''), newline);
t = t(cellfun(@isempty, regexp(t, ['^\s*\*\s*(Model version|C/C\+\+ source code generated on|' ...
    'C source code generated on|Simulink Coder version|Code generation for model|' ...
    'Code generated for Simulink model)'], 'once')));
end
