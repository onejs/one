package dev.peach.core;

import android.app.Activity;
import android.os.Build;
import android.os.CancellationSignal;
import androidx.credentials.CreateCredentialResponse;
import androidx.credentials.CreatePublicKeyCredentialRequest;
import androidx.credentials.CreatePublicKeyCredentialResponse;
import androidx.credentials.CredentialManager;
import androidx.credentials.CredentialManagerCallback;
import androidx.credentials.GetCredentialRequest;
import androidx.credentials.GetCredentialResponse;
import androidx.credentials.GetPublicKeyCredentialOption;
import androidx.credentials.PublicKeyCredential;
import androidx.credentials.exceptions.CreateCredentialCancellationException;
import androidx.credentials.exceptions.CreateCredentialException;
import androidx.credentials.exceptions.GetCredentialCancellationException;
import androidx.credentials.exceptions.GetCredentialException;
import androidx.credentials.exceptions.NoCredentialException;

final class PeachPasskeys {
  interface Result {
    void accept(String credential, String failure);
  }

  private final Activity activity;
  private CancellationSignal request;

  PeachPasskeys(Activity activity) {
    this.activity = activity;
  }

  boolean available() {
    return Build.VERSION.SDK_INT >= 34 && !activity.isFinishing() && !activity.isDestroyed() &&
        activity.getSystemService(android.credentials.CredentialManager.class) != null;
  }

  boolean perform(boolean register, String json, Result result) {
    if (!available() || request != null) return false;
    CancellationSignal current = new CancellationSignal();
    CredentialManager credentials = CredentialManager.create(activity);
    request = current;
    try {
      if (register) {
        credentials.createCredentialAsync(activity, new CreatePublicKeyCredentialRequest(json),
            current, activity.getMainExecutor(),
            new CredentialManagerCallback<CreateCredentialResponse, CreateCredentialException>() {
              @Override public void onResult(CreateCredentialResponse response) {
                if (response instanceof CreatePublicKeyCredentialResponse) {
                  finish(current, result,
                      ((CreatePublicKeyCredentialResponse) response).getRegistrationResponseJson(), null);
                } else finish(current, result, null, "Credential Manager returned an unexpected registration");
              }

              @Override public void onError(CreateCredentialException failure) {
                finish(current, result, null, failure instanceof CreateCredentialCancellationException
                    ? null : errorMessage(failure));
              }
            });
      } else {
        GetCredentialRequest options = new GetCredentialRequest.Builder()
            .addCredentialOption(new GetPublicKeyCredentialOption(json)).build();
        credentials.getCredentialAsync(activity, options, current, activity.getMainExecutor(),
            new CredentialManagerCallback<GetCredentialResponse, GetCredentialException>() {
              @Override public void onResult(GetCredentialResponse response) {
                if (response.getCredential() instanceof PublicKeyCredential) {
                  finish(current, result,
                      ((PublicKeyCredential) response.getCredential()).getAuthenticationResponseJson(), null);
                } else finish(current, result, null, "Credential Manager returned an unexpected assertion");
              }

              @Override public void onError(GetCredentialException failure) {
                finish(current, result, null, failure instanceof GetCredentialCancellationException ||
                    failure instanceof NoCredentialException ? null : errorMessage(failure));
              }
            });
      }
    } catch (IllegalArgumentException failure) {
      activity.getMainExecutor().execute(() -> finish(current, result, null, errorMessage(failure)));
    }
    return true;
  }

  void close() {
    CancellationSignal pending = request;
    request = null;
    if (pending != null) pending.cancel();
  }

  private void finish(CancellationSignal current, Result result, String json, String error) {
    if (request != current) return;
    request = null;
    result.accept(json, error);
  }

  private static String errorMessage(Exception failure) {
    String message = failure.getMessage();
    return message == null ? failure.getClass().getSimpleName() : message;
  }
}
