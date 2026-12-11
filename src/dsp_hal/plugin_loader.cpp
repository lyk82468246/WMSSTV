/*
 * plugin_loader.cpp -- Dynamic DSP plugin discovery, INI persistence & micro-bench
 *
 * Strictly VC++ 9.0 (C++98) compatible. Zero large stack arrays.
 * Part of WMSSTV (GPLv2).
 */

#include "plugin_loader.h"
#include <windows.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

static wmsstv_dsp_pref_t g_pref = WMSSTV_DSP_PREF_AUTO;

extern "C" int wmsstv_dsp_build_sibling_path_w(const wchar_t *filename, wchar_t *out_path, size_t max_chars)
{
	wchar_t *slash;
	DWORD len;
	if (!filename || !out_path || max_chars < 32U) return 0;
	len = GetModuleFileNameW(NULL, out_path, (DWORD)(max_chars - 32U));
	if (len == 0 || len >= max_chars - 32U) return 0;
	slash = wcsrchr(out_path, L'\\');
	if (!slash) return 0;
	slash[1] = L'\0';
	if (wcslen(out_path) + wcslen(filename) >= max_chars) return 0;
	wcscat(out_path, filename);
	return 1;
}

static const char *pref_to_str(wmsstv_dsp_pref_t p)
{
	switch (p) {
	case WMSSTV_DSP_PREF_BUILTIN: return "builtin";
	case WMSSTV_DSP_PREF_ARMV5TE: return "armv5te";
	case WMSSTV_DSP_PREF_VFPV2:   return "vfpv2";
	case WMSSTV_DSP_PREF_ARMV7:   return "armv7";
	case WMSSTV_DSP_PREF_X86_FP:  return "x86_fp";
	default:                      return "auto";
	}
}

static wmsstv_dsp_pref_t str_to_pref(const char *s)
{
	if (!s) return WMSSTV_DSP_PREF_AUTO;
	if (strstr(s, "builtin")) return WMSSTV_DSP_PREF_BUILTIN;
	if (strstr(s, "armv5te")) return WMSSTV_DSP_PREF_ARMV5TE;
	if (strstr(s, "vfpv2"))   return WMSSTV_DSP_PREF_VFPV2;
	if (strstr(s, "armv7"))   return WMSSTV_DSP_PREF_ARMV7;
	if (strstr(s, "x86_fp"))  return WMSSTV_DSP_PREF_X86_FP;
	return WMSSTV_DSP_PREF_AUTO;
}

static wmsstv_dsp_pref_t load_pref_ini(void)
{
	wchar_t path[MAX_PATH];
	HANDLE hf;
	char buf[256];
	DWORD got = 0;
	if (!wmsstv_dsp_build_sibling_path_w(L"wmsstv.ini", path, MAX_PATH)) return WMSSTV_DSP_PREF_AUTO;
	hf = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
	if (hf == INVALID_HANDLE_VALUE) return WMSSTV_DSP_PREF_AUTO;
	memset(buf, 0, sizeof(buf));
	ReadFile(hf, buf, sizeof(buf) - 1, &got, NULL);
	CloseHandle(hf);
	return str_to_pref(buf);
}

static void save_pref_ini(wmsstv_dsp_pref_t pref)
{
	wchar_t path[MAX_PATH];
	HANDLE hf;
	char buf[128];
	DWORD wr = 0;
	if (!wmsstv_dsp_build_sibling_path_w(L"wmsstv.ini", path, MAX_PATH)) return;
	hf = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
	if (hf == INVALID_HANDLE_VALUE) return;
	_snprintf(buf, sizeof(buf) - 1, "[DSP]\r\nBackend=%s\r\n", pref_to_str(pref));
	buf[sizeof(buf) - 1] = '\0';
	WriteFile(hf, buf, (DWORD)strlen(buf), &wr, NULL);
	CloseHandle(hf);
}

static int try_named_plugin(const wchar_t *dll_name)
{
	wchar_t full[MAX_PATH];
	if (!wmsstv_dsp_build_sibling_path_w(dll_name, full, MAX_PATH)) return 0;
	return wmsstv_dsp_try_load_plugin(full);
}

extern "C" int wmsstv_dsp_loader_apply(wmsstv_dsp_pref_t pref, int save_ini)
{
	int ok = 1;
	wmsstv_dsp_init();
	g_pref = pref;
	if (save_ini) save_pref_ini(pref);

	if (pref == WMSSTV_DSP_PREF_BUILTIN) {
		wmsstv_dsp_unload_plugin();
		return 1;
	}
	if (pref == WMSSTV_DSP_PREF_ARMV5TE) {
		ok = try_named_plugin(L"wmsstv_dsp_armv5te.dll");
		if (!ok) wmsstv_dsp_unload_plugin();
		return ok;
	}
	if (pref == WMSSTV_DSP_PREF_VFPV2) {
		ok = try_named_plugin(L"wmsstv_dsp_vfpv2.dll");
		if (!ok) wmsstv_dsp_unload_plugin();
		return ok;
	}
	if (pref == WMSSTV_DSP_PREF_ARMV7) {
		ok = try_named_plugin(L"wmsstv_dsp_armv7.dll");
		if (!ok) wmsstv_dsp_unload_plugin();
		return ok;
	}
	if (pref == WMSSTV_DSP_PREF_X86_FP) {
		ok = try_named_plugin(L"wmsstv_dsp_x86_fp.dll");
		if (!ok) wmsstv_dsp_unload_plugin();
		return ok;
	}

	/* WMSSTV_DSP_PREF_AUTO: try highest-priority safe plugin, else built-in */
#if WMSSTV_ARCH_ARM
	if (try_named_plugin(L"wmsstv_dsp_armv7.dll"))   return 1;
	if (try_named_plugin(L"wmsstv_dsp_vfpv2.dll"))   return 1;
	if (try_named_plugin(L"wmsstv_dsp_armv5te.dll")) return 1;
#elif WMSSTV_ARCH_X86
	if (try_named_plugin(L"wmsstv_dsp_x86_fp.dll"))  return 1;
#endif
	wmsstv_dsp_unload_plugin();
	return 1;
}

extern "C" void wmsstv_dsp_loader_init(void)
{
	wmsstv_dsp_init();
	wmsstv_dsp_loader_apply(load_pref_ini(), 0);
}

extern "C" wmsstv_dsp_pref_t wmsstv_dsp_loader_get_pref(void)
{
	return g_pref;
}

extern "C" int wmsstv_dsp_run_microbench(
	const wmsstv_dsp_vtable_t *vt, uint32_t audio_blocks_1024, wmsstv_dsp_bench_result_t *out_res)
{
	const int32_t blk = 1024;
	int16_t *pcm;
	int32_t *fq8;
	uint32_t *mag;
	wmsstv_fm_demod_state_t *fms;
	uint32_t ph = 0U, inc = (uint32_t)(((uint64_t)1900U << 32) / 11025U);
	DWORD t0, t1, t2, t3;
	uint32_t k;
	double sec;

	if (!vt || !out_res || audio_blocks_1024 == 0) return 0;
	memset(out_res, 0, sizeof(*out_res));
	pcm = (int16_t *)malloc((size_t)blk * sizeof(int16_t));
	fq8 = (int32_t *)malloc((size_t)blk * sizeof(int32_t));
	mag = (uint32_t *)malloc(128U * sizeof(uint32_t));
	fms = (wmsstv_fm_demod_state_t *)calloc(1, sizeof(wmsstv_fm_demod_state_t));
	if (!pcm || !fq8 || !mag || !fms) {
		free(pcm); free(fq8); free(mag); free(fms);
		return 0;
	}

	wmsstv_fm_demod_state_init(fms, 11025U, 1700, 1950);
	t0 = GetTickCount();
	for (k = 0; k < audio_blocks_1024; ++k) {
		vt->dds_sine_q15(&ph, inc, 26000, pcm, blk);
	}
	t1 = GetTickCount();
	for (k = 0; k < audio_blocks_1024; ++k) {
		vt->sstv_fm_demod(fms, pcm, fq8, blk);
	}
	t2 = GetTickCount();
	for (k = 0; k < audio_blocks_1024 * 4U; ++k) {
		vt->fft256_mag(pcm + ((k & 3U) * 256U), mag);
	}
	t3 = GetTickCount();

	sec = ((double)audio_blocks_1024 * (double)blk) / 11025.0;
	out_res->backend_name = vt->backend_name;
	out_res->dds_ms = (uint32_t)(t1 - t0);
	out_res->demod_ms = (uint32_t)(t2 - t1);
	out_res->fft_ms = (uint32_t)(t3 - t2);
	out_res->audio_sec = sec;
	out_res->demod_rtf = (sec * 1000.0) / ((out_res->demod_ms > 0U) ? (double)out_res->demod_ms : 1.0);

	free(fms); free(mag); free(fq8); free(pcm);
	return 1;
}
