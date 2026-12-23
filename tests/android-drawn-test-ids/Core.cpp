#include <jni.h>

namespace {
// what the core's scroller holds, one row a node
jobject rows = nullptr;
}

extern "C" JNIEXPORT void JNICALL Java_dev_peach_core_DrawnTestIdsCheck_draw(
    JNIEnv* env, jclass, jlongArray next) {
  rows = env->NewGlobalRef(next);
}

extern "C" JNIEXPORT jlongArray JNICALL Java_dev_peach_core_PeachDrawnAccessibility_read(
    JNIEnv*, jclass, jlong, jint, jlong, jlongArray) {
  return static_cast<jlongArray>(rows);
}

extern "C" JNIEXPORT jbyteArray JNICALL Java_dev_peach_core_PeachDrawnAccessibility_readText(
    JNIEnv*, jclass, jlong, jlong) {
  return nullptr;
}

extern "C" JNIEXPORT jlong JNICALL Java_dev_peach_core_PeachDrawnAccessibility_focus(
    JNIEnv*, jclass, jlong, jint) {
  return 0;
}
