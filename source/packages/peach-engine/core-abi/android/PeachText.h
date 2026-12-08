#pragma once

#include "../../native/core/peach_core_text.h"
#include "../vector/glyph-outline.h"
#include <jni.h>

peach_status peachAndroidTextInstall(peach_core* core, JNIEnv* env, jobject activity);
void peachAndroidTextInvalidate();
void peachAndroidVectorText(const peach_vector::VectorText& text, peach_vector::GlyphOutline& path);
