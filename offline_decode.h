#ifndef OFFLINE_DECODE_H
#define OFFLINE_DECODE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

bool offline_scan_gain(const uint8_t *bytes, size_t size, uint32_t rate,
	uint8_t separation, bool (*cancelled)(void *), void *context, float *gain);
void offline_apply_gain(int16_t *samples, int frames, float gain);

#endif
