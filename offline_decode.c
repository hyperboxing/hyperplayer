#include "offline_decode.h"
#include "pt2play\pt2play.h"

#include <limits.h>
#include <math.h>

#define SCAN_SECONDS (10 * 60)
#define SCAN_CHUNK 4096
#define GATE_HOPS 4
#define GATE_BLOCKS (SCAN_SECONDS * 10 + 1)

typedef struct Biquad {
	double b0, b1, b2, a1, a2;
	double state[2][2];
} Biquad;

typedef struct LoudnessMeter {
	Biquad shelf, highPass;
	double hops[GATE_HOPS];
	double blocks[GATE_BLOCKS];
	double totalPower;
	uint32_t hopFrames, hop, inHop, blockCount, peak;
	uint64_t totalFrames;
} LoudnessMeter;

static void rescale_filter(Biquad *filter, uint32_t rate)
{
	const double ratio = rate / 48000.0;
	const double p = 1.0 + ratio;
	const double q = 1.0 - ratio;
	const double pp = p * p, pq = p * q, qq = q * q;
	const double a0 = pp + filter->a1 * pq + filter->a2 * qq;
	const double b0 = pp * filter->b0 + pq * filter->b1 + qq * filter->b2;
	const double b1 = 2.0 * pq * (filter->b0 + filter->b2) + (pp + qq) * filter->b1;
	const double b2 = qq * filter->b0 + pq * filter->b1 + pp * filter->b2;
	const double a1 = 2.0 * pq * (1.0 + filter->a2) + (pp + qq) * filter->a1;
	const double a2 = qq + pq * filter->a1 + pp * filter->a2;
	filter->b0 = b0 / a0;
	filter->b1 = b1 / a0;
	filter->b2 = b2 / a0;
	filter->a1 = a1 / a0;
	filter->a2 = a2 / a0;
}

static void init_meter(LoudnessMeter *meter, uint32_t rate)
{
	meter->shelf = (Biquad){
		.b0 = 1.53512485958697, .b1 = -2.69169618940638, .b2 = 1.19839281085285,
		.a1 = -1.69065929318241, .a2 = 0.73248077421585
	};
	meter->highPass = (Biquad){
		.b0 = 1.0, .b1 = -2.0, .b2 = 1.0,
		.a1 = -1.99004745483398, .a2 = 0.99007225036621
	};
	rescale_filter(&meter->shelf, rate);
	rescale_filter(&meter->highPass, rate);
	meter->hopFrames = (rate + 5) / 10;
}

static double filter_sample(Biquad *filter, int channel, double input)
{
	double *state = filter->state[channel];
	const double output = filter->b0 * input + state[0];
	state[0] = filter->b1 * input - filter->a1 * output + state[1];
	state[1] = filter->b2 * input - filter->a2 * output;
	return output;
}

static void measure_frames(LoudnessMeter *meter, const int16_t *samples, uint32_t frames)
{
	for (uint32_t i = 0; i < frames; i++)
	{
		double framePower = 0.0;
		for (int channel = 0; channel < 2; channel++)
		{
			const int sample = *samples++;
			const uint32_t peak = (uint32_t)(sample < 0 ? -sample : sample);
			if (peak > meter->peak)
				meter->peak = peak;
			const double weighted = filter_sample(&meter->highPass, channel,
				filter_sample(&meter->shelf, channel, sample / 32768.0));
			framePower += weighted * weighted;
		}

		meter->totalPower += framePower;
		meter->hops[meter->hop % GATE_HOPS] += framePower;
		if (++meter->inHop == meter->hopFrames)
		{
			meter->inHop = 0;
			if (++meter->hop >= GATE_HOPS)
			{
				double sum = 0.0;
				for (int h = 0; h < GATE_HOPS; h++)
					sum += meter->hops[h];
				meter->blocks[meter->blockCount++] = sum / (GATE_HOPS * meter->hopFrames);
			}
			meter->hops[meter->hop % GATE_HOPS] = 0.0;
		}
	}
	meter->totalFrames += frames;
}

static double gated_mean(const LoudnessMeter *meter, double threshold)
{
	double sum = 0.0;
	uint32_t count = 0;
	for (uint32_t i = 0; i < meter->blockCount; i++)
	{
		if (meter->blocks[i] > threshold)
		{
			sum += meter->blocks[i];
			count++;
		}
	}
	return count == 0 ? 0.0 : sum / count;
}

static float calculate_gain(const LoudnessMeter *meter)
{
	if (meter->peak == 0)
		return 1.0f;

	const double absoluteThreshold = pow(10.0, (-70.0 + 0.691) / 10.0);
	const double absoluteMean = gated_mean(meter, absoluteThreshold);
	const double integratedPower = absoluteMean > 0.0 ?
		gated_mean(meter, fmax(absoluteThreshold, absoluteMean / 10.0)) :
		meter->totalPower / (double)meter->totalFrames;
	const double targetPower = pow(10.0, (-18.0 + 0.691) / 10.0);
	const double loudnessGain = integratedPower > 0.0 ? sqrt(targetPower / integratedPower) : 1.0;
	const double peakGain = floor(32768.0 * pow(10.0, -1.0 / 20.0)) / meter->peak;
	return (float)fmin(loudnessGain, peakGain);
}

bool offline_scan_gain(const uint8_t *bytes, size_t size, uint32_t rate,
	uint8_t separation, bool (*cancelled)(void *), void *context, float *gain)
{
	if (gain == NULL || (cancelled != NULL && cancelled(context)) ||
		!pt2play_init(rate, separation))
		return false;

	bool ok = pt2play_load(bytes, size, NULL, 0) && pt2play_start_once();
	if (ok)
	{
		LoudnessMeter meter = {0};
		init_meter(&meter, rate);
		int16_t pcm[SCAN_CHUNK * 2];
		uint64_t remaining = (uint64_t)rate * SCAN_SECONDS;
		while (remaining > 0 && !pt2play_is_finished())
		{
			if (cancelled != NULL && cancelled(context))
			{
				ok = false;
				break;
			}
			const int32_t count = remaining < SCAN_CHUNK ? (int32_t)remaining : SCAN_CHUNK;
			const int32_t rendered = pt2play_render_once(pcm, count);
			if (rendered < 0)
			{
				ok = false;
				break;
			}
			measure_frames(&meter, pcm, (uint32_t)rendered);
			remaining -= (uint32_t)rendered;
		}
		if (ok)
			*gain = calculate_gain(&meter);
	}

	pt2play_shutdown();
	return ok;
}

void offline_apply_gain(int16_t *samples, int frames, float gain)
{
	if (frames <= 0 || gain == 1.0f)
		return;

	for (size_t i = 0; i < (size_t)frames * 2; i++)
	{
		const float sample = samples[i] * gain;
		const float rounded = sample + (sample >= 0.0f ? 0.5f : -0.5f);
		samples[i] = (int16_t)fminf(fmaxf(rounded, INT16_MIN), INT16_MAX);
	}
}
