/*
 * tests/sstv_bench/wav_io.h -- Minimal 16-bit mono PCM WAV reader/writer
 *
 * Strictly VC++ 9.0 (C++98) compatible.
 * Part of WMSSTV (GPLv2).
 */

#ifndef WMSSTV_BENCH_WAV_IO_H
#define WMSSTV_BENCH_WAV_IO_H

#include "common/compat_types.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void wav_write_u16_le(FILE *fp, uint16_t v)
{
	uint8_t b[2];
	b[0] = (uint8_t)(v & 0xFFU);
	b[1] = (uint8_t)((v >> 8) & 0xFFU);
	fwrite(b, 1, 2, fp);
}

static void wav_write_u32_le(FILE *fp, uint32_t v)
{
	uint8_t b[4];
	b[0] = (uint8_t)(v & 0xFFU);
	b[1] = (uint8_t)((v >> 8) & 0xFFU);
	b[2] = (uint8_t)((v >> 16) & 0xFFU);
	b[3] = (uint8_t)((v >> 24) & 0xFFU);
	fwrite(b, 1, 4, fp);
}

static uint16_t wav_read_u16_le(const uint8_t *p)
{
	return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

static uint32_t wav_read_u32_le(const uint8_t *p)
{
	return (uint32_t)p[0]
		| ((uint32_t)p[1] << 8)
		| ((uint32_t)p[2] << 16)
		| ((uint32_t)p[3] << 24);
}

static int wav_write_mono16(const char *path, uint32_t sample_rate, const int16_t *samples, size_t count)
{
	FILE    *fp = fopen(path, "wb");
	uint32_t data_bytes = (uint32_t)(count * 2U);
	uint32_t riff_size  = 36U + data_bytes;

	if (fp == NULL) {
		return 0;
	}
	fwrite("RIFF", 1, 4, fp);
	wav_write_u32_le(fp, riff_size);
	fwrite("WAVE", 1, 4, fp);

	fwrite("fmt ", 1, 4, fp);
	wav_write_u32_le(fp, 16U);
	wav_write_u16_le(fp, 1U);                /* PCM */
	wav_write_u16_le(fp, 1U);                /* Mono */
	wav_write_u32_le(fp, sample_rate);
	wav_write_u32_le(fp, sample_rate * 2U);  /* ByteRate */
	wav_write_u16_le(fp, 2U);                /* BlockAlign */
	wav_write_u16_le(fp, 16U);               /* BitsPerSample */

	fwrite("data", 1, 4, fp);
	wav_write_u32_le(fp, data_bytes);
	if (count > 0U && fwrite(samples, sizeof(int16_t), count, fp) != count) {
		fclose(fp);
		return 0;
	}
	fclose(fp);
	return 1;
}

static int wav_read_mono16(const char *path, uint32_t *out_rate, int16_t **out_samples, size_t *out_count)
{
	FILE    *fp = fopen(path, "rb");
	uint8_t  hdr[12];
	uint32_t sr = 0;
	int      found_fmt = 0;

	if (fp == NULL || out_samples == NULL || out_count == NULL) {
		if (fp != NULL) { fclose(fp); }
		return 0;
	}
	*out_samples = NULL;
	*out_count   = 0;

	if (fread(hdr, 1, 12, fp) != 12 || memcmp(hdr, "RIFF", 4) != 0 || memcmp(hdr + 8, "WAVE", 4) != 0) {
		fclose(fp);
		return 0;
	}

	for (;;) {
		uint8_t  ch[8];
		uint32_t csize;
		if (fread(ch, 1, 8, fp) != 8) {
			break;
		}
		csize = wav_read_u32_le(ch + 4);
		if (memcmp(ch, "fmt ", 4) == 0 && csize >= 16U) {
			uint8_t fmt[16];
			if (fread(fmt, 1, 16, fp) != 16) { break; }
			if (wav_read_u16_le(fmt) != 1U || wav_read_u16_le(fmt + 2) != 1U || wav_read_u16_le(fmt + 14) != 16U) {
				fclose(fp);
				return 0;
			}
			sr = wav_read_u32_le(fmt + 4);
			found_fmt = 1;
			if (csize > 16U) { fseek(fp, (long)(csize - 16U), SEEK_CUR); }
		} else if (memcmp(ch, "data", 4) == 0 && found_fmt) {
			size_t   cnt = (size_t)(csize / 2U);
			int16_t *buf = (int16_t *)malloc(cnt * sizeof(int16_t));
			if (buf == NULL || fread(buf, sizeof(int16_t), cnt, fp) != cnt) {
				free(buf);
				fclose(fp);
				return 0;
			}
			fclose(fp);
			if (out_rate != NULL) { *out_rate = sr; }
			*out_samples = buf;
			*out_count   = cnt;
			return 1;
		} else {
			fseek(fp, (long)((csize + 1U) & ~1U), SEEK_CUR);
		}
	}

	fclose(fp);
	return 0;
}

#endif /* WMSSTV_BENCH_WAV_IO_H */
