#pragma once

#include "../../native/core/peach_core_text.h"
#include "../vector/glyph-outline.h"
#include <jni.h>

peach_status peachAndroidTextInstall(peach_core* core, JNIEnv* env, jobject activity);
void peachAndroidTextInvalidate();
// a css color as android packs one
jint peachAndroidColor(const float* rgba);
jint peachAndroidColor(const double* rgba);
void peachAndroidVectorText(const peach_vector::VectorText& text, peach_vector::GlyphOutline& path);
