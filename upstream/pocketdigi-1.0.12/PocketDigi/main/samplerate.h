#pragma once

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

#include "trx.h"
#include "../resample/resample.h"

typedef struct _SampleRateTemp		SampleRateTemp;

struct _SampleRateTemp
{
	int			nSampleRate;
	int			nPPM8000RX;
	int			nPPM8000TX;
	int			nPPM11025RX;
	int			nPPM11025TX;

	int			nCalibrationState;
	DWORD		nCalibrationTickCountStart;
	int 		nCalibrationSecondsTotal;
	int 		nCalibrationSecondsRemaining;
	int			nCalibrationLastPPM;
	int			nCalibrationBuffers;
};

typedef struct _SampleRateCfg		SampleRateCfg;

struct _SampleRateCfg
{
	int			nSampleRate;
	int			nPPM8000RX;
	int			nPPM8000TX;
	int			nPPM11025RX;
	int			nPPM11025TX;

	int			nBufSize;
	Resample   *pResampleRX;
	Resample   *pResampleRsId;
	Resample   *pResampleTX;

	/// Temporary data for sample rate calibration dialog
	SampleRateTemp *pTemp;
};

extern void	samplerate_init(SampleRateCfg *sr, int nBufSize);
extern void	samplerate_destroy(SampleRateCfg *sr);

/// Load sample rate configuration from registry.
/// If the registry is empty, add default values
extern void samplerate_load(SampleRateCfg *sr);
/// Set default sample rate configuration
extern void samplerate_load_defaults(SampleRateCfg *sr);
/// Store sample rate configuration in the registry
extern void samplerate_store(SampleRateCfg *sr);

extern BOOL	samplerate_edit(SampleRateCfg *sr);

#ifdef __cplusplus
}
#endif /* __cplusplus */

