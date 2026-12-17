function explain_gov(outdir)
%EXPLAIN_GOV  The speed governor model, ecu_gov, taken apart for its guide.
%   docs/governor-model-guide.md explains ecu_gov.slx block by block. This
%   script makes that guide's pictures and checks its numbers:
%     1. draws the model as it is saved (ecu_gov.png);
%     2. the worked example: each number the guide works out by hand,
%        against what the model computes from the same inputs, and the
%        model against govern.c's arithmetic at every tick;
%     3. the clamp on the integral (anti-windup), drawn (gov_windup.png);
%     4. the governor in a closed loop with the speed equations of the
%        whole model's engine: 20 kW on and off, isochronous and with
%        droop (gov_loop.png);
%     5. the governor's C, generated again into a scratch folder, against
%        firmware/gen/ecu_gov; single precision only.
%   The numbers go to explain_gov.txt beside the pictures, in
%   model/test/gov (or outdir). The harnesses and the generated code live
%   in a temporary folder: nothing in model/ or firmware/ changes.
%   Ends in an error if any check fails.
here = fileparts(mfilename('fullpath'));
addpath(here, fullfile(here, 'lib'));
if nargin < 1 || isempty(outdir), outdir = fullfile(here, 'test', 'gov'); end
if ~exist(outdir, 'dir'), mkdir(outdir); end
m = 'ecu_gov';
opened = ~bdIsLoaded(m);
if ~opened
    assert(strcmp(get_param(m, 'Dirty'), 'off'), ...
        'explain_gov: ecu_gov has unsaved changes; save or close it first');
end
work = tempname; mkdir(work);
Simulink.fileGenControl('set', 'CacheFolder', work, 'CodeGenFolder', work, 'createDir', true);
back = cd(work);
cleanup = onCleanup(@() leave(back, work, m, opened));
load_system(fullfile(here, [m '.slx']));
P = ecu_params();
txt = {};
n_fail = 0;

% ---- 1. the model as saved
print(['-s' m], '-dpng', '-r110', fullfile(outdir, 'ecu_gov.png'));
say('picture: %s', fullfile(outdir, 'ecu_gov.png'));

% ---- 2. the worked example, by hand against the model
h = harness_open(m);
say('');
say('-- the worked example (by hand | the model)');

% RUN entry: 30 mg (the cranking fuel), the engine at 450 rpm
u = inputs(450 * ones(2200, 1), 'fuel0', P.FUEL_START_MG, 'rpm0', 450);
[f, s] = both_ways(u, 'RUN entry at 450 rpm, 30 mg');
near(s(1), 450.5, 1e-4, 'first tick: setpoint 450 + 0.5 = 450.5 rpm');
near(f(1), 30.251, 1e-4, 'first tick: fuel 30 + 2 x 0.5 x 0.001 + 0.5 x 0.5 = 30.251 mg (bumpless)');
near(s(1001), 950.5, 1e-4, 'after 1 s: setpoint 450 + 0.5 x 1001 = 950.5 rpm (500 rpm/s)');
k = find(s >= P.GOV_RPM_SET, 1);
near((k - 1) * P.DT, 2.099, 1e-9, sprintf('setpoint reaches 1500 rpm at tick %d, t = (1500 - 450) / 500 = 2.099 s', k));
u = inputs(450 * ones(10, 1), 'fuel0', P.FUEL_START_MG, 'rpm0', 1500);
f = both_ways(u, 'the same, with no ramp');
near(f(1), 45, 0, 'no ramp: error 1050 rpm, P part 525 mg, fuel held at the 45 mg limit');

% steady at 20 kW (34 mg, 1500 rpm); the speed 10 rpm low for 1 s, then 10 rpm high
rpm = [1490 * ones(1000, 1); 1510 * ones(1000, 1)];
u = inputs(rpm, 'fuel0', 34, 'rpm0', 1500);
[f, s, I] = both_ways(u, '10 rpm low for 1 s, then 10 rpm high');
near(f(1), 39.02, 1e-4, 'first tick: error 10 rpm; I 34 + 2 x 10 x 0.001 = 34.02; fuel 34.02 + 0.5 x 10 = 39.02 mg');
check(all(s == P.GOV_RPM_SET), 'the setpoint stays at 1500 rpm (already there)');
k = find(f >= P.FUEL_MAX_MG, 1);
near((k - 1) * P.DT, 0.299, 0.002, sprintf('fuel reaches 45 mg at t = %.3f s: 34 + 0.02 x k + 5 = 45, k = 300', (k - 1) * P.DT));
k = find(I >= P.FUEL_MAX_MG, 1);
near((k - 1) * P.DT, 0.549, 0.002, sprintf('the I part reaches its 45 mg clamp at t = %.3f s (k = 550)', (k - 1) * P.DT));
near(f(1001), 39.98, 1e-3, 'at 1 s the speed is 10 rpm high: fuel 45 - 0.02 - 5 = 39.98 mg at once');
[f0, ~, I0] = replica(u, P, false);
near(I0(1000), 54, 1e-3, 'without the clamp the I part would have reached 34 + 20 = 54 mg');
k = find(f0(1001:end) < P.FUEL_MAX_MG, 1) + 1000;
near((k - 1) * P.DT, 1.200, 0.002, sprintf(['without the clamp the fuel stays at 45 mg until t = %.3f s: ' ...
     '0.2 s of full fuel with the speed already high'], (k - 1) * P.DT));
draw_windup(u, f, I, f0, I0, P, fullfile(outdir, 'gov_windup.png'));
say('picture: %s', fullfile(outdir, 'gov_windup.png'));

% droop: the target falls 4 % between no fuel and the rated 34 mg
u = inputs(1440 * ones(1000, 1), 'droop', 1, 'fuel0', 34, 'rpm0', 1500);
f = both_ways(u, 'droop on, 34 mg, 1440 rpm');
near(f(end), 34, 0.01, 'droop: at 34 mg the target is 1500 x (1 - 0.04) = 1440 rpm; held there, the fuel stays 34 mg');
u = inputs(1470 * ones(1000, 1), 'droop', 1, 'fuel0', 17, 'rpm0', 1500);
f = both_ways(u, 'droop on, 17 mg, 1470 rpm');
near(f(end), 17, 0.01, 'droop: at 17 mg the target is 1500 x (1 - 0.02) = 1470 rpm');

% idle: the setpoint stops at 1000 rpm, then ramps on when idle ends
u = inputs(1000 * ones(2100, 1), 'idle', [ones(1000, 1); zeros(1100, 1)], 'fuel0', 10, 'rpm0', 700);
[~, s] = both_ways(u, 'idle for 1 s from 700 rpm, then rated');
k = find(s >= P.GOV_IDLE_RPM, 1);
near((k - 1) * P.DT, 0.599, 1e-9, sprintf('idle: the setpoint stops at 1000 rpm at t = %.3f s', (k - 1) * P.DT));
check(all(s(k:1000) == P.GOV_IDLE_RPM), 'idle: and stays there while idle is on');
k = find(s >= P.GOV_RPM_SET, 1);
near((k - 1) * P.DT, 1.999, 1e-9, sprintf('idle off at 1 s: the setpoint ramps on, 1500 rpm at t = %.3f s', (k - 1) * P.DT));
close_system(h, 0);

% ---- 4. closed loop with the whole model's engine speed equations
say('');
say('-- closed loop: the governor and the engine''s speed equations (20 kW on at 1 s, off at 4 s)');
E = engine(here);
L = loop_open(m, E);
R = struct([]);
for d = [0 1]
    % each run starts steady with no load: 1500 rpm, or the droop's own speed
    [n0, m0] = steady(E, P, d);
    set_param([L '/droop'], 'Value', num2str(d));
    set_param([L '/omega_i'], 'InitialCondition', mb.num(n0 * 2 * pi / 60));
    set_param([L '/lag_z'], 'InitialCondition', mb.num(m0));
    set_param([L '/fuel0'], 'Value', mb.num(m0));
    set_param([L '/rpm0'], 'Value', mb.num(n0));
    out = sim(L);
    g = @(n) double(out.yout.get(n).Values.Data(:));
    r.t = out.yout.get('rpm').Values.Time(:);
    r.rpm = g('rpm'); r.fuel = g('fuel'); r.set = g('set'); r.load = g('load_kw'); r.droop = d;
    R = [R, r]; %#ok<AGROW>
end
close_system(L, 0);
iso = R(1); dr = R(2);
t = iso.t;
on = t >= 1 & t < 4; off = t >= 4;
[lo, i] = min(iso.rpm(on)); ton = t(on);
[hi, j] = min(-iso.rpm(off)); hi = -hi; toff = t(off);
say('start: %.1f rpm, %.3f mg (friction alone: 19 N m / 4.655 N m per mg = 4.081 mg)', iso.rpm(1), iso.fuel(1));
say('isochronous: dip to %.1f rpm at %.3f s after the step; back inside +/-15 rpm %.3f s after it', ...
    lo, ton(i) - 1, recovery(t, iso.rpm, 1, 4));
say('isochronous: under load %.1f rpm, %.2f mg; after the load comes off, up to %.1f rpm at %.3f s, back in %.3f s', ...
    mean(iso.rpm(t >= 3.5 & t < 4)), mean(iso.fuel(t >= 3.5 & t < 4)), hi, toff(j) - 4, recovery(t, iso.rpm, 4, 7));
fl = mean(iso.fuel(t >= 3.5 & t < 4));
near(fl, 34.47, 0.05, sprintf('isochronous fuel under 20 kW %.2f mg: (19 + 141.5) N m / 4.655 = 34.47 mg', fl));
near(mean(iso.rpm(t >= 3.5 & t < 4)), 1500, 0.5, 'isochronous: back at 1500 rpm under load (the I part removes the error)');
sd = mean(dr.rpm(t >= 3.5 & t < 4));
s0 = mean(dr.rpm(t >= 0.5 & t < 1));
say('droop: no load %.1f rpm, %.3f mg; 20 kW %.1f rpm (%.2f %% below 1500; %.2f %% of 1500 below no load), %.2f mg', ...
    s0, mean(dr.fuel(t >= 0.5 & t < 1)), sd, 100 * (1500 - sd) / 1500, 100 * (s0 - sd) / 1500, ...
    mean(dr.fuel(t >= 3.5 & t < 4)));
[lo, i] = min(dr.rpm(on));
say('droop: dip to %.1f rpm at %.3f s after the step; after the load comes off, up to %.1f rpm', ...
    lo, ton(i) - 1, max(dr.rpm(off)));
near(s0, 1492.8, 0.2, sprintf('droop: no load at %.1f rpm (by hand 1500 x (1 - 0.04 x 4.07 / 34) = 1492.8)', s0));
near(sd, 1437.0, 1.0, sprintf('droop: settles at %.1f rpm under 20 kW (by hand 1437: the load needs 35.7 mg there)', sd));
draw_loop(R, fullfile(outdir, 'gov_loop.png'));
say('picture: %s', fullfile(outdir, 'gov_loop.png'));

% ---- 5. the C, generated again
say('');
say('-- code generation');
slbuild(m);
gen = fullfile(here, '..', 'firmware', 'gen', m);
for d = dir(fullfile(gen, '*.*'))'
    if d.isdir, continue; end
    a = body(fullfile(work, [m '_ert_rtw'], d.name));
    b = body(fullfile(gen, d.name));
    check(isequal(a, b), sprintf('%s generated again = firmware/gen/%s/%s (stamp lines aside)', d.name, m, d.name));
end
src = [fileread(fullfile(gen, [m '.c'])) fileread(fullfile(gen, [m '.h']))];
check(isempty(regexp(src, '\<(double|real_T)\>', 'once')), 'the governor''s C uses no double precision');

fid = fopen(fullfile(outdir, 'explain_gov.txt'), 'w');
fprintf(fid, '%s\n', txt{:});
fclose(fid);
if n_fail > 0
    error('explain_gov: %d check(s) failed', n_fail);
end
fprintf('explain_gov: all checks pass; numbers in %s\n', fullfile(outdir, 'explain_gov.txt'));

    function say(varargin)
        line = sprintf(varargin{:});
        fprintf('%s\n', line);
        txt{end + 1} = line;
    end

    function check(ok, msg)
        if ok, say('PASS  %s', msg); else, say('FAIL  %s', msg); n_fail = n_fail + 1; end
    end

    function near(v, want, tol, msg)
        check(abs(double(v) - want) <= tol, sprintf('%s [model %.6g]', msg, double(v)));
    end

    function [f, s, I] = both_ways(u, name)
        % the model, and govern.c's arithmetic step by step: they must agree at every tick
        [f, s] = run_h(h, u);
        [fr, sr, I] = replica(u, P, true);
        check(isequal(single(f), fr) && isequal(single(s), sr), ...
            sprintf('%s: the model = govern.c''s arithmetic at all %d ticks', name, numel(f)));
    end
end

% ----------------------------------------------------------------------
function h = harness_open(m)
% ecu_gov in a Model block, its six inputs from root inports (driven by a
% Dataset), its two outputs logged by name
h = 'gov_h';
new_system(h);
mb.config(h);
set_param(h, 'SaveOutput', 'on', 'OutputSaveName', 'yout', 'SaveFormat', 'Dataset', ...
    'LoadExternalInput', 'on');
add_block('simulink/Ports & Subsystems/Model', [h '/gov'], 'ModelName', m, 'SimulationMode', 'Normal');
nin = {'rpm', 'single'; 'droop', 'uint8'; 'rst', 'uint8'; 'fuel0', 'single'; 'rpm0', 'single'; 'idle', 'uint8'};
for i = 1:size(nin, 1)
    add_block('simulink/Sources/In1', [h '/' nin{i, 1}], 'OutDataTypeStr', nin{i, 2}, ...
        'SampleTime', '0.001', 'Interpolate', 'off');
    add_line(h, [nin{i, 1} '/1'], sprintf('gov/%d', i));
end
ph = get_param([h '/gov'], 'PortHandles');
nout = {'fuel', 'set'};
for i = 1:2
    add_block('simulink/Sinks/Out1', [h '/' nout{i}]);
    add_line(h, sprintf('gov/%d', i), [nout{i} '/1']);
    set_param(ph.Outport(i), 'Name', nout{i});
end
end

function u = inputs(rpm, varargin)
% the six inputs, one row per 1 ms tick; rst on the first tick only
n = numel(rpm);
u.rpm = rpm(:); u.droop = zeros(n, 1); u.rst = [1; zeros(n - 1, 1)];
u.fuel0 = zeros(n, 1); u.rpm0 = zeros(n, 1); u.idle = zeros(n, 1);
for k = 1:2:numel(varargin)
    v = varargin{k + 1};
    if isscalar(v), v = v * ones(n, 1); end
    u.(varargin{k}) = v(:);
end
end

function [f, s] = run_h(h, u)
n = numel(u.rpm);
t = (0:n - 1)' * 0.001;
ds = Simulink.SimulationData.Dataset;
ds = ds.addElement(timeseries(single(u.rpm), t), 'rpm');
ds = ds.addElement(timeseries(uint8(u.droop), t), 'droop');
ds = ds.addElement(timeseries(uint8(u.rst), t), 'rst');
ds = ds.addElement(timeseries(single(u.fuel0), t), 'fuel0');
ds = ds.addElement(timeseries(single(u.rpm0), t), 'rpm0');
ds = ds.addElement(timeseries(uint8(u.idle), t), 'idle');
in = Simulink.SimulationInput(h);
in = in.setExternalInput(ds);
in = in.setModelParameter('StopTime', mat2str(t(end), 9));
r = sim(in);
fy = r.yout.get('fuel').Values; sy = r.yout.get('set').Values;
assert(numel(fy.Time) == n && max(abs(fy.Time - t)) < 1e-9, 'explain_gov: the harness did not run every tick');
f = double(fy.Data(:)); s = double(sy.Data(:));
end

function [f, s, I] = replica(u, P, clamp)
% govern.c's gov_reset and gov_step, in single precision, tick by tick
% (clamp false: the same without the integral's clamp, to show what it does)
c = @single;
n = numel(u.rpm);
f = zeros(n, 1, 'single'); s = f; I = f;
fuel = c(0); set = c(0); integ = c(0);
for k = 1:n
    if u.rst(k)
        fuel = c(u.fuel0(k)); integ = fuel; set = min(c(u.rpm0(k)), c(P.GOV_RPM_SET));
    end
    if u.idle(k), top = c(P.GOV_IDLE_RPM); else, top = c(P.GOV_RPM_SET); end
    set = max(min(set + c(P.GOV_RAMP_RPM_S) * c(P.DT), top), c(0));
    if u.idle(k)
        tgt = c(P.GOV_IDLE_RPM);
    elseif u.droop(k)
        tgt = c(P.GOV_RPM_SET) * (c(1) - c(P.GOV_DROOP) * fuel / c(P.FUEL_RATED_MG));
    else
        tgt = c(P.GOV_RPM_SET);
    end
    err = min(set, tgt) - c(u.rpm(k));
    integ = integ + c(P.GOV_KI) * err * c(P.DT);
    if clamp, integ = min(max(integ, c(0)), c(P.FUEL_MAX_MG)); end
    fuel = min(max(integ + c(P.GOV_KP) * err, c(0)), c(P.FUEL_MAX_MG));
    f(k) = fuel; s(k) = set; I(k) = integ;
end
end

function E = engine(here)
% the engine model's constants (firmware/sim/engine.py), as mdl_ecu25kva reads them
txt = fileread(fullfile(here, '..', 'firmware', 'sim', 'engine.py'));
for n = {'J', 'WORK_PER_MG', 'GEN_EFF', 'AVR_KNEE_RPM'}
    s = regexp(txt, ['(?m)^' n{1} '\s*=\s*([0-9.eE+-]+)'], 'tokens', 'once');
    E.(n{1}) = str2double(s{1});
end
E.NCYL = 3;
end

function L = loop_open(m, E)
% the governor driving the speed part of the whole model's plant
% (mdl_ecu25kva.m, PLANT): the fuel's 40 ms lag, the torques, the
% rotating mass; no starter, rail or crank sensor. It starts steady at
% 1500 rpm with no load.
S = 'single';
L = 'gov_loop_h';
new_system(L);
mb.config(L);
set_param(L, 'StopTime', '7', 'SaveOutput', 'on', 'OutputSaveName', 'yout', 'SaveFormat', 'Dataset');
w0 = 1500 * 2 * pi / 60;
t_mg = E.WORK_PER_MG * E.NCYL / (4 * pi);                  % N m per mg
m0 = (10 + 0.006 * 1500) / t_mg;                            % fuel against friction alone
add_block('simulink/Ports & Subsystems/Model', [L '/gov'], 'ModelName', m, 'SimulationMode', 'Normal');
mb.k(L, 'droop', 0, 'uint8');
add_block('simulink/Sources/Step', [L '/rst_t'], 'Time', '0.001', 'Before', '1', 'After', '0', ...
    'SampleTime', '0.001');
mb.b(L, 'rst', 'simulink/Signal Attributes/Data Type Conversion', 'OutDataTypeStr', 'uint8');
mb.l(L, 'rst_t/1', 'rst/1');
mb.k(L, 'fuel0', m0, S); mb.k(L, 'rpm0', 1500, S); mb.k(L, 'idle', 0, 'uint8');
a = exp(-1/40);
mb.b(L, 'lag_in', 'simulink/Math Operations/Gain', 'Gain', mb.num(1 - a));
mb.b(L, 'lag_z', 'simulink/Discrete/Unit Delay', 'InitialCondition', mb.num(m0), 'SampleTime', '0.001');
mb.b(L, 'lag_fb', 'simulink/Math Operations/Gain', 'Gain', mb.num(a));
mb.b(L, 'fuel_lag', 'simulink/Math Operations/Sum', 'Inputs', '++');
eng = sprintf([ ...
 'function domega = engine(omega, fuel_mg, load_kw)\n' ...
 '%%#codegen\n' ...
 'rpm = omega * single(60 / (2*pi));\n' ...
 't_ind = single(%s) * fuel_mg * single(%d) / single(4*pi);\n' ...
 't_fric = single(10) + single(0.006) * rpm;\n' ...
 'roll = min(single(1), (rpm / single(%s))^2);\n' ...
 't_load = load_kw * single(1000) * roll / single(%s) / max(omega, single(1));\n' ...
 'domega = (t_ind - t_fric - t_load) / single(%s);\n'], ...
 mb.num(E.WORK_PER_MG), E.NCYL, mb.num(E.AVR_KNEE_RPM), mb.num(E.GEN_EFF), mb.num(E.J));
mfun(L, 'Engine', eng, containers.Map({'omega', 'fuel_mg', 'load_kw', 'domega'}, {S, S, S, S}));
mb.b(L, 'omega_i', 'simulink/Discrete/Discrete-Time Integrator', 'gainval', '1', ...
    'IntegratorMethod', 'Integration: Forward Euler', 'SampleTime', '0.001', ...
    'InitialCondition', mb.num(w0), 'LimitOutput', 'on', 'LowerSaturationLimit', '0', ...
    'UpperSaturationLimit', '400', 'OutDataTypeStr', S);
mb.b(L, 'rpm_g', 'simulink/Math Operations/Gain', 'Gain', mb.num(60 / (2*pi)));
add_block('simulink/Sources/Clock', [L '/clock']);
mb.b(L, 'load_kw_t', 'simulink/Lookup Tables/1-D Lookup Table', ...
    'BreakpointsForDimension1', '[0 1 1.001 4 4.001 100]', 'Table', '[0 0 20 20 0 0]', ...
    'ExtrapMethod', 'Clip');
mb.b(L, 'load_s', 'simulink/Signal Attributes/Data Type Conversion', 'OutDataTypeStr', S);
for o = {'rpm', 'fuel', 'set', 'load_kw'}, mb.out(L, o{1}, 'Inherit: auto'); end
mb.l(L, 'rpm_g/1', 'gov/1', 'rpm/1');
mb.l(L, 'droop/1', 'gov/2'); mb.l(L, 'rst/1', 'gov/3'); mb.l(L, 'fuel0/1', 'gov/4');
mb.l(L, 'rpm0/1', 'gov/5'); mb.l(L, 'idle/1', 'gov/6');
mb.l(L, 'gov/1', 'lag_in/1', 'fuel/1'); mb.l(L, 'gov/2', 'set/1');
mb.l(L, 'lag_in/1', 'fuel_lag/1'); mb.l(L, 'lag_fb/1', 'fuel_lag/2');
mb.l(L, 'fuel_lag/1', 'lag_z/1', 'Engine/2'); mb.l(L, 'lag_z/1', 'lag_fb/1');
mb.l(L, 'clock/1', 'load_kw_t/1'); mb.l(L, 'load_kw_t/1', 'load_s/1');
mb.l(L, 'load_s/1', 'Engine/3', 'load_kw/1');
mb.l(L, 'Engine/1', 'omega_i/1'); mb.l(L, 'omega_i/1', 'Engine/1', 'rpm_g/1');
nm = {'gov', 1, 'fuel'; 'gov', 2, 'set'; 'rpm_g', 1, 'rpm'; 'load_s', 1, 'load_kw'};
for i = 1:size(nm, 1)
    ph = get_param([L '/' nm{i, 1}], 'PortHandles');
    set_param(ph.Outport(nm{i, 2}), 'Name', nm{i, 3});
end
end

function [n, m] = steady(E, P, droop)
% no load: the fuel friction needs at the speed, and with droop the speed
% the target gives for that fuel (a few rounds of each settle it)
t_mg = E.WORK_PER_MG * E.NCYL / (4 * pi);
n = P.GOV_RPM_SET;
for k = 1:20
    m = (10 + 0.006 * n) / t_mg;
    if droop, n = P.GOV_RPM_SET * (1 - P.GOV_DROOP * m / P.FUEL_RATED_MG); end
end
end

function tr = recovery(t, v, t0, t1)
% back inside 1500 +/- 15 rpm for good: the last moment outside, after t0
in = find(t >= t0 & t < t1);
out = in(abs(v(in) - 1500) > 15);
if isempty(out), tr = 0; elseif out(end) == in(end), tr = NaN; else, tr = t(out(end) + 1) - t0; end
end

function t = body(p)
% a generated file's lines without the stamp lines (as gen_code compares)
t = strsplit(strrep(fileread(p), sprintf('\r'), ''), newline);
t = t(cellfun(@isempty, regexp(t, ['^\s*\*\s*(Model version|C/C\+\+ source code generated on|' ...
    'C source code generated on|Simulink Coder version|Code generation for model|' ...
    'Code generated for Simulink model)'], 'once')));
end

function draw_windup(u, f, I, f0, I0, P, file)
ink = [25 25 25] / 255; sub = [102 102 102] / 255;
blue = [37 125 224] / 255; orange = [244 114 48] / 255;
t = (0:numel(f) - 1)' * P.DT;
p = P.GOV_KP * (P.GOV_RPM_SET - u.rpm);
fig = figure('Visible', 'off', 'Units', 'pixels', 'Position', [0 0 1000 700]);
theme(fig, 'light');
tl = tiledlayout(fig, 2, 1, 'TileSpacing', 'compact', 'Padding', 'compact');
ax = nexttile(tl); hold(ax, 'on');
a = plot(ax, t, P.GOV_RPM_SET * ones(size(t)), ':', 'Color', sub, 'LineWidth', 1.2);
b = plot(ax, t, u.rpm, 'Color', ink, 'LineWidth', 1.5);
frame(ax, [0 2], [1480 1520], 'speed (rpm)', sub);
legend(ax, [a b], {'setpoint 1500', 'speed given to the model'}, 'Location', 'northwest', 'Box', 'off', 'TextColor', ink);
title(ax, 'The governor alone: 34 mg at 1500 rpm, then the speed 10 rpm low for 1 s, then 10 rpm high', ...
      'Color', ink, 'FontWeight', 'normal');
ax = nexttile(tl); hold(ax, 'on');
c1 = plot(ax, t, f0, '--', 'Color', ink, 'LineWidth', 1.2);
c2 = plot(ax, t, I0, '--', 'Color', orange, 'LineWidth', 1.2);
d1 = plot(ax, t, p, 'Color', blue, 'LineWidth', 1.5);
d2 = plot(ax, t, I, 'Color', orange, 'LineWidth', 1.5);
d3 = plot(ax, t, f, 'Color', ink, 'LineWidth', 1.8);
yline(ax, P.FUEL_MAX_MG, ':', sprintf('fuel limit %g mg', P.FUEL_MAX_MG), 'Color', sub, ...
      'LabelHorizontalAlignment', 'left', 'FontSize', 8);
frame(ax, [0 2], [-8 58], 'fuel (mg per injection)', sub);
legend(ax, [d3 d1 d2 c1 c2], {'fuel (the model''s output)', 'P part = 0.5 x error', ...
       'I part, clamped to 0-45 mg', 'fuel without the clamp', 'I part without the clamp'}, ...
       'Location', 'southoutside', 'Box', 'off', 'TextColor', ink, 'NumColumns', 3);
xlabel(ax, 'time (s)', 'Color', sub);
exportgraphics(fig, file, 'Resolution', 150);
close(fig);
end

function draw_loop(R, file)
ink = [25 25 25] / 255; sub = [102 102 102] / 255;
blue = [37 125 224] / 255; orange = [244 114 48] / 255;
fig = figure('Visible', 'off', 'Units', 'pixels', 'Position', [0 0 1000 900]);
theme(fig, 'light');
tl = tiledlayout(fig, 3, 1, 'TileSpacing', 'compact', 'Padding', 'compact');
xl = [0 7];
ax = nexttile(tl);
plot(ax, R(1).t, R(1).load, 'Color', ink, 'LineWidth', 1.5);
frame(ax, xl, [-2 24], 'load (kW)', sub);
title(ax, 'The governor with the engine''s speed equations: 20 kW on at 1 s, off at 4 s', ...
      'Color', ink, 'FontWeight', 'normal');
ax = nexttile(tl); hold(ax, 'on');
yline(ax, 1500, ':', 'Color', sub);
a = plot(ax, R(1).t, R(1).rpm, 'Color', blue, 'LineWidth', 1.5);
b = plot(ax, R(2).t, R(2).rpm, 'Color', orange, 'LineWidth', 1.5);
lo = min([R(1).rpm; R(2).rpm]); hi = max([R(1).rpm; R(2).rpm]);
frame(ax, xl, [floor((lo - 15) / 10) * 10, ceil((hi + 10) / 10) * 10], 'speed (rpm)', sub);
legend(ax, [a b], {'droop switch open: isochronous (as the genset runs)', 'droop switch closed: 4 % droop'}, ...
       'Location', 'southeast', 'Box', 'off', 'TextColor', ink);
ax = nexttile(tl); hold(ax, 'on');
plot(ax, R(1).t, R(1).fuel, 'Color', blue, 'LineWidth', 1.5);
plot(ax, R(2).t, R(2).fuel, 'Color', orange, 'LineWidth', 1.5);
yline(ax, 45, ':', 'fuel limit 45 mg', 'Color', sub, 'LabelHorizontalAlignment', 'left', 'FontSize', 8);
frame(ax, xl, [0 48], 'fuel (mg per injection)', sub);
xlabel(ax, 'time (s)', 'Color', sub);
exportgraphics(fig, file, 'Resolution', 150);
close(fig);
end

function frame(ax, xl, yl, yname, sub)
xlim(ax, xl); ylim(ax, yl);
ylabel(ax, yname, 'Color', sub);
set(ax, 'XColor', sub, 'YColor', sub, 'Box', 'off', 'GridColor', [0.85 0.85 0.85], 'GridAlpha', 1);
grid(ax, 'on');
end

function leave(back, work, m, opened)
for h = {'gov_h', 'gov_loop_h'}
    if bdIsLoaded(h{1}), close_system(h{1}, 0); end
end
if opened && bdIsLoaded(m), close_system(m, 0); end
cd(back);
Simulink.fileGenControl('reset');
rmdir(work, 's');
end
