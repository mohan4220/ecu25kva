function mdl_mcu_g474()
%MDL_MCU_G474  The STM32G474VET6 board model: the prototype's chip, its pins
%   and its peripherals as Simulink blocks (STM32 Microcontroller Blockset).
%
%   Builds model/mcu/mcu_g474.slx. Unlike the 27 ECU models (logic only,
%   generic Cortex-M), this model generates a complete program for the chip:
%   clock, pins, ADCs, timer and scheduler included. It is the bring-up
%   program, separate from the ECU firmware; docs/mcu-model-guide.md
%   explains it.
%
%   Every 10 ms     ADC1 IN8 (PC2)   coolant sensor  -> v_clt   (V at ECU pin)
%                   ADC2 IN1 (PA0)   battery         -> v_bat   (V)
%                   ADC3 IN1 (PB1)   sensor 5 V      -> v_5v    (V)
%                   PC10 ignition (NPN buffer: pad low = on), PD10 stop switch
%   Every 1 ms      PB7  LED, 1 Hz blink: the program is running
%                   PC11 WDI, toggled every 5 ms (TPS3850 window 5-20 ms)
%   Outputs         PD5  main relay = ignition
%                   PD14 BOOST_DIS held high: the 100 V boost stays off
%                   PE1  TIM20 CH4, 1 kHz, metering valve duty mu_duty_pct
%                        (0 % unless changed in the debugger)
%   Everything else (injector gates, EGR bridge, buzzer) is set to a safe
%   low by ecu25kva_g474/ecu25kva_g474.ioc at start-up and never touched.
%
%   Edit this script, not the .slx: the next run rebuilds the model.

here = fileparts(mfilename('fullpath'));
addpath(fullfile(fileparts(here), 'lib'));
m = 'mcu_g474';
if bdIsLoaded(m), close_system(m, 0); end
f = fullfile(here, [m '.slx']);
if exist(f, 'file'), delete(f); end
new_system(m);

% ---- the board: the blockset's STM32G4 target and our CubeMX project
set_param(m, 'HardwareBoard', 'STM32G4xx Based');
cs = getActiveConfigSet(m);
% The blockset resolves a relative path from MATLAB's current folder at
% build time (exist()), so build with model/mcu as the current folder
% (test_mcu_g474 passes the full path instead). CubeMX keeps a
% project in a folder of the same name and generates its code there.
codertarget.data.setParameterValue(cs, 'STM32CubeMX.ProjectFile', 'ecu25kva_g474/ecu25kva_g474.ioc');
% 'Build, Deploy & Start' builds, flashes over ST-LINK and runs.
codertarget.data.setParameterValue(cs, 'Runtime.BuildAction', 'Build, load and run');
% No fused multiply-add: the same rounding as the ECU's tests (-ffp-contract=off).
codertarget.data.setParameterValue(cs, 'Runtime.FFPContraction', 'off');

set_param(m, 'SolverType', 'Fixed-step', 'Solver', 'FixedStepDiscrete', ...
    'FixedStep', '0.001', 'StopTime', 'Inf', ...
    'EnableMultiTasking', 'off', ...
    'DefaultUnderspecifiedDataType', 'single', ...
    'DefaultParameterBehavior', 'Inlined', ...
    'SupportNonFinite', 'off', 'MatFileLogging', 'off', ...
    'TargetLangStandard', 'C99 (ISO)', ...
    'GenerateReport', 'off', ...
    'ParameterPrecisionLossMsg', 'none');

% ---- the one value meant to be changed while it runs
mws = get_param(m, 'ModelWorkspace');
p = Simulink.Parameter(single(0));
p.StorageClass = 'ExportedGlobal';   % a named global: writable from the debugger
p.Min = 0; p.Max = 100;
p.Description = 'Metering valve PWM duty, percent. 0 = no current (the valve is normally open).';
assignin(mws, 'mu_duty_pct', p);

% ---- the chip's inputs
L = 'stm32g4xxblockslib/';
add_block([L 'Analog to Digital Converter'], [m '/ADC1 IN8 PC2 coolant'], ...
    'ADCModule', 'ADC1', 'ConversionGroup', 'Regular', 'TriggerMode', 'Trigger and read', ...
    'NumberOfConversions', '1', 'SampleTime', '0.01');
add_block([L 'Analog to Digital Converter'], [m '/ADC2 IN1 PA0 battery'], ...
    'ADCModule', 'ADC2', 'ConversionGroup', 'Regular', 'TriggerMode', 'Trigger and read', ...
    'NumberOfConversions', '1', 'SampleTime', '0.01');
add_block([L 'Analog to Digital Converter'], [m '/ADC3 IN1 PB1 sensor 5V'], ...
    'ADCModule', 'ADC3', 'ConversionGroup', 'Regular', 'TriggerMode', 'Trigger and read', ...
    'NumberOfConversions', '1', 'SampleTime', '0.01');
add_block([L 'Digital Port Read'], [m '/PC10 ignition'], 'PortName', 'GPIOC', 'PinNumber', '[10]', 'SampleTime', '0.01');
add_block([L 'Digital Port Read'], [m '/PD10 stop switch'], 'PortName', 'GPIOD', 'PinNumber', '[10]', 'SampleTime', '0.01');

% ---- the logic: the only part that is ours
add_logic(m);

% ---- the chip's outputs
add_block([L 'Digital Port Write'], [m '/PB7 LED'], 'PortName', 'GPIOB', 'PinNumber', '[7]');
add_block([L 'Digital Port Write'], [m '/PC11 WDI'], 'PortName', 'GPIOC', 'PinNumber', '[11]');
add_block([L 'Digital Port Write'], [m '/PD5 main relay'], 'PortName', 'GPIOD', 'PinNumber', '[5]');
add_block([L 'Digital Port Write'], [m '/PD14 BOOST_DIS'], 'PortName', 'GPIOD', 'PinNumber', '[14]');
add_block([L 'PWM Output'], [m '/TIM20 CH4 PE1 metering valve'], ...
    'TimerModule', 'TIM20', 'DutycycleUnits', 'Percentage', ...
    'EnableChannel1', 'off', 'EnableChannel4', 'on', 'SampleTime', '0.01');

mb.l(m, 'ADC1 IN8 PC2 coolant/1', 'logic/1');
mb.l(m, 'ADC2 IN1 PA0 battery/1', 'logic/2');
mb.l(m, 'ADC3 IN1 PB1 sensor 5V/1', 'logic/3');
mb.l(m, 'PC10 ignition/1', 'logic/4');
mb.l(m, 'PD10 stop switch/1', 'logic/5');
mb.l(m, 'logic/1', 'PB7 LED/1');
mb.l(m, 'logic/2', 'PC11 WDI/1');
mb.l(m, 'logic/3', 'PD5 main relay/1');
mb.l(m, 'logic/4', 'PD14 BOOST_DIS/1');
mb.l(m, 'logic/5', 'TIM20 CH4 PE1 metering valve/1');
% The readings: no pin, but named globals in the generated C, to watch
% in STM32CubeIDE's Live Expressions.
names = {'v_clt', 'v_bat', 'v_5v', 'ignition', 'stop_sw'};
for i = 1:numel(names)
    add_block('simulink/Sinks/Terminator', [m '/' names{i}]);
    mb.l(m, sprintf('logic/%d', 5 + i), [names{i} '/1']);
end
Simulink.BlockDiagram.arrangeSystem(m);

% Named globals: each reading keeps its name in the C (mcu_g474.c).
ph = get_param([m '/logic'], 'PortHandles');
cm = coder.mapping.api.get(m);
for i = 1:numel(names)
    o = ph.Outport(5 + i);
    set_param(o, 'Name', names{i});
    addSignal(cm, o);
    setSignal(cm, o, 'StorageClass', 'ExportedGlobal');
end

set_param(m, 'Description', ['STM32G474VET6 bring-up program (STM32 Microcontroller ' ...
    'Blockset). Built by mdl_mcu_g474.m; see docs/mcu-model-guide.md.']);
save_system(m, f);
% The pictures in docs/mcu-model-guide.md, from the model just built.
print(['-s' m], '-dpng', '-r110', fullfile(here, [m '.png']));
print(['-s' m '/logic'], '-dpng', '-r110', fullfile(here, [m '_logic.png']));
end

function add_logic(m)
% The atomic subsystem 'logic': counts in, volts and pin levels out.
% Its scaling is the board's (firmware/stm32/board.h), at VDDA = 3.30 V.
s = [m '/logic'];
add_block('simulink/Ports & Subsystems/Subsystem', s);
delete_line(s, 'In1/1', 'Out1/1');
delete_block([s '/In1']); delete_block([s '/Out1']);
set_param(s, 'TreatAsAtomicUnit', 'on');

ins = {'adc_clt', 'uint16'; 'adc_bat', 'uint16'; 'adc_5v', 'uint16'; ...
       'ign_pad', 'boolean'; 'stop_pad', 'boolean'};
for i = 1:size(ins, 1)
    add_block('simulink/Sources/In1', [s '/' ins{i, 1}], 'OutDataTypeStr', ins{i, 2});
end
outs = {'led', 'wdi', 'main_relay', 'boost_dis', 'mu_duty', ...
        'v_clt', 'v_bat', 'v_5v', 'ignition', 'stop_sw'};
for i = 1:numel(outs)
    add_block('simulink/Sinks/Out1', [s '/' outs{i}]);
end

% counts -> volts at the ECU's pin: counts x VDDA/4095 / divider gain
cv = '3.3/4095';
k = {'adc_clt', 'K_clt', [cv ' * 26/16'], 'v_clt';    % G_RATIO 16/26
     'adc_bat', 'K_bat', [cv ' * 130/10'], 'v_bat';   % G_VBAT 10/130
     'adc_5v', 'K_5v', [cv ' * 25/15'], 'v_5v'};      % G_5V_MON 15/25
for i = 1:size(k, 1)
    c = [s '/' k{i, 1} ' single'];
    add_block('simulink/Signal Attributes/Data Type Conversion', c, 'OutDataTypeStr', 'single');
    add_block('simulink/Math Operations/Gain', [s '/' k{i, 2}], 'Gain', k{i, 3}, ...
        'ParamDataTypeStr', 'Inherit: Same as input', 'OutDataTypeStr', 'Inherit: Same as input');
    mb.l(s, [k{i, 1} '/1'], [k{i, 1} ' single/1']);
    mb.l(s, [k{i, 1} ' single/1'], [k{i, 2} '/1']);
    mb.l(s, [k{i, 2} '/1'], [k{i, 4} '/1']);
end

% The ignition input's NPN buffer inverts: pad low = ignition on.
add_block('simulink/Logic and Bit Operations/Logical Operator', [s '/NOT'], 'Operator', 'NOT');
mb.l(s, 'ign_pad/1', 'NOT/1');
mb.l(s, 'NOT/1', 'ignition/1', 'main_relay/1');
mb.l(s, 'stop_pad/1', 'stop_sw/1');   % contact to ground: closed = pad high

% LED: 500 ms on, 500 ms off. WDI: 5 ms each way, a falling edge every
% 10 ms, inside the TPS3850's 5-20 ms window (ecu.c WDG_TOGGLE_MS).
pulses = {'blink 1 Hz', '1000', '500', 'led'; 'kick 100 Hz', '10', '5', 'wdi'};
for i = 1:size(pulses, 1)
    add_block('simulink/Sources/Pulse Generator', [s '/' pulses{i, 1}], ...
        'PulseType', 'Sample based', 'Period', pulses{i, 2}, 'PulseWidth', pulses{i, 3}, ...
        'PhaseDelay', '0', 'SampleTime', '0.001');
    add_block('simulink/Signal Attributes/Data Type Conversion', [s '/' pulses{i, 4} ' bool'], ...
        'OutDataTypeStr', 'boolean');
    mb.l(s, [pulses{i, 1} '/1'], [pulses{i, 4} ' bool/1']);
    mb.l(s, [pulses{i, 4} ' bool/1'], [pulses{i, 4} '/1']);
end

add_block('simulink/Sources/Constant', [s '/boost off'], 'Value', 'true', ...
    'OutDataTypeStr', 'boolean', 'SampleTime', '0.01');
mb.l(s, 'boost off/1', 'boost_dis/1');

add_block('simulink/Sources/Constant', [s '/mu_duty_pct'], 'Value', 'mu_duty_pct', ...
    'OutDataTypeStr', 'single', 'SampleTime', '0.01');
add_block('simulink/Discontinuities/Saturation', [s '/0..100 %'], ...
    'UpperLimit', '100', 'LowerLimit', '0', 'OutDataTypeStr', 'Inherit: Same as input');
mb.l(s, 'mu_duty_pct/1', '0..100 %/1');
mb.l(s, '0..100 %/1', 'mu_duty/1');
Simulink.BlockDiagram.arrangeSystem(s);
end
