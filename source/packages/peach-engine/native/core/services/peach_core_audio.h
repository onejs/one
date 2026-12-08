#ifndef PEACH_CORE_AUDIO_H_
#define PEACH_CORE_AUDIO_H_

#include "../peach_core.h"
#include "peach_core_services.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct peach_audio peach_audio;

typedef enum peach_audio_property {
  PEACH_AUDIO_SRC = 0,
  PEACH_AUDIO_CURRENT_SRC,
  PEACH_AUDIO_CURRENT_TIME,
  PEACH_AUDIO_DURATION,
  PEACH_AUDIO_PAUSED,
  PEACH_AUDIO_ENDED,
  PEACH_AUDIO_READY_STATE,
  PEACH_AUDIO_NETWORK_STATE,
  PEACH_AUDIO_VOLUME,
  PEACH_AUDIO_MUTED,
  PEACH_AUDIO_LOOP,
  PEACH_AUDIO_PLAYBACK_RATE,
  PEACH_AUDIO_PRESERVES_PITCH,
  PEACH_AUDIO_PRELOAD,
  PEACH_AUDIO_CROSS_ORIGIN,
  PEACH_AUDIO_AUTOPLAY,
  PEACH_AUDIO_BUFFERED_END,
} peach_audio_property;

typedef enum peach_audio_command {
  PEACH_AUDIO_PLAY = 0,
  PEACH_AUDIO_PAUSE,
  PEACH_AUDIO_LOAD,
} peach_audio_command;

typedef enum peach_audio_request_kind {
  PEACH_AUDIO_CREATE = 0,
  PEACH_AUDIO_SET_NUMBER,
  PEACH_AUDIO_SET_TEXT,
  PEACH_AUDIO_COMMAND,
  PEACH_AUDIO_DISPOSE,
} peach_audio_request_kind;


// text is borrowed for the callback; null data is distinct from empty text.
typedef struct peach_audio_request {
  peach_audio* audio;
  peach_audio_request_kind kind;
  uint32_t field;
  double number;
  peach_service_text text;
} peach_audio_request;

typedef struct peach_audio_host {
  void* user;
  void (*request)(void* user, const peach_audio_request* request);
} peach_audio_host;

typedef struct peach_audio_snapshot {
  double current_time, duration, buffered_end, volume, playback_rate;
  uint32_t paused, ended, ready_state, muted;
  uint32_t error_code;
  peach_service_text error_message;
} peach_audio_snapshot;

// the host performs playback and decoding. the core owns the client's state,
// normalizes writes and applies each host snapshot before event delivery.
peach_status peach_audio_create(const peach_audio_host* host, const char* src, size_t len,
                                peach_audio** out);
void peach_audio_destroy(peach_audio* audio);
uint32_t peach_audio_id(const peach_audio* audio);
peach_status peach_audio_get_number(const peach_audio* audio, peach_audio_property property, double* out);
peach_status peach_audio_get_text(const peach_audio* audio, peach_audio_property property, peach_service_text* out);
peach_status peach_audio_set_number(peach_audio* audio, peach_audio_property property, double value);
peach_status peach_audio_set_text(peach_audio* audio, peach_audio_property property, const char* value, size_t len);
peach_status peach_audio_send_command(peach_audio* audio, peach_audio_command command);
peach_status peach_audio_receive(peach_audio* audio, const peach_audio_snapshot* snapshot);
peach_status peach_audio_get_error(const peach_audio* audio, uint32_t* code, peach_service_text* message);
peach_status peach_audio_can_play_type(const char* type, size_t len, uint32_t* probably);

#ifdef __cplusplus
}
#endif

#endif
