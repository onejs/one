package dev.peach.core;

import java.util.function.BiConsumer;
import org.json.JSONObject;

final class PeachLanguageModel {
  void call(String method, JSONObject options, BiConsumer<String, String> reply) {
    if (method.equals("getAvailability")) {
      reply.accept("{\"available\":false,\"reason\":\"unsupported\"}", null);
    } else {
      reply.accept(null, "E_LANGUAGE_MODEL: The on-device language model is unsupported.");
    }
  }
}
