package dev.peach.core;

import com.google.common.util.concurrent.FutureCallback;
import com.google.common.util.concurrent.Futures;
import com.google.common.util.concurrent.MoreExecutors;
import com.google.mlkit.genai.common.FeatureStatus;
import com.google.mlkit.genai.prompt.GenerateContentRequest;
import com.google.mlkit.genai.prompt.GenerateContentResponse;
import com.google.mlkit.genai.prompt.Generation;
import com.google.mlkit.genai.prompt.SystemInstruction;
import com.google.mlkit.genai.prompt.TextPart;
import com.google.mlkit.genai.prompt.java.GenerativeModelFutures;
import java.util.function.BiConsumer;
import org.json.JSONObject;

final class PeachLanguageModel {
  private GenerativeModelFutures model;

  void call(String method, JSONObject options, BiConsumer<String, String> reply) throws Exception {
    boolean generate = method.equals("generate");
    if (!generate && !method.equals("getAvailability")) {
      reply.accept(null, "E_LANGUAGE_MODEL: Unknown language model method " + method);
      return;
    }
    TextPart prompt = generate ? new TextPart(options.getString("prompt")) : null;
    String instructions = options.optString("instructions");
    if (model == null) model = GenerativeModelFutures.from(Generation.INSTANCE.getClient());
    Futures.addCallback(model.checkStatus(), new FutureCallback<Integer>() {
      @Override public void onSuccess(Integer status) {
        boolean available = status == FeatureStatus.AVAILABLE;
        String reason = status == FeatureStatus.DOWNLOADABLE || status == FeatureStatus.DOWNLOADING
            ? "model-not-ready" : "unsupported";
        if (!generate) {
          reply.accept(available ? "{\"available\":true}"
              : "{\"available\":false,\"reason\":" + JSONObject.quote(reason) + "}", null);
        } else if (available) {
          try {
            GenerateContentRequest.Builder request = instructions.isEmpty()
                ? new GenerateContentRequest.Builder(prompt)
                : new GenerateContentRequest.Builder(new SystemInstruction(instructions), prompt);
            generate(request.build(), reply);
          } catch (RuntimeException failure) {
            fail(failure, reply);
          }
        } else {
          reply.accept(null, "E_LANGUAGE_MODEL: The on-device language model is " + reason + ".");
        }
      }

      @Override public void onFailure(Throwable failure) {
        if (generate) fail(failure, reply);
        else reply.accept("{\"available\":false,\"reason\":\"unavailable\"}", null);
      }
    }, MoreExecutors.directExecutor());
  }

  private void generate(GenerateContentRequest request, BiConsumer<String, String> reply) {
    Futures.addCallback(model.generateContent(request), new FutureCallback<GenerateContentResponse>() {
      @Override public void onSuccess(GenerateContentResponse response) {
        if (response.getCandidates().isEmpty()) {
          reply.accept(null, "E_LANGUAGE_MODEL: The model returned no text.");
          return;
        }
        reply.accept(JSONObject.quote(response.getCandidates().get(0).getText()), null);
      }

      @Override public void onFailure(Throwable failure) { fail(failure, reply); }
    }, MoreExecutors.directExecutor());
  }

  private static void fail(Throwable failure, BiConsumer<String, String> reply) {
    reply.accept(null, "E_LANGUAGE_MODEL: " + failure.getMessage());
  }
}
