function ok = test_mcu_g474()
%TEST_MCU_G474  Checks the STM32G474 board model, as far as this PC allows.
%   1. The model rebuilds from mdl_mcu_g474.m and compiles (STM32G4xx Based).
%   2. Every pin and peripheral a block uses is set up for it in
%      ecu25kva_g474.ioc; every other driven pin there starts low, except
%      BOOST_DIS (high); clock and PWM arithmetic.
%   3. The logic, copied into a plain Cortex-M harness, simulated: volts,
%      LED, watchdog kick, relay, boost, duty and its limits.
%   4. The harness generates C with no double precision in it.
%   5. The board model itself generates code and compiles (no flashing):
%      needs the STM32 tools (stm32setup) and STM32CubeMX; reported as
%      NOT RUN when they are missing.
here = fileparts(mfilename('fullpath'));
addpath(here, fullfile(fileparts(here), 'lib'));
scratch = tempname; mkdir(scratch);
Simulink.fileGenControl('set', 'CacheFolder', scratch, 'CodeGenFolder', scratch);
c1 = onCleanup(@() Simulink.fileGenControl('reset'));
n_fail = 0;
    function check(cond, what)
        if cond, fprintf('PASS  %s\n', what);
        else, fprintf('FAIL  %s\n', what); n_fail = n_fail + 1; end
    end

% ---- 1. build and compile
m = 'mcu_g474';
mdl_mcu_g474();
set_param(m, 'SimulationCommand', 'update');
check(strcmp(get_param(m, 'HardwareBoard'), 'STM32G4xx Based'), 'model builds and compiles on STM32G4xx Based');

% ---- 2. the model against the CubeMX project
ioc = read_ioc(fullfile(here, 'ecu25kva_g474', 'ecu25kva_g474.ioc'));
check(strcmp(ioc('Mcu.CPN'), 'STM32G474VET6') && strcmp(ioc('Mcu.Package'), 'LQFP100'), ...
    '.ioc is the STM32G474VET6 in LQFP100');
check(strcmp(ioc('ProjectManager.NoMain'), 'true') && strcmp(ioc('ProjectManager.UnderRoot'), 'false'), ...
    '.ioc: no main(), Simulink writes it (NoMain)');
check(strcmp(ioc('NVIC.TimeBaseIP'), 'TIM6'), ...
    '.ioc: HAL time base TIM6, SysTick left to the Simulink scheduler, TIM2 free for the crank');
f_sys = 8e6 / 2 * 85 / 2;   % HSE / PLLM * PLLN / PLLR
check(f_sys == 170e6 && strcmp(ioc('RCC.HSE_VALUE'), '8000000') && strcmp(ioc('RCC.PLLM'), 'RCC_PLLM_DIV2') ...
    && strcmp(ioc('RCC.PLLN'), '85') && strcmp(ioc('RCC.PLLSourceVirtual'), 'RCC_PLLSOURCE_HSE'), ...
    '.ioc: 8 MHz crystal / 2 x 85 / 2 = 170 MHz');
psc = str2double(ioc('TIM20.Prescaler')); arr = str2double(ioc('TIM20.Period'));
f_pwm = 170e6 / (psc + 1) / (arr + 1);
check(psc == 2 && arr == 56665 && abs(f_pwm - 1000) < 0.1, ...
    sprintf('.ioc: TIM20 170 MHz / %d / %d = %.3f Hz, as board.h (METER_PWM_HZ 1000)', psc + 1, arr + 1, f_pwm));
fl = ioc('ProjectManager.functionlistsort');
check(isempty(regexp(fl, '-true-', 'once')) && isempty(regexp(fl, '-HAL-', 'once')), ...
    '.ioc: every init function generated, not static, LL drivers');

% The chip's blocks are masked subsystems; the mask type names the class.
blocks = find_system(m, 'SearchDepth', 1, 'Regexp', 'on', 'MaskType', '^stm32cube\.blocks\.');
n_chip = 0;
for i = 1:numel(blocks)
    b = blocks{i};
    name = get_param(b, 'Name');
    sys = get_param(b, 'MaskType');
    switch sys
        case {'stm32cube.blocks.DigitalPortWrite', 'stm32cube.blocks.DigitalPortRead'}
            pn = get_param(b, 'PortName');
            pin = ['P' pn(5) num2str(str2num(get_param(b, 'PinNumber')))]; %#ok<ST2NM>
            want = 'GPIO_Output';
            if endsWith(sys, 'Read'), want = 'GPIO_Input'; end
            check(startsWith(name, [pin ' ']) && isKey(ioc, [pin '.Signal']) && strcmp(ioc([pin '.Signal']), want), ...
                sprintf('block "%s": %s is %s in the .ioc', name, pin, want));
        case 'stm32cube.blocks.AnalogInput'
            a = get_param(b, 'ADCModule');
            ch = ioc([a '.Channel-0\#ChannelRegularConversion']);
            n = regexp(ch, '\d+$', 'match', 'once');
            pins = keys(ioc); pins = pins(endsWith(pins, '.Signal'));
            hit = erase(pins(cellfun(@(k) strcmp(ioc(k), [a '_IN' n]), pins)), '.Signal');
            check(numel(hit) == 1 && contains(name, sprintf('%s IN%s %s ', a, n, hit{1})) ...
                && strcmp(ioc([a '.NbrOfConversionFlag']), '1') && strcmp(get_param(b, 'NumberOfConversions'), '1'), ...
                sprintf('block "%s": %s IN%s on %s in the .ioc, one conversion', name, a, n, strjoin(hit, ',')));
        case 'stm32cube.blocks.PWMOutput'
            check(strcmp(get_param(b, 'TimerModule'), 'TIM20') && strcmp(get_param(b, 'EnableChannel4'), 'on') ...
                && strcmp(get_param(b, 'EnableChannel1'), 'off') && strcmp(ioc('PE1.Signal'), 'S_TIM20_CH4'), ...
                sprintf('block "%s": TIM20 CH4 on PE1 in the .ioc', name));
        otherwise
            check(false, sprintf('block "%s": %s not checked', name, sys));
    end
    n_chip = n_chip + 1;
end
check(n_chip == 10, sprintf('all %d chip blocks checked against the .ioc (3 ADC, 2 inputs, 4 outputs, 1 PWM)', n_chip));
% Every driven pin the model does not write starts low; BOOST_DIS high.
k = keys(ioc);
outs = erase(k(endsWith(k, '.Signal') & cellfun(@(x) strcmp(ioc(x), 'GPIO_Output'), k)), '.Signal');
high = outs(cellfun(@(p) isKey(ioc, [p '.PinState']) && strcmp(ioc([p '.PinState']), 'GPIO_PIN_SET'), outs));
check(isequal(high, {'PD14'}), sprintf('.ioc: %d outputs start low, only PD14 BOOST_DIS starts high', numel(outs) - numel(high)));
inj = {'PC6', 'PC7', 'PC8', 'PC9', 'PE2', 'PE3', 'PF2', 'PA8', 'PA9', 'PA10'};
check(all(ismember(inj, outs)), '.ioc: the 7 injector gates and the EGR bridge are outputs held low');

% ---- 3. the logic, simulated in a harness
h = 'mcu_g474_h';
if bdIsLoaded(h), close_system(h, 0); end
new_system(h);
mb.config(h);
set_param(h, 'StopTime', '1.2', 'SaveOutput', 'on', 'OutputSaveName', 'yout', 'SaveFormat', 'Dataset');
p = Simulink.Parameter(single(0)); p.StorageClass = 'ExportedGlobal'; p.Min = 0; p.Max = 100;
assignin(get_param(h, 'ModelWorkspace'), 'mu_duty_pct', p);
add_block([m '/logic'], [h '/logic']);
nin = {'adc_clt', 'uint16'; 'adc_bat', 'uint16'; 'adc_5v', 'uint16'; 'ign_pad', 'boolean'; 'stop_pad', 'boolean'};
for i = 1:size(nin, 1)
    add_block('simulink/Sources/In1', [h '/' nin{i, 1}], 'OutDataTypeStr', nin{i, 2}, ...
        'SampleTime', '0.01', 'Interpolate', 'off');
    add_line(h, [nin{i, 1} '/1'], sprintf('logic/%d', i));
end
nout = {'led', 'wdi', 'main_relay', 'boost_dis', 'mu_duty', 'v_clt', 'v_bat', 'v_5v', 'ignition', 'stop_sw'};
for i = 1:numel(nout)
    add_block('simulink/Sinks/Out1', [h '/' nout{i}]);
    add_line(h, sprintf('logic/%d', i), [nout{i} '/1']);
end
ph = get_param([h '/logic'], 'PortHandles');
for i = 1:numel(nout)
    set_param(ph.Outport(i), 'Name', nout{i});   % the logged element's name
end
t = (0:0.01:1.2)';
ds = Simulink.SimulationData.Dataset;
ds = ds.addElement(timeseries(uint16(1000 * ones(size(t))), t), 'adc_clt');
ds = ds.addElement(timeseries(uint16(2048 * ones(size(t))), t), 'adc_bat');
ds = ds.addElement(timeseries(uint16(3723 * ones(size(t))), t), 'adc_5v');
ds = ds.addElement(timeseries(t < 0.5, t), 'ign_pad');      % pad high = ignition off
ds = ds.addElement(timeseries(t >= 0.8, t), 'stop_pad');
r = simh(h, ds);
y = @(n) r.yout.get(n).Values;

v = y('v_bat'); e = single(2048) * single(3.3 / 4095 * 130 / 10);
check(v.Data(end) == e && abs(double(v.Data(end)) - 2048 * 3.3 / 4095 * 13) < 1e-5, sprintf('2048 counts on PA0 -> %.4f V battery', v.Data(end)));
v = y('v_clt'); check(abs(double(v.Data(end)) - 1000 * 3.3 / 4095 * 26 / 16) < 1e-5, sprintf('1000 counts on PC2 -> %.4f V coolant (at the ECU pin)', v.Data(end)));
v = y('v_5v'); check(abs(double(v.Data(end)) - 5.0004) < 1e-3, sprintf('3723 counts on PB1 -> %.4f V sensor supply', v.Data(end)));
check(strcmp(class(v.Data), 'single'), 'volts are single precision');

led = y('led'); tl = led.Time; dl = double(led.Data);
check(all(dl(tl < 0.4995) == 1) && all(dl(tl > 0.5005 & tl < 0.9995) == 0) && all(dl(tl > 1.0005) == 1), ...
    'LED: on 0-0.5 s, off 0.5-1 s, on again: 1 Hz');
w = y('wdi'); dw = double(w.Data); tw = w.Time;
fall = tw(find(diff(dw) < 0) + 1);
check(numel(fall) >= 100 && all(abs(diff(fall) - 0.010) < 1e-9), ...
    sprintf('WDI: a falling edge every %.0f ms (%d in 1.2 s), inside 5-20 ms', 1000 * mean(diff(fall)), numel(fall)));
mr = y('main_relay'); ig = y('ignition');
check(all(mr.Data(mr.Time < 0.495) == 0) && all(mr.Data(mr.Time > 0.505) == 1) && isequal(mr.Data, ig.Data), ...
    'ignition pad low (from 0.5 s) -> ignition on -> main relay on');
st = y('stop_sw'); check(all(st.Data(st.Time < 0.795) == 0) && all(st.Data(st.Time > 0.805) == 1), 'stop switch follows its pad');
bd = y('boost_dis'); check(all(bd.Data == 1), 'BOOST_DIS high the whole time');
du = y('mu_duty'); check(all(du.Data == 0), 'metering valve duty 0 % by default');
p.Value = single(25); assignin(get_param(h, 'ModelWorkspace'), 'mu_duty_pct', p);
r = simh(h, ds); du = r.yout.get('mu_duty').Values;
check(all(du.Data == 25), 'mu_duty_pct = 25 -> 25 % on TIM20 CH4');
p.Max = []; p.Value = single(150); assignin(get_param(h, 'ModelWorkspace'), 'mu_duty_pct', p);
r = simh(h, ds); du = r.yout.get('mu_duty').Values;
check(all(du.Data == 100), 'mu_duty_pct = 150 -> held at 100 %');
p.Min = []; p.Value = single(-5); assignin(get_param(h, 'ModelWorkspace'), 'mu_duty_pct', p);
r = simh(h, ds); du = r.yout.get('mu_duty').Values;
check(all(du.Data == 0), 'mu_duty_pct = -5 -> held at 0 %');

% ---- 4. the logic's C: single precision only
p.Value = single(0); p.Min = 0; p.Max = 100; assignin(get_param(h, 'ModelWorkspace'), 'mu_duty_pct', p);
slbuild(h);
src = [fileread(fullfile(scratch, [h '_ert_rtw'], [h '.c'])) fileread(fullfile(scratch, [h '_ert_rtw'], [h '.h']))];
check(isempty(regexp(src, '\<(double|real_T)\>', 'once')), 'logic generates C with no double precision');
check(contains(src, 'mu_duty_pct'), 'mu_duty_pct is a named global in the C (writable from the debugger)');
close_system(h, 0);

% ---- 5. the board model's own code
% Generate and compile with GCC, without flashing (Build, not Build, load
% and run). The blockset looks for the .ioc with exist(), from MATLAB's
% current folder during the build, which here is the scratch folder: give
% this build the full path (the saved model keeps the relative one).
cs = getActiveConfigSet(m);
codertarget.data.setParameterValue(cs, 'STM32CubeMX.ProjectFile', ...
    fullfile(here, 'ecu25kva_g474', 'ecu25kva_g474.ioc'));
codertarget.data.setParameterValue(cs, 'Runtime.BuildAction', 'Build');
try
    slbuild(m);
    d = dir(fullfile(scratch, '**', 'mcu_g474.c'));
    check(~isempty(d), 'board model generates code (mcu_g474.c and the CubeMX project)');
    elf = dir(fullfile(scratch, '**', 'mcu_g474.elf'));
    check(~isempty(elf), 'board model compiles with GCC into mcu_g474.elf');
    if ~isempty(elf)
        gnu = getpref('MW_STM32', 'GNUToolsForSTM32');
        [~, sz] = system(sprintf('"%s" "%s"', fullfile(gnu.Location, 'bin', 'arm-none-eabi-size.exe'), ...
            fullfile(elf(1).folder, elf(1).name)));
        fprintf('         %s\n', strtrim(sz));
    end
catch e
    msg = getReport(e, 'basic');
    if contains(msg, 'not installed or registered')
        fprintf('NOT RUN  board model code generation: the STM32 tools are not installed here.\n');
        fprintf('         Run stm32setup in MATLAB (GNU Tools for STM32 13.2.1, CMSIS, STM32CubeMX 6.12.0).\n');
        fprintf('         MATLAB said: %s\n', strtrim(regexprep(msg, '\s+', ' ')));
    else
        check(false, ['board model generates code: ' msg]);
    end
end
close_system(m, 0);

ok = n_fail == 0;
if ok, fprintf('ALL CHECKS PASS\n'); else, fprintf('%d CHECK(S) FAILED\n', n_fail); end
end

function r = simh(h, ds)
in = Simulink.SimulationInput(h);
in = in.setExternalInput(ds);
r = sim(in);
end

function ioc = read_ioc(f)
% The .ioc as a map: key -> value (CubeMX's escaped '\:' and '\ ' undone).
ioc = containers.Map;
lines = splitlines(fileread(f));
for i = 1:numel(lines)
    s = lines{i};
    if isempty(s) || s(1) == '#', continue; end
    j = regexp(s, '(?<!\\)=', 'once');
    k = strrep(s(1:j - 1), '\ ', ' ');
    ioc(k) = strrep(strrep(s(j + 1:end), '\:', ':'), '\ ', ' ');
end
end
