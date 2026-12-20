#include "peach_core_audio.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <new>
#include <string>

struct peach_audio {
  peach_audio_host host;
  uint32_t id;
  std::string src, preload = "auto", crossOrigin, errorMessage;
  bool crossOriginNull = true;
  double currentTime = 0, duration = std::numeric_limits<double>::quiet_NaN();
  double volume = 1, playbackRate = 1, bufferedEnd = 0;
  uint32_t paused = 1, ended = 0, readyState = 0, muted = 0;
  uint32_t loop = 0, preservesPitch = 0, autoplay = 0, errorCode = 0;

  void send(peach_audio_request_kind kind, uint32_t field = 0, double number = 0,
            const char* text = nullptr, size_t len = 0) {
    const peach_audio_request request{this, kind, field, number, {text, len}};
    host.request(host.user, &request);
  }
};

extern "C" peach_status peach_audio_create(const peach_audio_host* host, const char* src, size_t len,
                                           peach_audio** out) {
  static uint32_t nextId = 1;
  if (!host || !host->request || !out || (!src && len)) return PEACH_E_INVALID;
  if (!nextId) return PEACH_E_STATE;
  auto audio = new (std::nothrow) peach_audio;
  if (!audio) return PEACH_E_NO_MEMORY;
  audio->host = *host;
  audio->id = nextId++;
  if (src) audio->src.assign(src, len);
  *out = audio;
  audio->send(PEACH_AUDIO_CREATE, 0, 0, audio->src.empty() ? nullptr : audio->src.data(), audio->src.size());
  return PEACH_OK;
}

extern "C" uint32_t peach_audio_id(const peach_audio* audio) { return audio ? audio->id : 0; }

extern "C" void peach_audio_destroy(peach_audio* audio) {
  if (!audio) return;
  audio->send(PEACH_AUDIO_DISPOSE);
  delete audio;
}

extern "C" peach_status peach_audio_get_number(const peach_audio* audio, peach_audio_property property, double* out) {
  if (!audio || !out) return PEACH_E_INVALID;
  switch (property) {
    case PEACH_AUDIO_CURRENT_TIME: *out = audio->currentTime; break;
    case PEACH_AUDIO_DURATION: *out = audio->duration; break;
    case PEACH_AUDIO_PAUSED: *out = audio->paused; break;
    case PEACH_AUDIO_ENDED: *out = audio->ended; break;
    case PEACH_AUDIO_READY_STATE: *out = audio->readyState; break;
    case PEACH_AUDIO_NETWORK_STATE: *out = 0; break;
    case PEACH_AUDIO_VOLUME: *out = audio->volume; break;
    case PEACH_AUDIO_MUTED: *out = audio->muted; break;
    case PEACH_AUDIO_LOOP: *out = audio->loop; break;
    case PEACH_AUDIO_PLAYBACK_RATE: *out = audio->playbackRate; break;
    case PEACH_AUDIO_PRESERVES_PITCH: *out = audio->preservesPitch; break;
    case PEACH_AUDIO_AUTOPLAY: *out = audio->autoplay; break;
    case PEACH_AUDIO_BUFFERED_END: *out = audio->bufferedEnd; break;
    default: return PEACH_E_INVALID;
  }
  return PEACH_OK;
}

extern "C" peach_status peach_audio_get_text(const peach_audio* audio, peach_audio_property property, peach_service_text* out) {
  if (!audio || !out) return PEACH_E_INVALID;
  const std::string* value;
  switch (property) {
    case PEACH_AUDIO_SRC:
    case PEACH_AUDIO_CURRENT_SRC: value = &audio->src; break;
    case PEACH_AUDIO_PRELOAD: value = &audio->preload; break;
    case PEACH_AUDIO_CROSS_ORIGIN:
      if (audio->crossOriginNull) { *out = {nullptr, 0}; return PEACH_OK; }
      value = &audio->crossOrigin; break;
    default: return PEACH_E_INVALID;
  }
  *out = {value->c_str(), value->size()};
  return PEACH_OK;
}

extern "C" peach_status peach_audio_set_number(peach_audio* audio, peach_audio_property property, double value) {
  if (!audio) return PEACH_E_INVALID;
  switch (property) {
    case PEACH_AUDIO_CURRENT_TIME: value = std::max(0.0, std::isfinite(value) ? value : 0.0); audio->currentTime = value; break;
    case PEACH_AUDIO_VOLUME: value = std::max(0.0, std::min(1.0, std::isfinite(value) ? value : 0.0)); audio->volume = value; break;
    case PEACH_AUDIO_PLAYBACK_RATE: value = std::isfinite(value) ? value : 1; audio->playbackRate = value; break;
    case PEACH_AUDIO_MUTED: audio->muted = value != 0; value = audio->muted; break;
    case PEACH_AUDIO_LOOP: audio->loop = value != 0; value = audio->loop; break;
    case PEACH_AUDIO_PRESERVES_PITCH: audio->preservesPitch = value != 0; value = audio->preservesPitch; break;
    case PEACH_AUDIO_AUTOPLAY: audio->autoplay = value != 0; value = audio->autoplay; break;
    default: return PEACH_E_INVALID;
  }
  audio->send(PEACH_AUDIO_SET_NUMBER, property, value);
  return PEACH_OK;
}

extern "C" peach_status peach_audio_set_text(peach_audio* audio, peach_audio_property property, const char* value, size_t len) {
  if (!audio || (!value && len)) return PEACH_E_INVALID;
  std::string* target;
  switch (property) {
    case PEACH_AUDIO_SRC: target = &audio->src; audio->errorCode = 0; audio->errorMessage.clear(); break;
    case PEACH_AUDIO_PRELOAD: if (!value) return PEACH_E_INVALID; target = &audio->preload; break;
    case PEACH_AUDIO_CROSS_ORIGIN: target = &audio->crossOrigin; audio->crossOriginNull = !value; break;
    default: return PEACH_E_INVALID;
  }
  target->assign(value ? value : "", len);
  audio->send(PEACH_AUDIO_SET_TEXT, property, 0, value ? target->c_str() : nullptr, len);
  return PEACH_OK;
}

extern "C" peach_status peach_audio_send_command(peach_audio* audio, peach_audio_command command) {
  if (!audio) return PEACH_E_INVALID;
  switch (command) {
    case PEACH_AUDIO_PLAY: if (!audio->src.empty()) { audio->paused = 0; audio->ended = 0; } break;
    case PEACH_AUDIO_PAUSE: audio->paused = 1; break;
    case PEACH_AUDIO_LOAD: audio->currentTime = 0; audio->errorCode = 0; audio->errorMessage.clear(); break;
    default: return PEACH_E_INVALID;
  }
  audio->send(PEACH_AUDIO_COMMAND, command);
  return PEACH_OK;
}

extern "C" peach_status peach_audio_receive(peach_audio* audio, const peach_audio_snapshot* snapshot) {
  if (!audio || !snapshot || (!snapshot->error_message.data && snapshot->error_message.len)) return PEACH_E_INVALID;
  audio->currentTime = snapshot->current_time;
  audio->duration = snapshot->duration;
  audio->paused = snapshot->paused;
  audio->ended = snapshot->ended;
  audio->readyState = snapshot->ready_state;
  audio->bufferedEnd = snapshot->buffered_end;
  audio->volume = snapshot->volume;
  audio->muted = snapshot->muted;
  audio->playbackRate = snapshot->playback_rate;
  if (snapshot->error_code) {
    audio->errorCode = snapshot->error_code;
    audio->errorMessage.assign(snapshot->error_message.data ? snapshot->error_message.data : "", snapshot->error_message.len);
  } else {
    audio->errorCode = 0;
    audio->errorMessage.clear();
  }
  return PEACH_OK;
}

extern "C" peach_status peach_audio_get_error(const peach_audio* audio, uint32_t* code, peach_service_text* message) {
  if (!audio || !code || !message) return PEACH_E_INVALID;
  *code = audio->errorCode;
  *message = {audio->errorMessage.c_str(), audio->errorMessage.size()};
  return PEACH_OK;
}

extern "C" peach_status peach_audio_can_play_type(const char* type, size_t len, uint32_t* probably) {
  if ((!type && len) || !probably) return PEACH_E_INVALID;
  std::string lower(type ? type : "", len);
  for (char& c : lower) if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
  *probably = 0;
  for (const char* mime : {"audio/mpeg", "audio/mp3", "audio/wav", "audio/aac", "audio/m4a", "audio/mp4", "audio/ogg"})
    if (lower.find(mime) != std::string::npos) { *probably = 1; break; }
  return PEACH_OK;
}
