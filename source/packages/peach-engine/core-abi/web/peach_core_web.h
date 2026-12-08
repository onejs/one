#ifndef PEACH_CORE_WEB_H_
#define PEACH_CORE_WEB_H_

#include "../../native/core/peach_core.h"

#ifdef __cplusplus
extern "C" {
#endif

// the browser host's half of the abi, linked into the web builds
// (specs/peach/light-web.md). the browser fetches and decodes images itself.

// host services whose load_resource calls the module's `env` import
// peach_web_load_resource with the same arguments
const peach_host_services* peach_web_services(void);
peach_status peach_web_set_nested_scroll_handler(peach_core* core, uint32_t enabled);
// calls the env imports peach_web_focus, peach_web_key, peach_web_activate and peach_web_close
peach_status peach_web_set_focus_client(peach_core* core, uint32_t enabled);
peach_status peach_web_install_gesture_pointer_client(peach_core* core);
// the color a UIKit host resolves for one -apple-system-* keyword: record holds
// light then dark rgba as eight doubles in 0 to 1, then the keyword's bytes
peach_status peach_web_set_platform_color(peach_core* core, const uint8_t* record, size_t length);
// the font a UIKit host resolves for one -apple-system-* text style keyword: record holds its
// point size at each of the twelve content size categories and its css weight as doubles,
// then the keyword's bytes
peach_status peach_web_set_platform_font(peach_core* core, const uint8_t* record, size_t length);
// the content size category, 0 for extra small through 11 for accessibility xxxl
peach_status peach_web_set_text_size(peach_core* core, uint32_t text_size);
peach_status peach_web_negotiate_responder(peach_core* core, peach_node target, uint32_t phase, peach_node* out);
// a loading resource decoded at width by height pixels, or 0 by 0 when its
// fetch or decode failed. rgba carries the unpremultiplied pixels for a core
// that rasters them (closure-v1); the light core leaves them to the browser.
peach_status peach_web_resource(peach_core* core, peach_resource resource, uint32_t width,
    uint32_t height, const uint8_t* rgba, size_t len);

// out holds capacity words. a short buffer abandons the commit.
peach_status peach_web_apply_commit(peach_core* core, peach_surface surface,
    const uint32_t* commands, size_t length, const uint8_t* payload, size_t byteLength,
    uint32_t* out, size_t capacity);

#ifdef __cplusplus
}
#endif

#endif
