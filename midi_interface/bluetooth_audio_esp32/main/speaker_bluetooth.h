#pragma once

// System Headers
#include <stdbool.h>

// 3rd Party Headers
#include "esp_a2dp_api.h"

// Dillon Tryhorn 2026

#ifdef __cplusplus
extern "C"
{
#endif

// Start speaker discovery or connection and provide audio from task callbacks
// Report readiness only while A2DP is actively streaming
void speaker_bluetooth_start(esp_a2d_source_data_cb_t audio_callback,
                             void (*ready_callback)(bool ready));

#ifdef __cplusplus
}
#endif
