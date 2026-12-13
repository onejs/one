package dev.peach.core;

import android.content.Context;
import android.content.pm.PackageManager;
import com.google.android.play.core.integrity.IntegrityManagerFactory;
import com.google.android.play.core.integrity.StandardIntegrityException;
import com.google.android.play.core.integrity.StandardIntegrityManager.PrepareIntegrityTokenRequest;
import com.google.android.play.core.integrity.StandardIntegrityManager.StandardIntegrityTokenProvider;
import com.google.android.play.core.integrity.StandardIntegrityManager.StandardIntegrityTokenRequest;
import com.google.android.play.core.integrity.model.StandardIntegrityErrorCode;
import java.util.function.BiConsumer;
import org.json.JSONObject;

// One.DeviceAttestation's DeviceCheck tokens from the Play Integrity standard api,
// for an app with native.app.android.cloudProjectNumber. a provider serves many
// requests, so it is prepared once and again only when play invalidates it
final class PeachIntegrity {
  private final Context context;
  private volatile StandardIntegrityTokenProvider provider;

  PeachIntegrity(Context context) {
    this.context = context;
  }

  boolean available() {
    return true;
  }

  void token(BiConsumer<String, String> reply) {
    StandardIntegrityTokenProvider current = provider;
    if (current == null) prepare(reply);
    else request(current, reply, true);
  }

  private void prepare(BiConsumer<String, String> reply) {
    long project;
    try {
      int resource = context.getPackageManager()
          .getApplicationInfo(context.getPackageName(), PackageManager.GET_META_DATA)
          .metaData.getInt("one.integrity.cloudProjectNumber");
      project = Long.parseLong(context.getString(resource));
    } catch (PackageManager.NameNotFoundException impossible) {
      throw new IllegalStateException(impossible);
    }
    IntegrityManagerFactory.createStandard(context)
        .prepareIntegrityToken(PrepareIntegrityTokenRequest.builder().setCloudProjectNumber(project).build())
        .addOnSuccessListener(prepared -> {
          provider = prepared;
          request(prepared, reply, false);
        })
        .addOnFailureListener(failure -> reply.accept(null, message(failure)));
  }

  private void request(StandardIntegrityTokenProvider current, BiConsumer<String, String> reply, boolean renew) {
    current.request(StandardIntegrityTokenRequest.builder().build())
        .addOnSuccessListener(token -> reply.accept(JSONObject.quote(token.token()), null))
        .addOnFailureListener(failure -> {
          if (renew && failure instanceof StandardIntegrityException
              && ((StandardIntegrityException) failure).getErrorCode()
                  == StandardIntegrityErrorCode.INTEGRITY_TOKEN_PROVIDER_INVALID) {
            provider = null;
            prepare(reply);
          } else {
            reply.accept(null, message(failure));
          }
        });
  }

  private static String message(Exception failure) {
    return "E_DEVICE_ATTESTATION_GENERATE: " + failure.getMessage();
  }
}
