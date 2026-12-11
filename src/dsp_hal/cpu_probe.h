/*
 * cpu_probe.h -- Runtime CPU feature detection (IsProcessorFeaturePresent + SEH)
 *                and active DSP vtable dispatch
 *
 * Part of WMSSTV (GPLv2).
 */

#ifndef WMSSTV_CPU_PROBE_H
#define WMSSTV_CPU_PROBE_H

#include "dsp_abi.h"

WMSSTV_EXTERN_C_BEGIN

typedef struct wmsstv_cpu_info_t {
	uint32_t features;          /* Bitmask of WMSSTV_CPU_FEAT_* */
	uint32_t os_reported_mask;  /* Raw OS feature probe bits */
	uint32_t seh_verified_mask; /* Bits verified via SEH execution probe */
	char     arch_name[32];
} wmsstv_cpu_info_t;

/* Probe CPU capabilities safely (using IsProcessorFeaturePresent + SEH guard)
 * and initialize the active DSP vtable to the generic fixed-point baseline. */
void wmsstv_dsp_init(void);

/* Shut down DSP HAL and unload any dynamically loaded plugin DLL. */
void wmsstv_dsp_shutdown(void);

/* Query detected CPU info (automatically runs wmsstv_dsp_init if needed). */
const wmsstv_cpu_info_t *wmsstv_cpu_get_info(void);

/* Get currently active DSP vtable (never NULL after init). */
const wmsstv_dsp_vtable_t *wmsstv_dsp_get_vtable(void);

/* Get the built-in generic fixed-point baseline vtable. */
const wmsstv_dsp_vtable_t *wmsstv_dsp_get_generic_vtable(void);

/* Attempt to load an optional DSP acceleration plugin DLL.
 * Validates ABI version, struct size, SEH self_test, and merges vtable with
 * generic baseline. Returns 1 on success, 0 on rejection (unloads DLL). */
int wmsstv_dsp_try_load_plugin(const wchar_t *dll_path);

/* Unload any active plugin DLL and revert to built-in generic_fixed_q15. */
void wmsstv_dsp_unload_plugin(void);

/* Diagnostic info from most recent try_load_plugin() / active plugin. */
const char *wmsstv_dsp_get_last_reason(void);
const char *wmsstv_dsp_get_loaded_dll(void);

WMSSTV_EXTERN_C_END

#endif /* WMSSTV_CPU_PROBE_H */
