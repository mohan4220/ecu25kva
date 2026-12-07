/*
 * Academic License - for use in teaching, academic research, and meeting
 * course requirements at degree granting institutions only.  Not for
 * government, commercial, or other organizational use.
 *
 * File: ecu_egrtgt.h
 *
 * Code generated for Simulink model 'ecu_egrtgt'.
 *
 * Model version                  : 1.2
 * Simulink Coder version         : 26.1 (R2026a) 20-Nov-2025
 * C/C++ source code generated on : Mon Dec  7 12:40:47 2026
 *
 * Target selection: ert.tlc
 * Embedded hardware selection: ARM Compatible->ARM Cortex-M
 * Code generation objectives: Unspecified
 * Validation result: Not run
 */

#ifndef ecu_egrtgt_h_
#define ecu_egrtgt_h_
#ifndef ecu_egrtgt_COMMON_INCLUDES_
#define ecu_egrtgt_COMMON_INCLUDES_
#include "rtwtypes.h"
#endif                                 /* ecu_egrtgt_COMMON_INCLUDES_ */

#include "ecu_egrtgt_types.h"
#include "rt_defines.h"
#include <stddef.h>

/* Macros for accessing real-time model data structure */
#ifndef rtmGetErrorStatus
#define rtmGetErrorStatus(rtm)         ((rtm)->errorStatus)
#endif

#ifndef rtmSetErrorStatus
#define rtmSetErrorStatus(rtm, val)    ((rtm)->errorStatus = (val))
#endif

/* Constant parameters (default storage) */
typedef struct {
  /* Computed Parameter: table_tableData
   * Referenced by: '<Root>/table'
   */
  real32_T table_tableData[2];

  /* Computed Parameter: table_bp01Data
   * Referenced by: '<Root>/table'
   */
  real32_T table_bp01Data[2];
} ConstP_ecu_egrtgt_T;

/* Real-time Model Data Structure */
struct tag_RTM_ecu_egrtgt_T {
  const char_T * volatile errorStatus;
};

/* Constant parameters (default storage) */
extern const ConstP_ecu_egrtgt_T ecu_egrtgt_ConstP;

/* Model entry point functions */
extern void ecu_egrtgt_initialize(RT_MODEL_ecu_egrtgt_T *const ecu_egrtgt_M,
  real32_T *ecu_egrtgt_U_fuel_mg, real32_T *ecu_egrtgt_Y_target_pct);
extern void ecu_egrtgt_step(RT_MODEL_ecu_egrtgt_T *const ecu_egrtgt_M, real32_T
  ecu_egrtgt_U_fuel_mg, real32_T *ecu_egrtgt_Y_target_pct);

/*-
 * The generated code includes comments that allow you to trace directly
 * back to the appropriate location in the model.  The basic format
 * is <system>/block_name, where system is the system number (uniquely
 * assigned by Simulink) and block_name is the name of the block.
 *
 * Use the MATLAB hilite_system command to trace the generated code back
 * to the model.  For example,
 *
 * hilite_system('<S3>')    - opens system 3
 * hilite_system('<S3>/Kp') - opens and selects block Kp which resides in S3
 *
 * Here is the system hierarchy for this model
 *
 * '<Root>' : 'ecu_egrtgt'
 */
#endif                                 /* ecu_egrtgt_h_ */

/*
 * File trailer for generated code.
 *
 * [EOF]
 */
