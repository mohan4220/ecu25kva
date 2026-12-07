/*
 * Academic License - for use in teaching, academic research, and meeting
 * course requirements at degree granting institutions only.  Not for
 * government, commercial, or other organizational use.
 *
 * File: ecu_railset.h
 *
 * Code generated for Simulink model 'ecu_railset'.
 *
 * Model version                  : 1.3
 * Simulink Coder version         : 26.1 (R2026a) 20-Nov-2025
 * C/C++ source code generated on : Mon Dec  7 12:28:51 2026
 *
 * Target selection: ert.tlc
 * Embedded hardware selection: ARM Compatible->ARM Cortex-M
 * Code generation objectives: Unspecified
 * Validation result: Not run
 */

#ifndef ecu_railset_h_
#define ecu_railset_h_
#ifndef ecu_railset_COMMON_INCLUDES_
#define ecu_railset_COMMON_INCLUDES_
#include "rtwtypes.h"
#endif                                 /* ecu_railset_COMMON_INCLUDES_ */

#include "ecu_railset_types.h"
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
  real32_T table_tableData[10];

  /* Computed Parameter: table_bp01Data
   * Referenced by: '<Root>/table'
   */
  real32_T table_bp01Data[10];
} ConstP_ecu_railset_T;

/* Real-time Model Data Structure */
struct tag_RTM_ecu_railset_T {
  const char_T * volatile errorStatus;
};

/* Constant parameters (default storage) */
extern const ConstP_ecu_railset_T ecu_railset_ConstP;

/* Model entry point functions */
extern void ecu_railset_initialize(RT_MODEL_ecu_railset_T *const ecu_railset_M,
  real32_T *ecu_railset_U_fuel_mg, real32_T *ecu_railset_Y_set_bar);
extern void ecu_railset_step(RT_MODEL_ecu_railset_T *const ecu_railset_M,
  real32_T ecu_railset_U_fuel_mg, real32_T *ecu_railset_Y_set_bar);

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
 * '<Root>' : 'ecu_railset'
 */
#endif                                 /* ecu_railset_h_ */

/*
 * File trailer for generated code.
 *
 * [EOF]
 */
