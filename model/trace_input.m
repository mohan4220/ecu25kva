function trace_input(name, outdir)
%TRACE_INPUT  Follow one input through every step of the whole model.
%   Runs ecu25kva.slx with one input changing, and draws what happens to
%   it, one panel per step, top to bottom: what the scenario sets, what the
%   plant makes of it at the pin, what each component model does with it,
%   and what comes out (DM1's lamps, the engine mode, the CAN frames the
%   DSE reads). The guide that explains each picture is
%   docs/simulink-input-guide.md.
%
%   trace_input               lists the inputs
%   trace_input('coolant')    one input; its figure opens
%   trace_input('all')        every input, saved as pictures only
%
%   Each figure is also saved as model/test/trace/trace_<name>.png (or in
%   outdir). The model is closed unsaved if this opened it: nothing in
%   ecu25kva.slx changes. Each run takes about a minute.
here = fileparts(mfilename('fullpath'));
addpath(here, fullfile(here, 'lib'));
T = traces();
if nargin < 1
    fprintf('trace_input(name): one input through every step of the whole model\n');
    for k = 1:size(T, 1), fprintf('  %-11s %s\n', T{k, 1}, T{k, 2}); end
    fprintf('  %-11s %s\n', 'all', 'every one of them, as pictures');
    return
end
if nargin < 2, outdir = fullfile(here, 'test', 'trace'); end
if ~exist(outdir, 'dir'), mkdir(outdir); end
show = ~strcmp(name, 'all') && usejava('desktop');
if strcmp(name, 'all'), names = T(:, 1)'; else, names = {name}; end
bad = setdiff(names, T(:, 1)');
assert(isempty(bad), 'trace_input: no input called "%s" (trace_input lists them)', strjoin(bad, ', '));
opened = ~bdIsLoaded('ecu25kva');
load_system(fullfile(here, 'ecu25kva.slx'));
if opened, closer = onCleanup(@() close_system('ecu25kva', 0)); end %#ok<NASGU>
P = ecu_params();
for k = 1:numel(names)
    one(names{k}, T{strcmp(T(:, 1), names{k}), 2}, outdir, P, show);
end
end

function T = traces()
T = {'coolant',    'coolant temperature (pin 33): the engine warms past 100 and 104 degC';
     'battery',    'battery voltage (pin 04): charging lost, 9.2 V while running';
     'load',       'load and speed: 20 kW switched on at 8 s';
     'oil',        'oil pressure: a start, running, and the stop switch at 16 s';
     'stop',       'stop switch (pin 25): pressed at 16 s and held';
     'level',      'coolant level switch (pin 43): opens at 5 s';
     'boost_rail', '100 V injector boost rail: 110 V at 10 s';
     'charge_air', 'charge-air temperature (pin 79): 20 kW at 8 s'};
end

function one(name, desc, outdir, P, show)
in = Simulink.SimulationInput('ecu25kva');
stop_at = '1e6';                                    % no stop switch unless the trace wants it
xl = [];
tend = 20;
switch name
    case 'coolant'
        in = in.setModelParameter('StopTime', '22'); tend = 22;
        in = in.setBlockParameter('ecu25kva/clt_degc', 'BreakpointsForDimension1', '[0 9 15 100]', ...
                                  'ecu25kva/clt_degc', 'Table', '[85 85 106 106]');
    case 'battery'
        in = in.setModelParameter('StopTime', '12'); tend = 12;
        in = in.setBlockParameter('ecu25kva/load_kw', 'Time', '1e6');   % the battery alone, no load step
        in = in.setBlockParameter('ecu25kva/v_bat', 'BreakpointsForDimension1', '[0 1.5 2 4 4.001 100]', ...
                                  'ecu25kva/v_bat', 'Table', '[12 12 14.5 14.5 9.2 9.2]');
    case {'load', 'charge_air'}
        in = in.setModelParameter('StopTime', '14'); tend = 14;
    case {'oil', 'stop'}
        in = in.setModelParameter('StopTime', '20'); tend = 20;
        stop_at = '16';
    case 'level'
        in = in.setModelParameter('StopTime', '12'); tend = 12;
        in = in.setBlockParameter('ecu25kva/clt_low', 'Time', '5');
    case 'boost_rail'
        in = in.setModelParameter('StopTime', '10.2'); tend = 10.2;
        in = in.setBlockParameter('ecu25kva/v_boost_rail', 'BreakpointsForDimension1', '[0 10 10.0005 100]', ...
                                  'ecu25kva/v_boost_rail', 'Table', '[99.7 99.7 110 110]');
        xl = [9.95 10.1];
end
in = in.setBlockParameter('ecu25kva/stop_sw', 'Time', stop_at);
fprintf('trace_input: %s ...\n', name);
out = sim(in);

% each step: its title, and how to draw it
switch name
    case 'coolant'
        S = {'1  SCENARIO clt_degc: the engine''s coolant, 85 degC, then warming 3.5 degC/s', @(a) plt(a, out, 'clt_degc', 1, 'degC', {})
             '2  PLANT Sensors: the volts at pin 33 (Bosch NTC, 2.49k pull-up): hotter reads lower', @(a) plt(a, out, 'v_sens', 1, 'V', {})
             '3  ecu_sensors: volts back to degC, the ECU''s reading', @(a) plt(a, out, 'clt_c', 1, 'degC', {P.DG_CLT_WARN_C, 'warn 100'; P.DG_CLT_STOP_C, 'stop 104'}, [80 110])
             '4  ecu_diag + ecu_deb: each condition must hold 2 s before it is a fault', @(a) faults(a, out, [12 13], {'110/16 warn', '110/0 stop'})
             '5  ecu_lamps: DM1''s lamp byte, as the DSE reads it', @(a) lamps(a, out, P)
             '6  DSE + ecu_mode: on Protect the DSE drops the ignition', @(a) modes(a, out)
             '7  ecu_j1939 ET1, every 1 s: the coolant the DSE is told', @(a) frame(a, out, 'et1_tx', @(d) d(:, 1) - 40, 'degC', {}, [80 110])};
    case 'battery'
        S = {'1  SCENARIO v_bat: 12 V stopped, 14.5 V charging, 9.2 V from 4 s', @(a) plt(a, out, 'v_bat', 1, 'V', {P.DG_ECU_V_LOW_V, '158/1: 10 V'; P.DG_BAT_LOW_V, '168/18: 9.5 V'})
             '2  ecu_mucur: the metering valve''s duty; less battery needs more duty for the same current', @(a) plt(a, out, 'duty', 1, 'duty', {})
             '3  ecu_diag + ecu_deb: 158/1 below 10 V for 5 s; 168/18 below 9.5 V for 10 s', @(a) faults(a, out, [17 11], {'158/1 stop', '168/18 warn'})
             '4  ecu_lamps: DM1''s lamp byte', @(a) lamps(a, out, P)
             '5  DSE + ecu_mode: on Protect the DSE drops the ignition', @(a) modes(a, out)};
    case 'load'
        S = {'1  SCENARIO load_kw: the generator''s load', @(a) plt(a, out, 'load_kw', 1, 'kW', {})
             '2  PLANT engine: the speed dips, then the governor brings it back', @(a) plt(a, out, 'rpm', 1, 'rpm', {1500, '1500'})
             '3  ecu_gov: fuel per injection, the governor''s answer', @(a) plt(a, out, 'fuel_mg', 1, 'mg', {})
             '4  ecu_railset + ecu_rail: the rail target from speed and fuel, and the rail measured', @(a) plt2(a, out, {'set_bar', 'rail_bar'}, 'bar', {'target', 'measured'})
             '5  ecu_rail + ecu_mucur: the metering valve''s duty; it is normally open, so less duty lets more fuel to the pump and the rail rises', @(a) plt(a, out, 'duty', 1, 'duty', {})
             '6  ecu_injdur, each cylinder event: the injection''s length', @(a) plt(a, out, 'dur_us', 1, 'us', {})
             '7  ecu_j1939 EEC1, every 20 ms: the speed the DSE reads', @(a) frame(a, out, 'eec1', @(d) (d(:, 4) + 256 * d(:, 5)) * 0.125, 'rpm')};
    case 'oil'
        S = {'1  PLANT engine: the speed; oil pressure follows it', @(a) plt(a, out, 'rpm', 1, 'rpm', {})
             '2  PLANT Sensors: the volts at the oil pressure pin (0.5-4.5 V = 0-1000 kPa)', @(a) plt(a, out, 'v_sens', 2, 'V', {})
             '3  ecu_sensors: the ECU''s reading', @(a) plt(a, out, 'oil_kpa', 1, 'kPa', {})
             '4  ecu_j1939 EFL/P1, every 500 ms: the oil the DSE reads (its own low-oil stop: 99 kPa)', @(a) frame(a, out, 'eflp1_tx', @(d) d(:, 4) * 4, 'kPa', {99, 'DSE stop 99'})
             '5  ecu_mode: the stop switch at 16 s; the oil falls as the engine stops', @(a) modes(a, out)};
    case 'stop'
        S = {'1  SCENARIO stop_sw: pin 25 pressed at 16 s, and held', @(a) plt(a, out, 'stop_sw', 1, 'pressed', {})
             '2  ecu_mode: SHUTDOWN at once', @(a) modes(a, out)
             '3  ecu_gov: no fuel in SHUTDOWN', @(a) plt(a, out, 'fuel_mg', 1, 'mg', {})
             '4  PLANT engine: it coasts down', @(a) plt(a, out, 'rpm', 1, 'rpm', {})
             '5  ecu_diag + ecu_deb: held 2.5 s it is 970/31 (the DSM sheet)', @(a) faults(a, out, 18, {'970/31'})
             '6  ecu_lamps: red + Protect with it', @(a) lamps(a, out, P)};
    case 'level'
        S = {'1  SCENARIO clt_low: pin 43''s switch opens at 5 s (closed = level OK)', @(a) plt(a, out, 'clt_low', 1, 'open', {})
             '2  ecu_diag + ecu_deb: open for 5 s is 111/18', @(a) faults(a, out, 14, {'111/18'})
             '3  ecu_lamps: amber, a warning', @(a) lamps(a, out, P)
             '4  ecu_j1939 EFL/P1, every 500 ms: the coolant level the DSE reads', @(a) frame(a, out, 'eflp1_tx', @(d) d(:, 8) * 0.4, '%')
             '5  ecu_mode: the engine keeps running', @(a) modes(a, out)};
    case 'boost_rail'
        S = {'1  SCENARIO v_boost_rail: the 100 V rail at 110 V from 10 s (shown 9.95-10.1 s)', @(a) plt(a, out, 'v_boost_rail', 1, 'V', {106, 'trip 106 V'})
             '2  ecu_boostg: over 106 V for 20 ms stops the boost', @(a) plt(a, out, 'boost_dis', 1, 'boost off', {})
             '3  ecu_mode: SHUTDOWN', @(a) modes(a, out)
             '4  ecu_gov: no fuel', @(a) plt(a, out, 'fuel_mg', 1, 'mg', {})};
    case 'charge_air'
        S = {'1  SCENARIO load_kw: 20 kW at 8 s', @(a) plt(a, out, 'load_kw', 1, 'kW', {})
             '2  PLANT Sensors: the volts at pin 79 (the charge air warms with load)', @(a) plt(a, out, 'v_bts', 1, 'V', {})
             '3  ecu_sensaux: the ECU''s reading', @(a) plt(a, out, 'bts_c', 1, 'degC', {}, [20 50])
             '4  ecu_j1939 IC1 as packed every 20 ms (sent each 1 s): the charge air the DSE reads', @(a) frame(a, out, 'ic1', @(d) d(:, 3) - 40, 'degC', {}, [20 50])};
end
n = size(S, 1);
f = figure('Visible', 'off', 'Position', [0 0 1000 150 * n + 60]);
theme(f, 'light');
tl = tiledlayout(f, n, 1, 'TileSpacing', 'compact', 'Padding', 'compact');
title(tl, sprintf('trace_input(''%s''): %s', name, desc), 'FontWeight', 'bold', 'FontSize', 11, 'Interpreter', 'none');
for k = 1:n
    a = nexttile(tl);
    S{k, 2}(a);
    title(a, S{k, 1}, 'FontWeight', 'normal', 'FontSize', 9, 'Interpreter', 'none');
    if isempty(xl), xlim(a, [0 tend]); else, xlim(a, xl); end
end
xlabel(a, 's');
file = fullfile(outdir, ['trace_' name '.png']);
exportgraphics(f, file, 'Resolution', 110);
report(out, name);
if show
    set(f, 'Visible', 'on');
else
    close(f);
end
fprintf('  saved %s\n', file);
end

% ------------------------------------------------------------------ drawing

function [t, d] = sig(out, n)
ts = out.get(n);
t = ts.Time; d = double(ts.Data);
if ndims(d) == 3, d = squeeze(d)'; end              % [width 1 samples] -> [samples width]
end

function plt(a, out, n, col, ylab, lines, yl)
[t, d] = sig(out, n);
plot(a, t, d(:, col), 'LineWidth', 1.2);
marks(a, lines); ylabel(a, ylab); grid(a, 'on');
if nargin > 6, ylim(a, yl); end
end

function plt2(a, out, names, ylab, legends)
hold(a, 'on');
for k = 1:numel(names)
    [t, d] = sig(out, names{k});
    plot(a, t, d(:, 1), 'LineWidth', 1.2);
end
legend(a, legends, 'Location', 'southeast', 'FontSize', 8); ylabel(a, ylab); grid(a, 'on');
end

function marks(a, lines)
for k = 1:size(lines, 1)
    yline(a, lines{k, 1}, '--', lines{k, 2}, 'LabelHorizontalAlignment', 'left', 'FontSize', 8);
end
end

function faults(a, out, idx, labels)
[t, d] = sig(out, 'dg_act');
hold(a, 'on');
for k = 1:numel(idx)
    stairs(a, t, d(:, idx(k)) * 0.8 + (k - 1), 'LineWidth', 1.4);
    on = find(d(:, idx(k)) ~= 0, 1);
    if ~isempty(on)
        xline(a, t(on), ':', sprintf('%s at %.2f s', labels{k}, t(on)), 'FontSize', 8, ...
              'LabelVerticalAlignment', 'bottom', 'LabelHorizontalAlignment', 'left');
    end
end
yticks(a, (0:numel(idx) - 1) + 0.4); yticklabels(a, labels); ylim(a, [-0.2 numel(idx)]); grid(a, 'on');
end

function lamps(a, out, P)
[t, l] = sig(out, 'lamps');
b = {P.LAMP_AMBER, 'amber'; P.LAMP_RED, 'red'; P.LAMP_PROTECT, 'Protect'};
hold(a, 'on');
for k = 1:3
    stairs(a, t, (bitand(l(:, 1), b{k, 1}) ~= 0) * 0.8 + (k - 1), 'LineWidth', 1.4);
end
yticks(a, (0:2) + 0.4); yticklabels(a, b(:, 2)); ylim(a, [-0.2 3]); grid(a, 'on');
end

function modes(a, out)
[t, d] = sig(out, 'mode');
stairs(a, t, d(:, 1), 'LineWidth', 1.4);
yticks(a, 0:4); yticklabels(a, {'OFF', 'WAIT', 'CRANK', 'RUN', 'SHUTDOWN'}); ylim(a, [-0.3 4.3]); grid(a, 'on');
end

function frame(a, out, n, fn, ylab, lines, yl)
[t, d] = sig(out, n);
stairs(a, t, fn(d), 'LineWidth', 1.2);
if nargin > 5, marks(a, lines); end
ylabel(a, ylab); grid(a, 'on');
if nargin > 6, ylim(a, yl); end
end

function report(out, name)
% the moments worth knowing, for the guide and for the curious
[t, d] = sig(out, 'dg_act');
for k = find(any(d ~= 0, 1))
    fprintf('  %s: fault %d on at %.3f s\n', name, k, t(find(d(:, k) ~= 0, 1)));
end
[t, m] = sig(out, 'mode');
for s = [3 4]
    i = find(m(:, 1) == s, 1);
    if ~isempty(i), fprintf('  %s: mode %d first at %.3f s\n', name, s, t(i)); end
end
[t, p] = sig(out, 'protect');
i = find(p(:, 1) ~= 0, 1);
if ~isempty(i), fprintf('  %s: Protect at %.3f s\n', name, t(i)); end
% a few readings per input, at moments worth comparing
at = @(n, c, s) value(out, n, c, s);
switch name
    case 'load'
        [t, r] = sig(out, 'rpm');
        fprintf('  load: lowest speed after 8 s %.0f rpm\n', min(r(t > 8, 1)));
        for n = {'fuel_mg', 'set_bar', 'rail_bar', 'duty', 'dur_us'}
            fprintf('  load: %s %.3g at 7.9 s, %.3g at 13.9 s\n', n{1}, at(n{1}, 1, 7.9), at(n{1}, 1, 13.9));
        end
    case 'oil'
        fprintf('  oil: %.0f kPa at 7.5 s (pin %.2f V); %.0f kPa at 19.9 s\n', at('oil_kpa', 1, 7.5), ...
                at('v_sens', 2, 7.5), at('oil_kpa', 1, 19.9));
    case 'charge_air'
        fprintf('  charge_air: %.1f degC at 7.9 s (pin %.2f V), %.1f degC at 13.9 s (pin %.2f V)\n', ...
                at('bts_c', 1, 7.9), at('v_bts', 1, 7.9), at('bts_c', 1, 13.9), at('v_bts', 1, 13.9));
    case 'boost_rail'
        [t, b] = sig(out, 'boost_dis');
        i = find(t >= 10 & b(:, 1) ~= 0, 1);
        if ~isempty(i), fprintf('  boost_rail: boost stopped at %.4f s\n', t(i)); end
    case 'battery'
        fprintf('  battery: duty %.3f at 3.9 s (14.5 V), %.3f at 6.9 s (9.2 V), %.3f at 11.9 s (stopped)\n', at('duty', 1, 3.9), at('duty', 1, 6.9), at('duty', 1, 11.9));
end
end

function v = value(out, n, col, s)
[t, d] = sig(out, n);
v = d(find(t >= s, 1), col);
end
