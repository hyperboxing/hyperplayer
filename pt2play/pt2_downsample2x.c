#include <stdint.h>
#include <stdbool.h>
#include <stdlib.h>
#include <math.h>
#include "pt2_internal.h" 

#define NUM_TAPS 59  
#define CENTER_TAP ((NUM_TAPS - 1) / 2)


#define C00  0.50000000000000f
#define C01  0.31679609962928f
#define C03 -0.10163877066856f
#define C05  0.05646939759172f
#define C07 -0.03589869172828f
#define C09  0.02384893442862f
#define C11 -0.01596102646846f
#define C13  0.01054794795196f
#define C15 -0.00678935474634f
#define C17  0.00420731862183f
#define C19 -0.00248066436637f
#define C21  0.00137207386220f
#define C23 -0.00069823637245f
#define C25  0.00031710491117f
#define C27 -0.00012143320790f
#define C29  0.00003501888526f

 


















static _Thread_local float delayL[29], delayR[29];

void clearDownsample2xStates(void)
{
	for (int i = 0; i < 29; i++)
		delayL[i] = delayR[i] = 0.0f;
}

static inline float downsample2x(float *t, float sample1, float sample2)
{
	const float x00 = sample2 * C00, x01 = sample1 * C01;
	const float x03 = sample1 * C03, x05 = sample1 * C05;
	const float x07 = sample1 * C07, x09 = sample1 * C09;
	const float x11 = sample1 * C11, x13 = sample1 * C13;
	const float x15 = sample1 * C15, x17 = sample1 * C17;
	const float x19 = sample1 * C19, x21 = sample1 * C21;
	const float x23 = sample1 * C23, x25 = sample1 * C25;
	const float x27 = sample1 * C27, x29 = sample1 * C29;

	const float out = t[28] + x29;

	t[28] = t[27] + x27;
	t[27] = t[26] + x25;
	t[26] = t[25] + x23;
	t[25] = t[24] + x21;
	t[24] = t[23] + x19;
	t[23] = t[22] + x17;
	t[22] = t[21] + x15;
	t[21] = t[20] + x13;
	t[20] = t[19] + x11;
	t[19] = t[18] + x09;
	t[18] = t[17] + x07;
	t[17] = t[16] + x05;
	t[16] = t[15] + x03;
	t[15] = t[14] + x01;
	t[14] = t[13] + x01 + x00;
	t[13] = t[12] + x03;
	t[12] = t[11] + x05;
	t[11] = t[10] + x07;
	t[10] = t[9] + x09;
	t[9] = t[8] + x11;
	t[8] = t[7] + x13;
	t[7] = t[6] + x15;
	t[6] = t[5] + x17;
	t[5] = t[4] + x19;
	t[4] = t[3] + x21;
	t[3] = t[2] + x23;
	t[2] = t[1] + x25;
	t[1] = t[0] + x27;
	t[0] =         x29;

	return out;
}

float downsample2x_L(float sample1, float sample2)
{
	return downsample2x(delayL, sample1, sample2);
}

float downsample2x_R(float sample1, float sample2)
{
	return downsample2x(delayR, sample1, sample2);
}





static const float fHalfbandKernel[NUM_TAPS] =
{
	C29, 0.0f,
	C27, 0.0f,
	C25, 0.0f,
	C23, 0.0f,
	C21, 0.0f,
	C19, 0.0f,
	C17, 0.0f,
	C15, 0.0f,
	C13, 0.0f,
	C11, 0.0f,
	C09, 0.0f,
	C07, 0.0f,
	C05, 0.0f,
	C03, 0.0f,
	C01, C00,
	C01, 0.0f,
	C03, 0.0f,
	C05, 0.0f,
	C07, 0.0f,
	C09, 0.0f,
	C11, 0.0f,
	C13, 0.0f,
	C15, 0.0f,
	C17, 0.0f,
	C19, 0.0f,
	C21, 0.0f,
	C23, 0.0f,
	C25, 0.0f,
	C27, 0.0f,
	C29
};

static double dDownsample2x(double *fSamples, int32_t offset, int32_t sampleLength)
{
	double dVal = 0.0;
	for (int32_t i = 0; i < NUM_TAPS; i++)
	{
		const int32_t tapOffset = offset + (i - CENTER_TAP);

		double dSmp;
		if (tapOffset < 0)
			dSmp = fSamples[0];
		else if (tapOffset >= sampleLength)
			dSmp = fSamples[sampleLength-1];
		else
			dSmp = fSamples[tapOffset];

		dVal += dSmp * (double)fHalfbandKernel[i];
	}

	return dVal;
}

static float fDownsample2x(float *fSamples, int32_t offset, int32_t sampleLength)
{
	float fVal = 0.0f;
	for (int32_t i = 0; i < NUM_TAPS; i++)
	{
		const int32_t tapOffset = offset + (i - CENTER_TAP);

		float fSmp;
		if (tapOffset < 0)
			fSmp = fSamples[0];
		else if (tapOffset >= sampleLength)
			fSmp = fSamples[sampleLength-1];
		else
			fSmp = fSamples[tapOffset];

		fVal += fSmp * fHalfbandKernel[i];
	}

	return fVal;
}

static float fDownsample2x_U8(uint8_t *samplesU8, int32_t offset, int32_t sampleLength)
{
	float fVal = 0.0f;
	for (int32_t i = 0; i < NUM_TAPS; i++)
	{
		const int32_t tapOffset = offset + (i - CENTER_TAP);

		float fSmp;
		if (tapOffset < 0)
			fSmp = samplesU8[0];
		else if (tapOffset >= sampleLength)
			fSmp = samplesU8[sampleLength-1];
		else
			fSmp = samplesU8[tapOffset];

		fVal += (fSmp - 128.0f) * fHalfbandKernel[i];
	}

	return fVal;
}

static float fDownsample2x_S8(int8_t *samplesS8, int32_t offset, int32_t sampleLength)
{
	float fVal = 0.0f;
	for (int32_t i = 0; i < NUM_TAPS; i++)
	{
		const int32_t tapOffset = offset + (i - CENTER_TAP);

		float fSmp;
		if (tapOffset < 0)
			fSmp = samplesS8[0];
		else if (tapOffset >= sampleLength)
			fSmp = samplesS8[sampleLength-1];
		else
			fSmp = samplesS8[tapOffset];

		fVal += fSmp * fHalfbandKernel[i];
	}

	return fVal;
}

static float fDownsample2x_S16(int16_t *samplesS16, int32_t offset, int32_t sampleLength)
{
	float fVal = 0.0f;
	for (int32_t i = 0; i < NUM_TAPS; i++)
	{
		const int32_t tapOffset = offset + (i - CENTER_TAP);

		float fSmp;
		if (tapOffset < 0)
			fSmp = samplesS16[0];
		else if (tapOffset >= sampleLength)
			fSmp = samplesS16[sampleLength-1];
		else
			fSmp = samplesS16[tapOffset];

		fVal += fSmp * fHalfbandKernel[i];
	}

	return fVal;
}

static double dDownsample2x_S32(int32_t *samplesS32, int32_t offset, int32_t sampleLength)
{
	double dVal = 0.0;
	for (int32_t i = 0; i < NUM_TAPS; i++)
	{
		const int32_t tapOffset = offset + (i - CENTER_TAP);


		double dSmp;
		if (tapOffset < 0)
			dSmp = samplesS32[0];
		else if (tapOffset >= sampleLength)
			dSmp = samplesS32[sampleLength-1];
		else
			dSmp = samplesS32[tapOffset];

		dVal += dSmp * (double)fHalfbandKernel[i];
	}

	return dVal;
}



void downsample2xDouble(double *buffer, uint32_t originalLength)
{
	int32_t offset = 0;
	for (uint32_t i = 0; i < originalLength / 2; i++, offset += 2)
		buffer[i] = dDownsample2x(buffer, offset, originalLength);
}

void downsample2xFloat(float *buffer, uint32_t originalLength)
{
	int32_t offset = 0;
	for (uint32_t i = 0; i < originalLength / 2; i++, offset += 2)
		buffer[i] = fDownsample2x(buffer, offset, originalLength);
}



bool downsample2x8BitU(uint8_t *buffer, uint32_t originalLength)
{
	uint32_t newLength = originalLength / 2;
	if (newLength > (uint32_t)config.maxSampleLength)
		newLength = config.maxSampleLength;

	float *fBuffer = (float *)malloc(newLength * sizeof (float));
	if (fBuffer == NULL)
		return false;

	float fPeak = 0.0f;

	int32_t offset = 0;
	for (uint32_t i = 0; i < newLength; i++, offset += 2)
	{
		fBuffer[i] = fDownsample2x_U8(buffer, offset, originalLength);

		const float fAbsSmp = fabsf(fBuffer[i]);
		if (fAbsSmp > fPeak)
			fPeak = fAbsSmp;
	}

	

	float fAmp = 1.0f;
	if (fPeak > 0.0f)
		fAmp = INT8_MAX / fPeak;

	for (uint32_t i = 0; i < newLength; i++)
		buffer[i] = (uint8_t)roundf(fBuffer[i] * fAmp) + 128;

	free(fBuffer);
	return true;
}

bool downsample2x8Bit(int8_t *buffer, uint32_t originalLength)
{
	uint32_t newLength = originalLength / 2;
	if (newLength > (uint32_t)config.maxSampleLength)
		newLength = config.maxSampleLength;

	float *fBuffer = (float *)malloc(newLength * sizeof (float));
	if (fBuffer == NULL)
		return false;

	float fPeak = 0.0f;

	int32_t offset = 0;
	for (uint32_t i = 0; i < newLength; i++, offset += 2)
	{
		fBuffer[i] = fDownsample2x_S8(buffer, offset, originalLength);

		const float fAbsSmp = fabsf(fBuffer[i]);
		if (fAbsSmp > fPeak)
			fPeak = fAbsSmp;
	}

	

	float fAmp = 1.0f;
	if (fPeak > 0.0f)
		fAmp = INT8_MAX / fPeak;

	for (uint32_t i = 0; i < newLength; i++)
		buffer[i] = (int8_t)roundf(fBuffer[i] * fAmp);

	free(fBuffer);
	return true;
}

bool downsample2x16Bit(int16_t *buffer, uint32_t originalLength)
{
	uint32_t newLength = originalLength / 2;

	if (newLength > (uint32_t)config.maxSampleLength)
		newLength = config.maxSampleLength;

	float *fBuffer = (float *)malloc(newLength * sizeof (float));
	if (fBuffer == NULL)
		return false;

	float fPeak = 0.0f;

	int32_t offset = 0;
	for (uint32_t i = 0; i < newLength; i++, offset += 2)
	{
		fBuffer[i] = fDownsample2x_S16(buffer, offset, originalLength);

		const float fAbsSmp = fabsf(fBuffer[i]);
		if (fAbsSmp > fPeak)
			fPeak = fAbsSmp;
	}

	

	float fAmp = 1.0f;
	if (fPeak > 0.0f)
		fAmp = INT16_MAX / fPeak;

	for (uint32_t i = 0; i < newLength; i++)
		buffer[i] = (int16_t)roundf(fBuffer[i] * fAmp);

	free(fBuffer);
	return true;
}

bool downsample2x32Bit(int32_t *buffer, uint32_t originalLength)
{
	uint32_t newLength = originalLength / 2;
	if (newLength > (uint32_t)config.maxSampleLength)
		newLength = config.maxSampleLength;

	double *dBuffer = (double *)malloc(newLength * sizeof (double));
	if (dBuffer == NULL)
		return false;

	double dPeak = 0.0;

	int32_t offset = 0;
	for (uint32_t i = 0; i < newLength; i++, offset += 2)
	{
		dBuffer[i] = dDownsample2x_S32(buffer, offset, originalLength);

		const double dAbsSmp = fabs(dBuffer[i]);
		if (dAbsSmp > dPeak)
			dPeak = dAbsSmp;
	}

	

	double dAmp = 1.0;
	if (dPeak > 0.0)
		dAmp = INT32_MAX / dPeak;

	for (uint32_t i = 0; i < newLength; i++)
		buffer[i] = (int32_t)round(dBuffer[i] * dAmp);

	free(dBuffer);
	return true;
}
