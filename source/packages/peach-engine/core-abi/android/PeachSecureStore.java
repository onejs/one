package dev.peach.core;

import android.content.Context;
import android.content.SharedPreferences;
import android.hardware.biometrics.BiometricManager;
import android.hardware.biometrics.BiometricPrompt;
import android.os.Build;
import android.os.CancellationSignal;
import android.security.keystore.KeyGenParameterSpec;
import android.security.keystore.KeyPermanentlyInvalidatedException;
import android.security.keystore.KeyProperties;
import android.util.Base64;
import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.security.KeyStore;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.function.BiConsumer;
import javax.crypto.Cipher;
import javax.crypto.KeyGenerator;
import javax.crypto.SecretKey;
import javax.crypto.spec.GCMParameterSpec;
import org.json.JSONException;
import org.json.JSONObject;

final class PeachSecureStore {
  private static final String NAME = "One.SecureStore";
  private static final int IV_BYTES = 12;
  private final PeachActivity activity;
  private final ExecutorService queue = Executors.newSingleThreadExecutor();
  private CancellationSignal authentication;
  private boolean closed;

  PeachSecureStore(PeachActivity activity) {
    this.activity = activity;
  }

  private static String alias(JSONObject options, boolean authenticated) {
    String service = options.optString("keychainService", "");
    String base = service.isEmpty() ? NAME : NAME + ":" + service;
    return authenticated ? base + ":auth" : base;
  }

  private SharedPreferences preferences(JSONObject options, boolean authenticated) {
    String key = alias(options, authenticated);
    String file = key.equals(NAME) ? NAME : NAME + "_" + Base64.encodeToString(
        key.getBytes(StandardCharsets.UTF_8), Base64.URL_SAFE | Base64.NO_WRAP | Base64.NO_PADDING);
    return activity.getSharedPreferences(file, Context.MODE_PRIVATE);
  }

  private static KeyStore keyStore() throws Exception {
    KeyStore store = KeyStore.getInstance("AndroidKeyStore");
    store.load(null);
    return store;
  }

  private static SecretKey existing(KeyStore store, String alias) throws Exception {
    KeyStore.Entry entry = store.getEntry(alias, null);
    return entry instanceof KeyStore.SecretKeyEntry ? ((KeyStore.SecretKeyEntry) entry).getSecretKey() : null;
  }

  private static SecretKey newKey(String alias, boolean authenticated) throws Exception {
    KeyGenerator generator = KeyGenerator.getInstance(KeyProperties.KEY_ALGORITHM_AES, "AndroidKeyStore");
    KeyGenParameterSpec.Builder options = new KeyGenParameterSpec.Builder(alias,
        KeyProperties.PURPOSE_ENCRYPT | KeyProperties.PURPOSE_DECRYPT)
        .setBlockModes(KeyProperties.BLOCK_MODE_GCM)
        .setEncryptionPaddings(KeyProperties.ENCRYPTION_PADDING_NONE)
        .setKeySize(256)
        .setRandomizedEncryptionRequired(true);
    if (authenticated) {
      options.setUserAuthenticationRequired(true);
      options.setInvalidatedByBiometricEnrollment(true);
      if (Build.VERSION.SDK_INT >= 30)
        options.setUserAuthenticationParameters(0, KeyProperties.AUTH_BIOMETRIC_STRONG);
    }
    generator.init(options.build());
    return generator.generateKey();
  }

  private synchronized Cipher encryptor(JSONObject options, boolean authenticated) throws Exception {
    String alias = alias(options, authenticated);
    KeyStore store = keyStore();
    SecretKey key = existing(store, alias);
    Cipher cipher = Cipher.getInstance("AES/GCM/NoPadding");
    try {
      cipher.init(Cipher.ENCRYPT_MODE, key == null ? newKey(alias, authenticated) : key);
    } catch (KeyPermanentlyInvalidatedException invalidated) {
      store.deleteEntry(alias);
      cipher.init(Cipher.ENCRYPT_MODE, newKey(alias, authenticated));
    }
    return cipher;
  }

  private static byte[] readBlob(String blob) {
    byte[] bytes = Base64.decode(blob, Base64.NO_WRAP);
    if (bytes.length < IV_BYTES + 16) throw new IllegalArgumentException("invalid secure store value");
    return bytes;
  }

  private Cipher decryptor(byte[] bytes, JSONObject options, boolean authenticated) throws Exception {
    SecretKey key = existing(keyStore(), alias(options, authenticated));
    if (key == null) {
      if (authenticated) return null;
      throw new IllegalStateException("keystore key is missing");
    }
    Cipher cipher = Cipher.getInstance("AES/GCM/NoPadding");
    cipher.init(Cipher.DECRYPT_MODE, key, new GCMParameterSpec(128, bytes, 0, IV_BYTES));
    return cipher;
  }

  private static String open(Cipher cipher, byte[] bytes) throws Exception {
    return new String(cipher.doFinal(bytes, IV_BYTES, bytes.length - IV_BYTES), StandardCharsets.UTF_8);
  }

  private synchronized void write(Cipher cipher, String key, String value, JSONObject options,
      boolean authenticated) throws Exception {
    byte[] encrypted = cipher.doFinal(value.getBytes(StandardCharsets.UTF_8));
    byte[] iv = cipher.getIV();
    byte[] bytes = new byte[iv.length + encrypted.length];
    System.arraycopy(iv, 0, bytes, 0, iv.length);
    System.arraycopy(encrypted, 0, bytes, iv.length, encrypted.length);
    String blob = Base64.encodeToString(bytes, Base64.NO_WRAP);
    if (!preferences(options, authenticated).edit().putString(key, blob).commit() ||
        !preferences(options, !authenticated).edit().remove(key).commit())
      throw new IOException("could not commit the encrypted value");
  }

  private synchronized void remove(String key, JSONObject options) throws IOException {
    boolean plain = preferences(options, false).edit().remove(key).commit();
    boolean authenticated = preferences(options, true).edit().remove(key).commit();
    if (!plain || !authenticated) throw new IOException("could not delete the encrypted value");
  }

  private static String code(String method) {
    switch (method) {
      case "getItem": return "E_SECURE_STORE_GET";
      case "setItem": return "E_SECURE_STORE_SET";
      case "deleteItem": return "E_SECURE_STORE_DELETE";
      default: return "E_NATIVE_SOURCE";
    }
  }

  private static String error(String method, String suffix, String detail) {
    return code(method) + ": SecureStore." + method + suffix + ": " + detail;
  }

  synchronized String sync(String method, String rawOptions) {
    JSONObject result = new JSONObject();
    try {
      JSONObject options = new JSONObject(rawOptions);
      String key = options.getString("key");
      switch (method) {
        case "getItem": {
          String blob = preferences(options, false).getString(key, null);
          String value = blob == null ? null : openPlain(blob, options);
          if (blob == null && preferences(options, true).contains(key))
            throw new IllegalStateException("this item requires authentication; use SecureStore.getItem");
          result.put("value", value == null ? JSONObject.NULL : value);
          break;
        }
        case "setItem":
          if (options.optBoolean("requireAuthentication"))
            throw new IllegalStateException("requireAuthentication needs a prompt; use SecureStore.setItem");
          write(encryptor(options, false), key, options.getString("value"), options, false);
          break;
        case "deleteItem":
          remove(key, options);
          break;
        default:
          throw new IllegalArgumentException("unknown secure store method");
      }
    } catch (Exception failure) {
      try {
        result.put("error", error(method, "Sync", failure.getMessage()));
      } catch (JSONException invalid) {
        throw new IllegalStateException(invalid);
      }
    }
    return result.toString();
  }

  private String openPlain(String blob, JSONObject options) throws Exception {
    byte[] bytes = readBlob(blob);
    return open(decryptor(bytes, options, false), bytes);
  }

  void call(String method, JSONObject options, BiConsumer<String, String> reply) {
    queue.execute(() -> {
      try {
        String key = options.getString("key");
        switch (method) {
          case "getItem": {
            String plain;
            String secured;
            synchronized (this) {
              plain = preferences(options, false).getString(key, null);
              secured = plain == null ? preferences(options, true).getString(key, null) : null;
            }
            if (plain != null) {
              reply.accept(JSONObject.quote(openPlain(plain, options)), null);
            } else if (secured != null) {
              byte[] bytes = readBlob(secured);
              Cipher cipher;
              try {
                cipher = decryptor(bytes, options, true);
              } catch (KeyPermanentlyInvalidatedException invalidated) {
                cipher = null;
              }
              if (cipher == null) reply.accept("null", null);
              else authenticate(method, options, cipher, unlocked -> JSONObject.quote(open(unlocked, bytes)), reply);
            } else {
              reply.accept("null", null);
            }
            break;
          }
          case "setItem": {
            String value = options.getString("value");
            if (options.optBoolean("requireAuthentication")) {
              authenticate(method, options, encryptor(options, true), unlocked -> {
                write(unlocked, key, value, options, true);
                return "null";
              }, reply);
            } else {
              synchronized (this) {
                write(encryptor(options, false), key, value, options, false);
              }
              reply.accept("null", null);
            }
            break;
          }
          case "deleteItem":
            remove(key, options);
            reply.accept("null", null);
            break;
          default:
            reply.accept(null, error(method, "", "unknown secure store method"));
        }
      } catch (Exception failure) {
        reply.accept(null, error(method, "", failure.getMessage()));
      }
    });
  }

  private interface Unlock {
    String finish(Cipher cipher) throws Exception;
  }

  private void authenticate(String method, JSONObject options, Cipher cipher, Unlock unlock,
      BiConsumer<String, String> reply) {
    activity.runOnUiThread(() -> {
      if (closed || activity.isFinishing() || Build.VERSION.SDK_INT < 28) {
        reply.accept(null, error(method, "", "no foreground biometric prompt is available"));
        return;
      }
      if (authentication != null) {
        reply.accept(null, error(method, "", "another authentication is in progress"));
        return;
      }
      CancellationSignal signal = new CancellationSignal();
      authentication = signal;
      try {
        BiometricPrompt.Builder prompt = new BiometricPrompt.Builder(activity)
            .setTitle(options.optString("authenticationPrompt", "Authenticate to access this item"))
            .setNegativeButton("Cancel", activity::runOnUiThread, (dialog, which) -> signal.cancel());
        if (Build.VERSION.SDK_INT >= 30)
          prompt.setAllowedAuthenticators(BiometricManager.Authenticators.BIOMETRIC_STRONG);
        prompt.build().authenticate(new BiometricPrompt.CryptoObject(cipher), signal, activity::runOnUiThread,
            new BiometricPrompt.AuthenticationCallback() {
              @Override public void onAuthenticationSucceeded(BiometricPrompt.AuthenticationResult result) {
                authentication = null;
                if (closed) return;
                queue.execute(() -> {
                  try {
                    reply.accept(unlock.finish(result.getCryptoObject().getCipher()), null);
                  } catch (Exception failure) {
                    reply.accept(null, error(method, "", failure.getMessage()));
                  }
                });
              }

              @Override public void onAuthenticationError(int code, CharSequence message) {
                authentication = null;
                reply.accept(null, error(method, "", message.toString()));
              }
            });
      } catch (RuntimeException failure) {
        authentication = null;
        reply.accept(null, error(method, "", failure.getMessage()));
      }
    });
  }

  void close() {
    closed = true;
    if (authentication != null) authentication.cancel();
    queue.shutdownNow();
  }
}
