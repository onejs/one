#include "PeachText.h"
#include "../closure/android-text.h"
#include "../closure/inline-text.h"
#include "../style/text_style.h"
#include "../text/text_record.h"
#include "../../native/text/word_fade.h"
#include "../peach_core_accessibility.h"
#include "../peach_core_css.h"
#include "../peach_core_dom_text.h"
#include "../../native/core/style/cascade/value_tokens.h"
#include "../../native/core/utf.h"
#include "peach_core_closure_fields.h"
#include <algorithm>
#include "include/core/SkData.h"
#include "include/core/SkFontArguments.h"
#include "include/core/SkStream.h"
#include "include/core/SkTypeface.h"
#include <cmath>
#include <limits>
#include <string>
#include <unordered_map>
#include <vector>

namespace {
template <typename T>
jint color(const T* rgba) {
  const auto channel = [](T value) {
    return static_cast<uint32_t>(std::lround(std::clamp(value, T{0}, T{1}) * 255));
  };
  return static_cast<jint>(channel(rgba[3]) << 24 | channel(rgba[0]) << 16 |
                           channel(rgba[1]) << 8 | channel(rgba[2]));
}

std::vector<jsize> offsets(const peach_text_record& record) {
  std::vector<jsize> result(record.len + 1);
  jsize index = 0;
  for (size_t i = 0; i < record.len; ++i) {
    const auto byte = static_cast<unsigned char>(record.utf8[i]);
    if ((byte & 0xc0) == 0x80) {
      result[i] = result[i - 1];
    } else {
      result[i] = index;
      index += byte >= 0xf0 ? 2 : 1;
    }
  }
  result.back() = index;
  return result;
}

jint horizontalGravity(uint32_t align) {
  switch (align) {
    case PEACH_ENUM_textAlign_center: return 1;
    case PEACH_ENUM_textAlign_left: return 3;
    case PEACH_ENUM_textAlign_right: return 5;
    case PEACH_ENUM_textAlign_end: return 0x00800005;
    default: return 0x00800003;  // Gravity.START
  }
}

struct Shaper {
  struct CachedParagraph {
    uint64_t revision;
    uint64_t paintRevision;
    jobject ref;
  };

  peach_core* core;
  JNIEnv* env;
  jobject peer;
  jclass paragraph;
  jfieldID density;
  jmethodID construct, run, attachment, metrics, measure, hit, rects, outline;
  jmethodID makeSingle, makeAndMeasureSingle, measureIntrinsic;
  jclass type, font, ink;
  jmethodID makeFont, makeInk, reducedMotion;
  jobject cachedMetrics;
  float cachedDensity;
  jdoubleArray scratchOut;
  std::unordered_map<peach_atom, jstring> familyStrings;
  std::unordered_map<peach_node, CachedParagraph> paragraphs;

  void clearCache() {
    if (!env) return;
    for (auto& [node, entry] : paragraphs) {
      if (entry.ref) env->DeleteGlobalRef(entry.ref);
    }
    paragraphs.clear();
    if (cachedMetrics) {
      env->DeleteGlobalRef(cachedMetrics);
      cachedMetrics = nullptr;
    }
    cachedDensity = 0;
  }

  void retire(peach_node node) {
    if (!env) return;
    const auto it = paragraphs.find(node);
    if (it == paragraphs.end()) return;
    if (it->second.ref) env->DeleteGlobalRef(it->second.ref);
    paragraphs.erase(it);
  }

  jobject displayMetrics() {
    if (cachedMetrics) return cachedMetrics;
    const auto display = env->CallObjectMethod(peer, metrics);
    if (!display || env->ExceptionCheck()) return nullptr;
    cachedDensity = env->GetFloatField(display, density);
    cachedMetrics = env->NewGlobalRef(display);
    env->DeleteLocalRef(display);
    return cachedMetrics;
  }

  jstring familyString(peach_atom atom) {
    const auto it = familyStrings.find(atom);
    if (it != familyStrings.end()) return it->second;
    const char* name = nullptr;
    size_t length = 0;
    peach_core_atom_string(core, atom, &name, &length);
    jstring ref = nullptr;
    if (length && name) {
      if (const auto local = env->NewStringUTF(name)) {
        ref = static_cast<jstring>(env->NewGlobalRef(local));
        env->DeleteLocalRef(local);
      }
    }
    familyStrings.emplace(atom, ref);
    return ref;
  }

  static void paragraphStyle(const peach_paragraph_props& style, jint& gravity, jint& direction) {
    gravity = horizontalGravity(style.text_align);
    direction = style.writing_direction == PEACH_ENUM_writingDirection_rtl ? 4
        : style.writing_direction == PEACH_ENUM_writingDirection_ltr ? 3 : 1;
  }

  bool isSingleFast(const peach_text_record& record, const peach_font_descriptor*& descriptor) const {
    if (record.run_count != 1) return false;
    const auto& span = record.runs[0];
    if (span.kind != PEACH_TEXT_RUN_TEXT || span.start != 0 || span.end != record.len) return false;
    if (color(span.background) != 0) return false;
    const peach_font_descriptor* found = nullptr;
    if (peach_font_read(core, span.font, &found) != PEACH_OK || !found || found->feature_count != 0)
      return false;
    descriptor = found;
    return true;
  }

  jobject storeCached(peach_node node, uint64_t revision, uint64_t paintRevision, jobject local) {
    if (!local || !node) return local;
    const auto global = env->NewGlobalRef(local);
    env->DeleteLocalRef(local);
    auto& entry = paragraphs[node];
    if (entry.ref) env->DeleteGlobalRef(entry.ref);
    entry = {revision, paintRevision, global};
    return global;
  }

  jobject findCached(const peach_text_record& record) const {
    if (!record.node) return nullptr;
    const auto it = paragraphs.find(record.node);
    if (it != paragraphs.end() && it->second.revision == record.revision
        && it->second.paintRevision == record.paint_revision) {
      return it->second.ref;
    }
    return nullptr;
  }

  jobject makeSingleLocal(const peach_text_record& record, const peach_font_descriptor& descriptor,
      bool andMeasure, double maximum) {
    const auto display = displayMetrics();
    if (!display) return nullptr;
    const auto bytes = env->NewByteArray(static_cast<jsize>(record.len));
    if (!bytes) return nullptr;
    if (record.len)
      env->SetByteArrayRegion(bytes, 0, static_cast<jsize>(record.len),
          reinterpret_cast<const jbyte*>(record.utf8));
    jint gravity = 0, direction = 0;
    paragraphStyle(record.paragraph, gravity, direction);
    const auto& style = record.paragraph;
    const auto& span = record.runs[0];
    const auto family = familyString(descriptor.family);
    const jint flags = (span.allow_font_scaling ? 1 : 0) | (descriptor.italic ? 2 : 0)
        | ((span.decoration & PEACH_TEXT_DECORATION_UNDERLINE) ? 4 : 0)
        | ((span.decoration & PEACH_TEXT_DECORATION_LINE_THROUGH) ? 8 : 0);
    jobject result;
    if (andMeasure) {
      result = env->CallObjectMethod(peer, makeAndMeasureSingle, display, bytes,
          static_cast<jint>(style.number_of_lines), static_cast<jint>(style.ellipsize_mode),
          gravity, direction, static_cast<jboolean>(style.text_align == PEACH_ENUM_textAlign_justify),
          static_cast<jboolean>(style.include_font_padding), static_cast<jlong>(record.revision),
          static_cast<jlong>(record.paint_revision), record.content_insets[0], record.content_insets[1],
          record.content_insets[2], record.content_insets[3], family, static_cast<jint>(descriptor.weight),
          flags, color(span.color), color(span.shadow_color), static_cast<jfloat>(descriptor.size),
          static_cast<jfloat>(span.letter_spacing), static_cast<jfloat>(span.line_height),
          static_cast<jfloat>(span.max_font_size_multiplier), static_cast<jfloat>(span.shadow_offset[0]),
          static_cast<jfloat>(span.shadow_offset[1]), static_cast<jfloat>(span.shadow_radius),
          maximum, scratchOut);
    } else {
      result = env->CallObjectMethod(peer, makeSingle, display, bytes,
          static_cast<jint>(style.number_of_lines), static_cast<jint>(style.ellipsize_mode),
          gravity, direction, static_cast<jboolean>(style.text_align == PEACH_ENUM_textAlign_justify),
          static_cast<jboolean>(style.include_font_padding), static_cast<jlong>(record.revision),
          static_cast<jlong>(record.paint_revision), record.content_insets[0], record.content_insets[1],
          record.content_insets[2], record.content_insets[3], family, static_cast<jint>(descriptor.weight),
          flags, color(span.color), color(span.shadow_color), static_cast<jfloat>(descriptor.size),
          static_cast<jfloat>(span.letter_spacing), static_cast<jfloat>(span.line_height),
          static_cast<jfloat>(span.max_font_size_multiplier), static_cast<jfloat>(span.shadow_offset[0]),
          static_cast<jfloat>(span.shadow_offset[1]), static_cast<jfloat>(span.shadow_radius));
    }
    env->DeleteLocalRef(bytes);
    if (env->ExceptionCheck()) {
      if (result) env->DeleteLocalRef(result);
      return nullptr;
    }
    return result;
  }

  jobject makeFullLocal(const peach_text_record& record, const std::vector<jsize>& indices) {
    const auto bytes = env->NewByteArray(static_cast<jsize>(record.len));
    const auto insets = env->NewDoubleArray(4);
    if (!bytes || !insets) return nullptr;
    if (record.len)
      env->SetByteArrayRegion(bytes, 0, static_cast<jsize>(record.len),
          reinterpret_cast<const jbyte*>(record.utf8));
    env->SetDoubleArrayRegion(insets, 0, 4, record.content_insets);
    jint gravity = 0, direction = 0;
    paragraphStyle(record.paragraph, gravity, direction);
    const auto& style = record.paragraph;
    const auto result = env->NewObject(paragraph, construct, bytes,
        static_cast<jint>(style.number_of_lines), static_cast<jint>(style.ellipsize_mode),
        gravity, direction, static_cast<jboolean>(style.text_align == PEACH_ENUM_textAlign_justify),
        static_cast<jboolean>(style.include_font_padding), static_cast<jlong>(record.revision),
        static_cast<jlong>(record.paint_revision), insets);
    env->DeleteLocalRef(insets);
    env->DeleteLocalRef(bytes);
    if (!result) return nullptr;
    const auto display = displayMetrics();
    if (!display) {
      env->DeleteLocalRef(result);
      return nullptr;
    }
    const float scale = cachedDensity;
    for (size_t i = 0; i < record.run_count && !env->ExceptionCheck(); ++i) {
      const auto& span = record.runs[i];
      if (span.kind == PEACH_TEXT_RUN_ATTACHMENT) {
        const auto pixels = [&](double size) -> jint {
          return std::isfinite(size) ? static_cast<jint>(std::ceil(size * scale)) : 0;
        };
        env->CallVoidMethod(result, attachment, indices[span.start], indices[span.end],
            pixels(span.attachment_size[0]), pixels(span.attachment_size[1]));
        continue;
      }
      const peach_font_descriptor* fontDesc;
      if (peach_font_read(core, span.font, &fontDesc) != PEACH_OK) continue;
      const auto family = familyString(fontDesc->family);
      std::string settings;
      for (size_t f = 0; f < fontDesc->feature_count; ++f) {
        const auto& feature = fontDesc->features[f];
        if (!settings.empty()) settings += ", ";
        settings += "'";
        for (int shift = 24; shift >= 0; shift -= 8)
          settings += static_cast<char>((feature.tag >> shift) & 0xff);
        settings += "' ";
        settings += std::to_string(feature.value);
      }
      const auto features = settings.empty() ? nullptr : env->NewStringUTF(settings.c_str());
      const jint flags = (span.allow_font_scaling ? 1 : 0) | (fontDesc->italic ? 2 : 0)
          | ((span.decoration & PEACH_TEXT_DECORATION_UNDERLINE) ? 4 : 0)
          | ((span.decoration & PEACH_TEXT_DECORATION_LINE_THROUGH) ? 8 : 0);
      env->CallVoidMethod(result, run, peer, display, indices[span.start], indices[span.end], family,
          static_cast<jint>(fontDesc->weight), flags, color(span.color), color(span.background),
          color(span.shadow_color), static_cast<jfloat>(fontDesc->size),
          static_cast<jfloat>(span.letter_spacing), static_cast<jfloat>(span.line_height),
          static_cast<jfloat>(span.max_font_size_multiplier), static_cast<jfloat>(span.shadow_offset[0]),
          static_cast<jfloat>(span.shadow_offset[1]), static_cast<jfloat>(span.shadow_radius), features);
      if (features) env->DeleteLocalRef(features);
    }
    if (env->ExceptionCheck()) {
      env->DeleteLocalRef(result);
      return nullptr;
    }
    return result;
  }

  jobject getOrMake(const peach_text_record& record, bool& ownedLocal) {
    ownedLocal = false;
    if (const auto cached = findCached(record)) return cached;
    const peach_font_descriptor* descriptor = nullptr;
    jobject local = isSingleFast(record, descriptor)
        ? makeSingleLocal(record, *descriptor, false, 0)
        : makeFullLocal(record, offsets(record));
    if (!local) return nullptr;
    if (record.node) return storeCached(record.node, record.revision, record.paint_revision, local);
    ownedLocal = true;
    return local;
  }
};

Shaper shaper{};
}

void peachAndroidTextInvalidate() {
  shaper.clearCache();
}

peach_status peachAndroidTextInstall(peach_core* core, JNIEnv* env, jobject activity) {
  const bool installed = shaper.core == core;
  shaper.clearCache();
  for (auto& [atom, str] : shaper.familyStrings) {
    if (str) shaper.env->DeleteGlobalRef(str);
  }
  shaper.familyStrings.clear();
  if (shaper.env) {
    if (shaper.peer) shaper.env->DeleteGlobalRef(shaper.peer);
    if (shaper.paragraph) shaper.env->DeleteGlobalRef(shaper.paragraph);
    if (shaper.type) shaper.env->DeleteGlobalRef(shaper.type);
    if (shaper.font) shaper.env->DeleteGlobalRef(shaper.font);
    if (shaper.ink) shaper.env->DeleteGlobalRef(shaper.ink);
    if (shaper.scratchOut) shaper.env->DeleteGlobalRef(shaper.scratchOut);
  }
  shaper.peer = nullptr;
  shaper.paragraph = nullptr;
  shaper.type = nullptr;
  shaper.font = nullptr;
  shaper.ink = nullptr;
  shaper.scratchOut = nullptr;
  const auto type = env->FindClass("dev/peach/core/PeachText");
  const auto paragraph = env->FindClass("dev/peach/core/PeachText$Paragraph");
  const auto display = env->FindClass("android/util/DisplayMetrics");
  const auto fontType = env->FindClass("android/graphics/fonts/Font");
  const auto inkType = env->FindClass("dev/peach/core/PeachText$Ink");
  if (env->ExceptionCheck()) return PEACH_E_HOST;
  const auto constructor = env->GetMethodID(type, "<init>", "(Ldev/peach/core/PeachActivity;)V");
  const auto peer = env->NewObject(type, constructor, activity);
  if (!peer) return PEACH_E_HOST;
  const auto scratchLocal = env->NewDoubleArray(7);
  if (!scratchLocal) return PEACH_E_HOST;
  shaper = {
    core, env, env->NewGlobalRef(peer), static_cast<jclass>(env->NewGlobalRef(paragraph)),
    env->GetFieldID(display, "density", "F"),
    env->GetMethodID(paragraph, "<init>", "([BIIIIZZJJ[D)V"),
    env->GetMethodID(paragraph, "run", "(Ldev/peach/core/PeachText;Landroid/util/DisplayMetrics;IILjava/lang/String;IIIIIFFFFFFFLjava/lang/String;)V"),
    env->GetMethodID(paragraph, "attachment", "(IIII)V"),
    env->GetMethodID(type, "metrics", "()Landroid/util/DisplayMetrics;"),
    env->GetMethodID(type, "measure", "(Ldev/peach/core/PeachText$Paragraph;DIDI)[D"),
    env->GetMethodID(type, "hit", "(Ldev/peach/core/PeachText$Paragraph;DDDD)I"),
    env->GetMethodID(type, "rects", "(Ldev/peach/core/PeachText$Paragraph;DDII)[D"),
    env->GetMethodID(type, "outline", "([BFFFI[BZFF)[F"),
    env->GetMethodID(type, "makeSingle",
        "(Landroid/util/DisplayMetrics;[BIIIIZZJJDDDDLjava/lang/String;IIIIFFFFFFF)Ldev/peach/core/PeachText$Paragraph;"),
    env->GetMethodID(type, "makeAndMeasureSingle",
        "(Landroid/util/DisplayMetrics;[BIIIIZZJJDDDDLjava/lang/String;IIIIFFFFFFFD[D)Ldev/peach/core/PeachText$Paragraph;"),
    env->GetMethodID(type, "measureIntrinsic",
        "(Ldev/peach/core/PeachText$Paragraph;Landroid/util/DisplayMetrics;D[D)V"),
    static_cast<jclass>(env->NewGlobalRef(type)),
    static_cast<jclass>(env->NewGlobalRef(fontType)),
    static_cast<jclass>(env->NewGlobalRef(inkType)),
    env->GetStaticMethodID(type, "font", "(Ljava/nio/ByteBuffer;ILjava/lang/String;)Landroid/graphics/fonts/Font;"),
    env->GetMethodID(inkType, "<init>",
        "([Landroid/graphics/fonts/Font;[F[I[F[F[I[FIII[FZI[B)V"),
    env->GetStaticMethodID(type, "reducedMotion", "()Z"),
    nullptr, 0.0f,
    static_cast<jdoubleArray>(env->NewGlobalRef(scratchLocal)),
    {}, {}
  };
  env->DeleteLocalRef(scratchLocal);
  env->DeleteLocalRef(peer);
  env->DeleteLocalRef(type);
  env->DeleteLocalRef(paragraph);
  env->DeleteLocalRef(display);
  env->DeleteLocalRef(fontType);
  env->DeleteLocalRef(inkType);
  if (env->ExceptionCheck()) {
    shaper.core = installed ? core : nullptr;
    return PEACH_E_HOST;
  }
  // the core already points at static &shaper; re-registering fails once a root is set
  if (installed) return PEACH_OK;
  const auto activityType = env->GetObjectClass(activity);
  env->CallVoidMethod(activity, env->GetMethodID(activityType, "registerBundledFonts", "()V"));
  env->DeleteLocalRef(activityType);
  if (env->ExceptionCheck()) return PEACH_E_HOST;
  const peach_text_shaper callbacks{
    &shaper,
    [](void* user, const peach_text_record* record, double width, peach_measure_mode widthMode,
        double height, peach_measure_mode heightMode, peach_text_layout* out) -> peach_status {
      auto& host = *static_cast<Shaper*>(user);
      bool owned = false;
      const auto paragraph = host.getOrMake(*record, owned);
      if (!paragraph) return PEACH_E_HOST;
      auto* env = host.env;
      const auto measurements = static_cast<jdoubleArray>(env->CallObjectMethod(
          host.peer, host.measure, paragraph, width, static_cast<jint>(widthMode),
          height, static_cast<jint>(heightMode)));
      if (owned) env->DeleteLocalRef(paragraph);
      if (!measurements) return PEACH_E_HOST;
      jdouble values[6];
      env->GetDoubleArrayRegion(measurements, 0, 6, values);
      out->width = values[0];
      out->height = values[1];
      out->first_baseline = values[2];
      out->last_baseline = values[3];
      out->first_line_ascender = values[4];
      out->lines = static_cast<uint32_t>(values[5]);
      for (size_t i = 0; i < out->attachment_count; ++i) {
        jdouble box[4];
        env->GetDoubleArrayRegion(measurements, static_cast<jsize>(6 + i * 4), 4, box);
        out->attachments[i] = {box[0], box[1], box[2], box[3]};
      }
      env->DeleteLocalRef(measurements);
      return PEACH_OK;
    },
    [](void* user, const peach_text_record* record, double width, double height, double x,
        double y, size_t* run, size_t* offset) -> peach_status {
      auto& host = *static_cast<Shaper*>(user);
      *run = *offset = SIZE_MAX;
      const auto indices = offsets(*record);
      bool owned = false;
      const auto paragraph = host.getOrMake(*record, owned);
      if (!paragraph) return PEACH_E_HOST;
      const jint index = host.env->CallIntMethod(host.peer, host.hit, paragraph, width, height, x, y);
      if (owned) host.env->DeleteLocalRef(paragraph);
      if (index < 0 || index >= indices.back()) return PEACH_OK;
      const auto point = std::upper_bound(indices.begin(), indices.end(), index) - 1;
      const auto byte = static_cast<size_t>(std::lower_bound(indices.begin(), point, *point) - indices.begin());
      for (size_t i = 0; i < record->run_count; ++i) {
        if (byte < record->runs[i].end) {
          *run = i;
          *offset = byte;
          break;
        }
      }
      return PEACH_OK;
    },
    [](void* user, const peach_text_record* record, double width, double height, size_t start,
        size_t end, peach_rect* out, size_t capacity, size_t* count) -> peach_status {
      auto& host = *static_cast<Shaper*>(user);
      const auto indices = offsets(*record);
      bool owned = false;
      const auto paragraph = host.getOrMake(*record, owned);
      if (!paragraph) return PEACH_E_HOST;
      auto* env = host.env;
      const auto bounds = static_cast<jdoubleArray>(env->CallObjectMethod(
          host.peer, host.rects, paragraph, width, height, indices[start], indices[end]));
      if (owned) env->DeleteLocalRef(paragraph);
      if (!bounds) return PEACH_E_HOST;
      *count = static_cast<size_t>(env->GetArrayLength(bounds)) / 4;
      for (size_t i = 0; i < std::min(capacity, *count); ++i) {
        jdouble box[4];
        env->GetDoubleArrayRegion(bounds, static_cast<jsize>(i * 4), 4, box);
        out[i] = {box[0], box[1], box[2], box[3]};
      }
      env->DeleteLocalRef(bounds);
      return PEACH_OK;
    }
  };
  const peach_core_impl::TextIntrinsicShaper intrinsic{
    [](void* user, const peach_text_record* record, double maximum) -> peach_core_impl::TextIntrinsicMeasurement {
      auto& host = *static_cast<Shaper*>(user);
      peach_core_impl::TextIntrinsicMeasurement fail{};
      fail.metrics.width = std::numeric_limits<double>::quiet_NaN();
      const auto display = host.displayMetrics();
      if (!display) return fail;
      const auto cached = host.findCached(*record);
      if (cached) {
        host.env->CallVoidMethod(host.peer, host.measureIntrinsic, cached, display, maximum, host.scratchOut);
        if (host.env->ExceptionCheck()) return fail;
      } else {
        const peach_font_descriptor* descriptor = nullptr;
        if (host.isSingleFast(*record, descriptor)) {
          const auto local = host.makeSingleLocal(*record, *descriptor, true, maximum);
          if (!local) return fail;
          if (record->node) host.storeCached(record->node, record->revision, record->paint_revision, local);
          else host.env->DeleteLocalRef(local);
        } else {
          bool owned = false;
          const auto para = host.getOrMake(*record, owned);
          if (!para) return fail;
          host.env->CallVoidMethod(host.peer, host.measureIntrinsic, para, display, maximum, host.scratchOut);
          if (owned) host.env->DeleteLocalRef(para);
          if (host.env->ExceptionCheck()) return fail;
        }
      }
      jdouble values[7];
      host.env->GetDoubleArrayRegion(host.scratchOut, 0, 7, values);
      peach_core_impl::TextIntrinsicMeasurement answer{};
      answer.metrics.width = values[0];
      answer.metrics.height = values[1];
      answer.metrics.first_baseline = values[2];
      answer.metrics.last_baseline = values[3];
      answer.metrics.first_line_ascender = values[4];
      answer.metrics.lines = static_cast<uint32_t>(values[5]);
      answer.singleLine = values[6] != 0.0;
      return answer;
    }
  };
  const auto status = peach_core_impl::textSetShaper(core, &callbacks,
      [](void* user, peach_node node) { static_cast<Shaper*>(user)->retire(node); },
      nullptr, false, nullptr, intrinsic);
  if (status != PEACH_OK) shaper.core = nullptr;
  if (status == PEACH_OK) {
    peach_core_impl::textSetFadeMotionQuery(core, [](void* user) {
      const auto& host = *static_cast<const Shaper*>(user);
      return host.env->CallStaticBooleanMethod(host.type, host.reducedMotion) == JNI_TRUE;
    });
  }
  return status;
}

extern "C" JNIEXPORT void JNICALL Java_dev_peach_core_PeachText_applyFades(
    JNIEnv* env, jclass, jlong core, jint surface, jobject mount) {
  struct Apply {
    JNIEnv* env;
    jobject mount;
    peach_core* core;
    jmethodID apply = nullptr;
    std::vector<jint> values;
  } apply{env, mount, reinterpret_cast<peach_core*>(core)};
  peach_core_impl::textVisitFades(apply.core, surface, &apply,
    [](void* user, peach_node node, std::span<const peach_text::WordFadeSpan> spans) {
      auto& host = *static_cast<Apply*>(user);
      if (peach_core_impl::painterApplyDrawnTextFade(host.core, node, spans)) return;
      auto* env = host.env;
      if (env->ExceptionCheck()) return;
      if (!host.apply) {
        const auto type = env->GetObjectClass(host.mount);
        host.apply = env->GetMethodID(type, "applyTextFades", "(J[I)V");
        env->DeleteLocalRef(type);
        if (!host.apply) return;
      }
      jintArray fades = nullptr;
      if (!spans.empty()) {
        host.values.clear();
        for (const auto& span : spans) {
          host.values.push_back(span.start);
          host.values.push_back(span.end);
          host.values.push_back(static_cast<jint>(std::lround(span.alpha * 255)));
        }
        const auto count = static_cast<jsize>(host.values.size());
        fades = env->NewIntArray(count);
        if (!fades) return;
        env->SetIntArrayRegion(fades, 0, count, host.values.data());
      }
      env->CallVoidMethod(host.mount, host.apply, static_cast<jlong>(node), fades);
      if (fades) env->DeleteLocalRef(fades);
    });
}

void peachAndroidVectorText(const peach_vector::VectorText& text, peach_vector::GlyphOutline& path) {
  auto* env = shaper.env;
  const auto utf8 = [env](const std::string& value) {
    const auto length = static_cast<jsize>(value.size());
    const auto bytes = env->NewByteArray(length);
    if (bytes && length)
      env->SetByteArrayRegion(bytes, 0, length, reinterpret_cast<const jbyte*>(value.data()));
    return bytes;
  };
  const auto value = utf8(text.text);
  if (!value) return;
  const auto family = utf8(text.family);
  const auto outline = family ? static_cast<jfloatArray>(env->CallObjectMethod(
      shaper.peer, shaper.outline, value, static_cast<jfloat>(text.x),
      static_cast<jfloat>(text.y), static_cast<jfloat>(text.size), static_cast<jint>(text.weight),
      family, static_cast<jboolean>(text.italic), static_cast<jfloat>(text.spacing),
      static_cast<jfloat>(text.anchor))) : nullptr;
  env->DeleteLocalRef(value);
  if (family) env->DeleteLocalRef(family);
  if (!outline) return;
  std::vector<jfloat> words(env->GetArrayLength(outline));
  env->GetFloatArrayRegion(outline, 0, words.size(), words.data());
  env->DeleteLocalRef(outline);
  for (size_t i = 0; i < words.size(); i += 7) {
    const auto* p = words.data() + i + 1;
    switch (static_cast<int>(words[i])) {
      case 'M': path.move(p[0], p[1]); break;
      case 'L': path.line(p[0], p[1]); break;
      case 'Q': path.quad(p[0], p[1], p[2], p[3]); break;
      case 'C': path.cubic(p[0], p[1], p[2], p[3], p[4], p[5]); break;
      case 'Z': path.close(); break;
    }
  }
}

jint peachAndroidColor(const float* rgba) { return color(rgba); }
jint peachAndroidColor(const double* rgba) { return color(rgba); }

extern "C" JNIEXPORT jobject JNICALL Java_dev_peach_core_PeachText_read(
    JNIEnv* env, jclass, jlong handle, jlong node, jlong revision, jlong paintRevision) {
  auto* core = reinterpret_cast<peach_core*>(handle);
  const peach_text_record* record;
  if (peach_text_record_read(core, static_cast<peach_node>(node), &record) != PEACH_OK ||
      (record->revision == static_cast<uint64_t>(revision) &&
       record->paint_revision == static_cast<uint64_t>(paintRevision))) return nullptr;
  bool owned = false;
  const auto para = shaper.getOrMake(*record, owned);
  if (!para) return nullptr;
  return owned ? para : env->NewLocalRef(para);
}

extern "C" JNIEXPORT jfloatArray JNICALL Java_dev_peach_core_PeachText_selection(
    JNIEnv* env, jclass, jlong handle, jlong node, jfloat density) {
  auto* core = reinterpret_cast<peach_core*>(handle);
  const size_t count = peach_selection_highlights(core, node, nullptr, 0);
  if (!count) return nullptr;
  std::vector<peach_rect> boxes(count);
  peach_selection_highlights(core, node, boxes.data(), count);
  std::vector<jfloat> coordinates;
  coordinates.reserve(count * 4);
  for (const auto& box : boxes) {
    coordinates.push_back(box.x * density);
    coordinates.push_back(box.y * density);
    coordinates.push_back((box.x + box.width) * density);
    coordinates.push_back((box.y + box.height) * density);
  }
  const auto length = static_cast<jsize>(coordinates.size());
  auto result = env->NewFloatArray(length);
  if (result) env->SetFloatArrayRegion(result, 0, length, coordinates.data());
  return result;
}

extern "C" JNIEXPORT jboolean JNICALL Java_dev_peach_core_PeachMount_rightToLeft(
    JNIEnv*, jclass, jlong handle, jlong node) {
  peach_css_text_style style;
  return peach_node_css_text_style(reinterpret_cast<peach_core*>(handle), node, &style) && style.rtl;
}

extern "C" JNIEXPORT jobjectArray JNICALL Java_dev_peach_core_PeachMount_readDOMField(
    JNIEnv* env, jclass, jlong handle, jlong node, jfloat density, jintArray target, jfloatArray font) {
  peach_element_geometry geometry{};
  if (peach_node_read_geometry(reinterpret_cast<peach_core*>(handle), node, &geometry) != PEACH_OK)
    return nullptr;
  const auto& box = geometry.content_box;
  const auto pixels = [density](double value) {
    return static_cast<jint>(std::lround(std::max(0.0, value) * density));
  };
  peach_css_text_style style{};
  if (!peach_node_css_text_style(reinterpret_cast<peach_core*>(handle), node, &style)) return nullptr;
  const jint field[] = {pixels(box.x), pixels(box.y),
      pixels(geometry.offset_rect.width - box.x - box.width),
      pixels(geometry.offset_rect.height - box.y - box.height),
      horizontalGravity(style.text_align), style.text_align == PEACH_ENUM_textAlign_justify};
  env->SetIntArrayRegion(target, 0, std::size(field), field);
  const jfloat typography[] = {float(style.font_weight), float(style.italic),
      float(style.font_size > 0 ? style.letter_spacing / style.font_size : 0)};
  env->SetFloatArrayRegion(font, 0, std::size(typography), typography);
  const auto families = peach::css::fontFamilyNames({style.font_family, style.font_family_size});
  auto names = env->NewObjectArray(families.size(), env->FindClass("java/lang/String"), nullptr);
  for (size_t i = 0; i < families.size(); ++i) {
    const auto text = peach::utf16(families[i].name);
    const auto family = env->NewString(reinterpret_cast<const jchar*>(text.data()), text.size());
    env->SetObjectArrayElement(names, i, family);
    env->DeleteLocalRef(family);
  }
  return names;
}

extern "C" JNIEXPORT jboolean JNICALL Java_dev_peach_core_PeachDrawnSurface_hiddenContent(
    JNIEnv* env, jclass, jlong handle, jlong node, jfloat density, jfloatArray target) {
  peach_element_geometry geometry{};
  if (peach_node_read_geometry(reinterpret_cast<peach_core*>(handle), node, &geometry) != PEACH_OK)
    return JNI_FALSE;
  const auto pixels = [density](double value) { return static_cast<jfloat>(std::max(0.0, value) * density); };
  const jfloat hidden[] = {pixels(geometry.scroll_top),
      pixels(geometry.scroll_height - geometry.client_height - geometry.scroll_top),
      pixels(geometry.scroll_left),
      pixels(geometry.scroll_width - geometry.client_width - geometry.scroll_left)};
  env->SetFloatArrayRegion(target, 0, 4, hidden);
  return JNI_TRUE;
}

namespace {
// android keeps a read-only view of the direct buffer while native draws need its bytes,
// even if the Java Font has already gone away.
struct InlineFont {
  sk_sp<const SkData> data;
  jweak buffer = nullptr;
  jweak font = nullptr;
};
std::unordered_map<SkTypefaceID, InlineFont> inlineFonts;

jobject inlineFont(JNIEnv* env, SkTypeface* typeface) {
  const auto id = typeface->uniqueID();
  if (const auto found = inlineFonts.find(id); found != inlineFonts.end()) {
    if (const auto font = env->NewLocalRef(found->second.font)) return font;
    if (env->ExceptionCheck()) return nullptr;
  }
  static unsigned misses = 0;
  if (++misses % 32 == 0) {
    std::erase_if(inlineFonts, [&](const auto& entry) {
      const auto& held = entry.second;
      if (!env->IsSameObject(held.buffer, nullptr)) return false;
      env->DeleteWeakGlobalRef(held.buffer);
      env->DeleteWeakGlobalRef(held.font);
      return true;
    });
  }
  int index = 0;
  const auto stream = typeface->openStream(&index);
  if (!stream) return nullptr;
  auto& held = inlineFonts[id];
  auto buffer = env->NewLocalRef(held.buffer);
  if (!buffer) {
    if (env->ExceptionCheck()) return nullptr;
    held.data = stream->getData();
    if (!held.data) held.data = SkData::MakeFromStream(stream.get(), stream->getLength());
    if (!held.data) return nullptr;
    buffer = env->NewDirectByteBuffer(const_cast<void*>(held.data->data()), static_cast<jlong>(held.data->size()));
    if (!buffer) return nullptr;
    env->DeleteWeakGlobalRef(held.buffer);
    held.buffer = env->NewWeakGlobalRef(buffer);
    if (!held.buffer) return nullptr;
  }
  std::string variations;
  const int axes = typeface->getVariationDesignPosition({});
  if (axes > 0) {
    std::vector<SkFontArguments::VariationPosition::Coordinate> position(axes);
    typeface->getVariationDesignPosition(position);
    for (const auto& axis : position) {
      if (!variations.empty()) variations += ", ";
      variations += "'";
      for (int shift = 24; shift >= 0; shift -= 8)
        variations += static_cast<char>((axis.axis >> shift) & 0xff);
      variations += "' " + std::to_string(axis.value);
    }
  }
  const auto settings = env->NewStringUTF(variations.c_str());
  if (!settings) return nullptr;
  const auto font = env->CallStaticObjectMethod(shaper.type, shaper.makeFont, buffer, index, settings);
  env->DeleteLocalRef(buffer);
  env->DeleteLocalRef(settings);
  if (env->ExceptionCheck() || !font) return nullptr;
  env->DeleteWeakGlobalRef(held.font);
  held.font = env->NewWeakGlobalRef(font);
  return held.font ? font : nullptr;
}

template <typename Array, typename Value>
Array array(JNIEnv* env, Array (JNIEnv::*make)(jsize),
    void (JNIEnv::*fill)(Array, jsize, jsize, const Value*), const std::vector<Value>& values) {
  const auto result = (env->*make)(static_cast<jsize>(values.size()));
  if (result && !values.empty()) (env->*fill)(result, 0, static_cast<jsize>(values.size()), values.data());
  return result;
}
}  // namespace

// the page's own face for a family, from a stylesheet or the Fonts module
extern "C" JNIEXPORT jobject JNICALL Java_dev_peach_core_PeachMount_pageFont(
    JNIEnv* env, jclass, jlong handle, jstring family, jint weight, jboolean italic) {
  const auto fonts = peach_core_impl::painterAppFonts(reinterpret_cast<peach_core*>(handle));
  if (!fonts) return nullptr;
  const auto* chars = env->GetStringChars(family, nullptr);
  if (!chars) return nullptr;
  const auto name = peach::utf8({reinterpret_cast<const char16_t*>(chars), size_t(env->GetStringLength(family))});
  env->ReleaseStringChars(family, chars);
  const auto face = fonts->matchFamilyStyle(name.c_str(), SkFontStyle(weight, SkFontStyle::kNormal_Width,
      italic ? SkFontStyle::kItalic_Slant : SkFontStyle::kUpright_Slant));
  return face ? inlineFont(env, face.get()) : nullptr;
}

extern "C" JNIEXPORT jobject JNICALL Java_dev_peach_core_PeachText_inlineInk(
    JNIEnv* env, jclass, jlong handle, jlong node) {
  auto* core = reinterpret_cast<peach_core*>(handle);
  peach_core_impl::InlineTextInk ink;
  std::vector<peach_core_impl::InlineDecorationStroke> decorations;
  peach_core_impl::CssSelectionPaint selection;
  std::vector<SkRect> selectionRects;
  const auto* glyphs = peach_core_impl::painterInlineGlyphs(core, static_cast<peach_node>(node), ink,
      decorations, selection, selectionRects);
  if (!glyphs) return nullptr;
  const auto count = std::count_if(glyphs->begin(), glyphs->end(), [](const auto& run) { return !run.ids.empty(); });
  const auto fontArray = env->NewObjectArray(static_cast<jsize>(count), shaper.font, nullptr);
  if (!fontArray) return nullptr;
  jsize index = 0;
  std::vector<jfloat> runs, positions, strokes, selected, shadow;
  std::vector<jint> ids, strokeColors;
  for (const auto& run : *glyphs) {
    if (run.ids.empty()) continue;
    const auto font = inlineFont(env, run.font.getTypeface());
    if (!font) return nullptr;
    env->SetObjectArrayElement(fontArray, index++, font);
    env->DeleteLocalRef(font);
    runs.insert(runs.end(), {run.font.getSize(), run.font.getScaleX(), run.font.getSkewX(),
        run.font.isEmbolden() ? 1.0f : 0.0f, static_cast<jfloat>(run.ids.size())});
    ids.insert(ids.end(), run.ids.begin(), run.ids.end());
    for (const auto& point : run.positions) positions.insert(positions.end(), {point.x(), point.y()});
  }
  for (const auto& stroke : decorations) {
    const auto& bounds = stroke.bounds;
    strokes.insert(strokes.end(), {bounds.left(), bounds.top(), bounds.right(), bounds.bottom(),
        static_cast<jfloat>(stroke.style), stroke.strike ? 1.0f : 0.0f});
    strokeColors.push_back(color(stroke.color.vec()));
  }
  for (const auto& bounds : selectionRects)
    selected.insert(selected.end(), {bounds.left(), bounds.top(), bounds.right(), bounds.bottom()});
  const auto& face = *ink.face;
  shadow = {static_cast<jfloat>(face.textShadowOffsetX), static_cast<jfloat>(face.textShadowOffsetY),
      static_cast<jfloat>(face.textShadowRadius * 0.5)};
  const bool filled = face.set & peach_core_impl::kSetFillColor;
  std::string label(peach_accessibility_label(core, node, nullptr, 0), '\0');
  peach_accessibility_label(core, node, label.data(), label.size());
  const auto runArray = array(env, &JNIEnv::NewFloatArray, &JNIEnv::SetFloatArrayRegion, runs);
  const auto idArray = array(env, &JNIEnv::NewIntArray, &JNIEnv::SetIntArrayRegion, ids);
  const auto positionArray = array(env, &JNIEnv::NewFloatArray, &JNIEnv::SetFloatArrayRegion, positions);
  const auto strokeArray = array(env, &JNIEnv::NewFloatArray, &JNIEnv::SetFloatArrayRegion, strokes);
  const auto strokeColorArray = array(env, &JNIEnv::NewIntArray, &JNIEnv::SetIntArrayRegion, strokeColors);
  const auto selectionArray = array(env, &JNIEnv::NewFloatArray, &JNIEnv::SetFloatArrayRegion, selected);
  const auto shadowArray = array(env, &JNIEnv::NewFloatArray, &JNIEnv::SetFloatArrayRegion, shadow);
  const auto labelArray = env->NewByteArray(static_cast<jsize>(label.size()));
  if (labelArray && !label.empty())
    env->SetByteArrayRegion(labelArray, 0, static_cast<jsize>(label.size()),
        reinterpret_cast<const jbyte*>(label.data()));
  const auto result = env->NewObject(shaper.ink, shaper.makeInk, fontArray, runArray, idArray,
      positionArray, strokeArray, strokeColorArray, selectionArray,
      selection.background ? color(selection.background->data()) : 0,
      selection.color ? color(selection.color->data()) : 0, color(face.textShadowColor), shadowArray,
      static_cast<jboolean>(filled), filled ? color(face.textFillColor) : 0, labelArray);
  for (const jobject local : {static_cast<jobject>(fontArray), static_cast<jobject>(runArray),
           static_cast<jobject>(idArray), static_cast<jobject>(positionArray),
           static_cast<jobject>(strokeArray), static_cast<jobject>(strokeColorArray),
           static_cast<jobject>(selectionArray), static_cast<jobject>(shadowArray),
           static_cast<jobject>(labelArray)})
    env->DeleteLocalRef(local);
  return result;
}
