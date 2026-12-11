function tune_gov(outdir, how)
%TUNE_GOV  The speed governor's two gains, tried on the whole ECU model.
%   Runs ecu25kva.slx five times, each with one pair of gains in the
%   governor (ecu_gov), through the same events: a start, 20 kW (the set's
%   rated load) switched on at 8 s and off again at 14 s. For each pair it
%   prints what a hand calculation predicts and what the whole model does,
%   and draws tune_gov_cases.png and tune_gov_terms.png in
%   model/test/tune (or outdir), with the numbers in tune_gov.txt. The
%   guide that explains them is docs/pid-tuning.md.
%
%   tune_gov                    the five runs, about a minute each
%   tune_gov([], 'redraw')      the numbers and pictures again from the
%                               last runs (kept in tempdir), no runs
%
%   The runs use copies of the models in a temporary folder: nothing in
%   model/ or firmware/gen changes.
here = fileparts(mfilename('fullpath'));
addpath(here, fullfile(here, 'lib'));
if nargin < 1 || isempty(outdir), outdir = fullfile(here, 'test', 'tune'); end
if ~exist(outdir, 'dir'), mkdir(outdir); end
kept = fullfile(tempdir, 'tune_gov_runs.mat');
E = engine(here);
if nargin >= 2 && strcmp(how, 'redraw')
    assert(isfile(kept), 'tune_gov: no runs kept yet; run tune_gov first');
    R = load(kept).R;
else
    R = run_all(here);
    save(kept, 'R');
end
for k = 1:numel(R), R(k).lin = predict(E, R(k).kp, R(k).ki); end
P = ecu_params();
gap = draw_terms(R(1), fullfile(outdir, 'tune_gov_terms.png'), P.FUEL_MAX_MG);
report(R, E, gap, fullfile(outdir, 'tune_gov.txt'));
draw_cases(R, fullfile(outdir, 'tune_gov_cases.png'));
end

function R = run_all(here)
assert(~bdIsLoaded('ecu25kva') && ~bdIsLoaded('ecu_gov'), ...
       'tune_gov: close ecu25kva and ecu_gov first (the runs load copies of them)');
P = ecu_params();
kp = P.GOV_KP; ki = P.GOV_KI;
C = {'today',   kp,     ki,     sprintf('today: Kp %g, Ki %g', kp, ki);
     'kp_low',  kp / 5, ki,     sprintf('Kp %g (a fifth): too little P', kp / 5);
     'ki_zero', kp,     0,      'Ki 0: P alone, no I';
     'ki_high', kp,     ki * 5, sprintf('Ki %g (five times): too much I', ki * 5);
     'kp_high', kp * 4, ki,     sprintf('Kp %g (four times): much more P', kp * 4)};
work = tempname; mkdir(work); mkdir(fullfile(work, 'lib')); mkdir(fullfile(work, 'test'));
copyfile(fullfile(here, '*.slx'), work);
Simulink.fileGenControl('set', 'CacheFolder', work, 'CodeGenFolder', work, 'createDir', true);
back = cd(work);
cleanup = onCleanup(@() restore(back, work));
load_system(fullfile(work, 'ecu25kva.slx'));
load_profile('ecu25kva');
set_param('ecu25kva/stop_sw', 'Time', '1e6');
set_param('ecu25kva', 'StopTime', '20');
save_system('ecu25kva');
load_system(fullfile(work, 'ecu_gov.slx'));
R = struct([]);
for k = 1:size(C, 1)
    set_param('ecu_gov/g_kp', 'Gain', mat2str(C{k, 2}, 9));
    set_param('ecu_gov/g_ki', 'Gain', mat2str(C{k, 3}, 9));
    save_system('ecu_gov');
    fprintf('run %d of %d: %s\n', k, size(C, 1), C{k, 4});
    out = sim('ecu25kva');
    r = measure(out);
    r.name = C{k, 1}; r.label = C{k, 4}; r.kp = C{k, 2}; r.ki = C{k, 3};
    R = [R, r]; %#ok<AGROW>
end
end

% ----------------------------------------------------------------------
function load_profile(m)
% the load: 0, 20 kW from 8 s, 0 again from 14 s; a table on the clock,
% as the model's other time profiles are, in place of the 8 s step
blk = [m '/load_kw'];
pos = get_param(blk, 'Position');
ph = get_param(blk, 'PortHandles');
ln = get_param(ph.Outport, 'Line');
dst = get_param(ln, 'DstPortHandle');
delete_line(ln); delete_block(blk);
add_block('simulink/Lookup Tables/1-D Lookup Table', blk, 'Position', pos, ...
    'BreakpointsForDimension1', '[0 8 8.001 14 14.001 100]', 'Table', '[0 0 20 20 0 0]', ...
    'ExtrapMethod', 'Clip', 'OutDataTypeStr', 'double');
add_line(m, 'clock/1', 'load_kw/1', 'autorouting', 'on');
ph = get_param(blk, 'PortHandles');
for d = dst(:)', add_line(m, ph.Outport, d, 'autorouting', 'on'); end
end

function r = measure(out)
g = @(n) out.get(n);
rpm = g('rpm'); t = rpm.Time; v = double(rpm.Data);
mode = g('mode');
r.t = t; r.rpm = v;
r.fuel = double(g('fuel_mg').Data); r.set = double(g('gov_set').Data);
r.load = double(g('load_kw').Data);
r.t_run = t(find(mode.Data == 3, 1));
r.pk_start = max(v(t < 8));
in = t >= 8 & t < 14;
r.dip = min(v(in));
r.t_dip = t(find(in & v == r.dip, 1)) - 8;
r.rec_on = recovery(t, v, 8, 14);
r.err_load = mean(v(t >= 13.5 & t < 14)) - 1500;
in = t >= 14 & t <= 20;
r.pk_rej = max(v(in));
r.rec_off = recovery(t, v, 14, 20);
r.running = mode.Data(end) == 3;
end

function tr = recovery(t, v, t0, t1)
% back inside 1500 +/- 15 rpm for good: the last moment outside, after t0
in = find(t >= t0 & t < t1);
out = in(abs(v(in) - 1500) > 15);
if isempty(out), tr = 0; elseif out(end) == in(end), tr = NaN; else, tr = t(out(end) + 1) - t0; end
end

function E = engine(here)
% the engine model's constants (firmware/sim/engine.py), as mdl_ecu25kva reads them
txt = fileread(fullfile(here, '..', 'firmware', 'sim', 'engine.py'));
for n = {'J', 'WORK_PER_MG', 'GEN_EFF'}
    s = regexp(txt, ['(?m)^' n{1} '\s*=\s*([0-9.eE+-]+)'], 'tokens', 'once');
    E.(n{1}) = str2double(s{1});
end
E.NCYL = 3;
rpm_per_rad = 60 / (2 * pi);
E.K = rpm_per_rad * E.WORK_PER_MG * E.NCYL / (4 * pi) / E.J;      % rpm/s for each mg more fuel
w = 1500 / rpm_per_rad;
E.T_LOAD = 20e3 / E.GEN_EFF / w;                                   % N m the engine must add for 20 kW
E.D = rpm_per_rad * E.T_LOAD / E.J;                                % rpm/s the load takes away
% for the fuller calculation, from the engine model in mdl_ecu25kva.m:
% the fuel delivered lags the command by 40 ms (its lag_in/lag_fb), friction
% is 10 + 0.006 x rpm N m, and the generator draws constant power, so its
% torque rises as the speed falls (that slope takes damping away)
E.TAU = 0.040;
E.FRIC_SLOPE = 0.006 * rpm_per_rad / E.J;                         % per s
E.LOAD_SLOPE = (20e3 / E.GEN_EFF) / (E.J * w^2);                  % per s, at 20 kW
end

function L = predict(E, kp, ki)
% the hand calculation: the engine as a pure inertia, the governor's PI,
% nothing else (no fuel lag, no friction slope, no limits)
L.wn = sqrt(E.K * ki);
if ki > 0, L.zeta = E.K * kp / (2 * L.wn); else, L.zeta = Inf; end   % P alone: no swing at all
dt = 1e-4; n = round(6 / dt); y = 0; x = 0; Y = zeros(n, 1);
for i = 1:n                                   % y: rpm below the setpoint; x: its integral
    dy = E.K * (-kp * y + ki * x) - E.D;
    y = y + dy * dt; x = x - y * dt; Y(i) = y;
end
L.dip = 1500 + min(Y);
far = find(abs(Y) > 15);
if isempty(far), L.rec = 0; elseif far(end) == n, L.rec = NaN; else, L.rec = far(end) * dt; end
% the fuller one, still linear: the fuel's lag and the slopes of the load
% and friction torques. The characteristic equation
% (s - a)(TAU s + 1) s + K (kp s + ki) = 0, a = what the slopes add to
% d(speed)/dt per rpm; its least-damped swing
a = E.LOAD_SLOPE - E.FRIC_SLOPE;
r = roots(conv(conv([1 -a], [E.TAU 1]), [1 0]) + [0 0 E.K * kp E.K * ki]);
r = r(abs(imag(r)) > 1e-9);
if isempty(r)
    L.zeta3 = Inf; L.f3 = 0;
else
    z = -real(r) ./ abs(r); [L.zeta3, j] = min(z); L.f3 = abs(imag(r(j))) / (2 * pi);
end
end

function report(R, E, gap, file)
fid = fopen(file, 'w');
c = onCleanup(@() fclose(fid));
w = @(varargin) both(fid, varargin{:});
w('The engine model: J %g kg m2, %g J per mg, 3 cylinders, generator %g\n', E.J, E.WORK_PER_MG, E.GEN_EFF);
w('  each mg more fuel speeds it up by K = %.2f rpm/s\n', E.K);
w('  20 kW at 1500 rpm needs %.1f N m more, which slows it by D = %.1f rpm/s\n\n', E.T_LOAD, E.D);
w('the fuller calculation adds the fuel''s %g ms lag, and slopes of %.3f /s (load) and %.3f /s (friction)\n\n', ...
  E.TAU * 1000, E.LOAD_SLOPE, E.FRIC_SLOPE);
w('%-36s %6s %6s %6s %5s | %6s %6s | %7s %7s | %6s %6s %6s %7s %7s %7s %4s\n', 'gains', 'wn', 'zeta', ...
  'zeta3', 'f3', 'dip', 'rec', 'run_s', 'start', 'dip', 't_dip', 'rec', 'err', 'peak', 'rec', 'run');
w('%-36s %6s %6s %6s %5s | %6s %6s | %7s %7s | %6s %6s %6s %7s %7s %7s %4s\n', '', 'rad/s', '', ...
  '', 'Hz', 'rpm', 's', 's', 'rpm', 'rpm', 's', 's', 'rpm', 'rpm', 's', '');
for r = R
    w('%-36s %6.2f %6.2f %6.2f %5.1f | %6.0f %6.2f | %7.2f %7.0f | %6.0f %6.2f %6.2f %7.1f %7.0f %7.2f %4d\n', ...
      r.label, r.lin.wn, r.lin.zeta, r.lin.zeta3, r.lin.f3, r.lin.dip, r.lin.rec, r.t_run, r.pk_start, ...
      r.dip, r.t_dip, r.rec_on, r.err_load, r.pk_rej, r.rec_off, r.running);
end
w(['\nleft: the hand calculation (wn, zeta, the dip and the recovery it predicts), with\n' ...
   'zeta3 and f3 the least-damped swing of the fuller one (lag and slopes; Inf: no swing);\n' ...
   'right: the whole model. start = highest speed before 8 s; dip = lowest after 20 kW at 8 s;\n' ...
   'rec = seconds until back inside 1500 +/- 15 rpm for good (NaN: not back); err = mean\n' ...
   'speed error under load, 13.5-14 s; peak = highest after the load is dropped at 14 s;\n' ...
   'run = 1 if the engine is still running at 20 s.\n']);
w(['\nThe P and I parts drawn for the first run are the governor''s own arithmetic on the\n' ...
   'logged speed and setpoint; their sum, limited to 0-45 mg, is within %.2f mg of the\n' ...
   'fuel the model logged, 7.5-11 s.\n'], gap);
end

function both(fid, varargin)
fprintf(varargin{:});
fprintf(fid, varargin{:});
end

% ----------------------------------------------------------------------
function draw_cases(R, file)
ink = [25 25 25] / 255; sub = [102 102 102] / 255;
blue = [37 125 224] / 255; ref = [0.66 0.66 0.66]; red = [220 60 61] / 255;
f = figure('Visible', 'off', 'Units', 'pixels', 'Position', [0 0 1000 1250]);
theme(f, 'light');
tl = tiledlayout(f, numel(R), 1, 'TileSpacing', 'compact', 'Padding', 'compact');
xl = [7 20];
lo = inf; hi = -inf;
for r = R
    s = r.t >= xl(1);
    lo = min(lo, min(r.rpm(s))); hi = max(hi, max(r.rpm(s)));
end
yl = [floor((lo - 10) / 10) * 10, max(1660, ceil((hi + 10) / 10) * 10)];
ax = nexttile(tl);
plot(ax, R(1).t, R(1).load, 'Color', ink, 'LineWidth', 1.5);
frame(ax, xl, [-2 24], 'load (kW)', ink, sub);
title(ax, 'The same events for every pair of gains: 20 kW on at 8 s, off at 14 s', 'Color', ink, ...
      'FontWeight', 'normal', 'Interpreter', 'none');
for k = 2:numel(R)
    ax = nexttile(tl);
    hold(ax, 'on');
    yline(ax, 1500, ':', 'Color', sub);
    yline(ax, 1650, '--', 'overspeed trip 1650', 'Color', red, 'LabelHorizontalAlignment', 'left', ...
          'FontSize', 8, 'Interpreter', 'none');
    a = plot(ax, R(1).t, R(1).rpm, 'Color', ref, 'LineWidth', 1.5);
    b = plot(ax, R(k).t, R(k).rpm, 'Color', blue, 'LineWidth', 1.5);
    frame(ax, xl, yl, 'speed (rpm)', ink, sub);
    legend(ax, [a b], {R(1).label, R(k).label}, 'Location', 'northwest', 'Interpreter', 'none', ...
           'Box', 'off', 'TextColor', ink, 'FontSize', 9);
end
xlabel(ax, 'time (s)', 'Color', sub);
exportgraphics(f, file, 'Resolution', 150);
close(f);
end

function gap = draw_terms(r, file, fuel_max)
ink = [25 25 25] / 255; sub = [102 102 102] / 255;
blue = [37 125 224] / 255; orange = [244 114 48] / 255;
f = figure('Visible', 'off', 'Units', 'pixels', 'Position', [0 0 1000 700]);
theme(f, 'light');
tl = tiledlayout(f, 2, 1, 'TileSpacing', 'compact', 'Padding', 'compact');
xl = [7.5 11];
% the governor's own arithmetic (govern.c), from 7.5 s, when nothing is
% at a limit and the integral is the fuel less the P part
err = r.set - r.rpm; p = r.kp * err;
dt = r.t(2) - r.t(1);
k0 = find(r.t >= xl(1), 1);
i = nan(size(r.t)); i(k0) = r.fuel(k0) - p(k0);
for k = k0 + 1:numel(r.t)
    i(k) = min(max(i(k - 1) + r.ki * err(k) * dt, 0), fuel_max);
end
s = r.t >= xl(1) & r.t <= xl(2);
gap = max(abs(min(max(i(s) + p(s), 0), fuel_max) - r.fuel(s)));
ax = nexttile(tl);
hold(ax, 'on');
a = plot(ax, r.t, r.set, ':', 'Color', sub, 'LineWidth', 1.2);
b = plot(ax, r.t, r.rpm, 'Color', ink, 'LineWidth', 1.5);
frame(ax, xl, [1420 1520], 'speed (rpm)', ink, sub);
legend(ax, [a b], {'setpoint', 'speed'}, 'Location', 'southeast', 'Box', 'off', 'TextColor', ink);
title(ax, sprintf('%s: 20 kW switched on at 8 s', r.label), 'Color', ink, 'FontWeight', 'normal', ...
      'Interpreter', 'none');
ax = nexttile(tl);
hold(ax, 'on');
a = plot(ax, r.t, r.fuel, 'Color', ink, 'LineWidth', 1.5);
b = plot(ax, r.t, p, 'Color', blue, 'LineWidth', 1.5);
c = plot(ax, r.t, i, 'Color', orange, 'LineWidth', 1.5);
frame(ax, xl, [-2 max([r.fuel(s); i(s) + p(s)]) + 4], 'fuel (mg per injection)', ink, sub);
yline(ax, fuel_max, '--', sprintf('fuel limit %g mg', fuel_max), 'Color', sub, ...
      'LabelHorizontalAlignment', 'right', 'FontSize', 8);
legend(ax, [a b c], {'fuel = P part + I part, within 0-45 mg', sprintf('P part = %g x error', r.kp), ...
       sprintf('I part: adds %g x error every second', r.ki)}, 'Location', 'east', 'Box', 'off', 'TextColor', ink);
xlabel(ax, 'time (s)', 'Color', sub);
exportgraphics(f, file, 'Resolution', 150);
close(f);
end

function frame(ax, xl, yl, yname, ink, sub)
xlim(ax, xl); ylim(ax, yl);
ylabel(ax, yname, 'Color', sub);
set(ax, 'XColor', sub, 'YColor', sub, 'Box', 'off', 'GridColor', [0.85 0.85 0.85], 'GridAlpha', 1);
grid(ax, 'on');
ax.Title.Color = ink;
end

function restore(back, work)
% close only the copies (the runs load every referenced model from work)
for m = find_system('type', 'block_diagram')'
    if startsWith(get_param(m{1}, 'FileName'), work), close_system(m{1}, 0); end
end
cd(back);
Simulink.fileGenControl('reset');
warning('off', 'MATLAB:rmpath:DirNotFound');
rmpath(work, fullfile(work, 'lib'), fullfile(work, 'test'));
warning('on', 'MATLAB:rmpath:DirNotFound');
rmdir(work, 's');
end
