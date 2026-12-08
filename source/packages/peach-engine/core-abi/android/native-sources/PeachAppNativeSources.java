package dev.peach.core;

import android.content.Context;
import dev.onejs.one.app.OneAppNativeSourceReply;
import dev.onejs.one.app.OneAppNativeSources;
import java.util.function.BiConsumer;
import org.json.JSONArray;
import org.json.JSONException;

final class PeachAppNativeSources {
  static PeachActivity.NativeSources attach(Context context, BiConsumer<String, String> emit) {
    OneAppNativeSources registry = new OneAppNativeSources(context, emit);
    return new PeachActivity.NativeSources() {
      @Override public void call(String payload, BiConsumer<String, String> reply) {
        try {
          JSONArray args = new JSONArray(payload);
          registry.call(args.getString(0), args.getString(1), args.getString(2), args.getString(3),
              new OneAppNativeSourceReply() {
                @Override public void resolve(String json) { reply.accept(json, null); }
                @Override public void reject(String code, String message) {
                  reply.accept(null, code + ": " + message);
                }
              });
        } catch (JSONException error) {
          reply.accept(null, "E_NATIVE_SOURCE: " + error.getMessage());
        }
      }

      @Override public void close() { registry.close(); }
    };
  }
}
