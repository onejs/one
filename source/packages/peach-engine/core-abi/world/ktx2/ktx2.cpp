#include "ktx2.h"

#include "basisu_transcoder.h"
#include "ktx2-licenses.h"

#include <memory>

namespace {
std::unique_ptr<basist::ktx2_transcoder> file;
}

const uint32_t* ktx2_open(const uint8_t* data, uint32_t size) {
  static uint32_t head[4];
  static const bool ready = (basist::basisu_transcoder_init(), true);
  auto next = std::make_unique<basist::ktx2_transcoder>();
  if (!ready || !next->init(data, size) || !next->start_transcoding() || next->get_layers() > 1) return nullptr;
  file = std::move(next);
  head[0] = file->get_width();
  head[1] = file->get_height();
  head[2] = file->get_levels();
  head[3] = file->get_faces();
  return head;
}

bool ktx2_level(uint32_t level, uint32_t face, bool astc, uint8_t* out, uint32_t blocks) {
  using Format = basist::transcoder_texture_format;
  return file && file->transcode_image_level(level, 0, face, out, blocks,
      astc ? Format::cTFASTC_4x4_RGBA : Format::cTFBC7_RGBA);
}

void ktx2_close() { file.reset(); }
