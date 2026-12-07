function study_report(m)
%STUDY_REPORT  Embedded Coder's report for one model, for studying how its
%   blocks become C: each line of C links back to its block, each block to
%   its C, with the code's size and stack. Generated into a scratch folder;
%   firmware/gen is not touched, and the model is not changed.
%
%   study_report('ecu_gov')
here = fileparts(mfilename('fullpath'));
addpath(fullfile(here, 'lib'));
if bdIsLoaded(m)
    if strcmp(get_param(m, 'Dirty'), 'on')
        error('study_report:unsaved', 'study_report: %s has unsaved changes: save it first', m);
    end
    close_system(m, 0);
end
work = fullfile(tempdir, 'ecu25kva_report');
if exist(work, 'dir'), rmdir(work, 's'); end
mkdir(work);
old = cd(work); restore = onCleanup(@() cd(old));
Simulink.fileGenControl('set', 'CacheFolder', work, 'CodeGenFolder', work, 'createDir', true);
load_system(fullfile(here, [m '.slx']));
onoff = {'off', 'on'};
set_param(m, 'GenerateReport', 'on', 'IncludeHyperlinkInReport', 'on', ...
    'GenerateTraceInfo', 'on', 'GenerateCodeMetricsReport', 'on', ...
    'LaunchReport', onoff{usejava('desktop') + 1});     % opens it, in the desktop
slbuild(m);
close_system(m, 0);                          % the report settings are not saved
clear restore
Simulink.fileGenControl('reset');
fprintf('study_report: %s\n', fullfile(work, [m '_ert_rtw'], 'html'));
end
