/*
 * Academic License - for use in teaching, academic research, and meeting
 * course requirements at degree granting institutions only.  Not for
 * government, commercial, or other organizational use.
 *
 * File: ecu_soi.h
 *
 * Code generated for Simulink model 'ecu_soi'.
 *
 * Model version                  : 1.3
 * Simulink Coder version         : 26.1 (R2026a) 20-Nov-2025
 * C/C++ source code generated on : Mon Dec  7 12:41:27 2026
 *
 * Target selection: ert.tlc
 * Embedded hardware selection: ARM Compatible->ARM Cortex-M
 * Code generation objectives: Unspecified
 * Validation result: Not run
 */

#ifndef ecu_soi_h_
#define ecu_soi_h_
#ifndef ecu_soi_COMMON_INCLUDES_
#define ecu_soi_COMMON_INCLUDES_
#include "rtwtypes.h"
#endif                                 /* ecu_soi_COMMON_INCLUDES_ */

#include "ecu_soi_types.h"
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
  real32_T table_tableData[8];

  /* Computed Parameter: table_bp01Data
   * Referenced by: '<Root>/table'
   */
  real32_T table_bp01Data[8];
} ConstP_ecu_soi_T;

/* Real-time Model Data Structure */
struct tag_RTM_ecu_soi_T {
  const char_T * volatile errorStatus;
};

/* Constant parameters (default storage) */
extern const ConstP_ecu_soi_T ecu_soi_ConstP;

/* Model entry point functions */
extern void ecu_soi_initialize(RT_MODEL_ecu_soi_T *const ecu_soi_M, real32_T
  *ecu_soi_U_fuel_mg, real32_T *ecu_soi_Y_soi_deg);
extern void ecu_soi_step(RT_MODEL_ecu_soi_T *const ecu_soi_M, real32_T
  ecu_soi_U_fuel_mg, real32_T *ecu_soi_Y_soi_deg);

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
 * '<Root>' : 'ecu_soi'
 */
#endif                                 /* ecu_soi_h_ */

/*
 * File trailer for generated code.
 *
 * [EOF]
 */
