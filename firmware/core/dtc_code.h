/* The 3-byte DTC KOEL's service tester reads for each fault (UDS 0x19,
 * ISO 14229-1, codes in SAE J2012 form; decisions log 57). */
#ifndef DTC_CODE_H
#define DTC_CODE_H

#include <stdint.h>

/* 0xHHLLFF: the P-code's two bytes, then the failure-type byte */
uint32_t dtc_code(uint32_t spn, uint8_t fmi);

#endif
