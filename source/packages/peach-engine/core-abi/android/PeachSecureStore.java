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
import android.util.AtomicFile;
import android.util.Base64;
import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.security.KeyStore;
import java.security.MessageDigest;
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
  private boolean requesting;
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

  private static SecretKey newKey(String alias, int auth, boolean protectedItem) throws Exception {
    KeyGenerator generator = KeyGenerator.getInstance(KeyProperties.KEY_ALGORITHM_AES, "AndroidKeyStore");
    KeyGenParameterSpec.Builder options = new KeyGenParameterSpec.Builder(alias,
        KeyProperties.PURPOSE_ENCRYPT | KeyProperties.PURPOSE_DECRYPT)
        .setBlockModes(KeyProperties.BLOCK_MODE_GCM)
        .setEncryptionPaddings(KeyProperties.ENCRYPTION_PADDING_NONE)
        .setKeySize(256)
        .setRandomizedEncryptionRequired(true);
    if (auth != 0) {
      options.setUserAuthenticationRequired(true);
      options.setInvalidatedByBiometricEnrollment(auth == KeyProperties.AUTH_BIOMETRIC_STRONG);
      if (Build.VERSION.SDK_INT >= 30)
        options.setUserAuthenticationParameters(0, auth);
    }
    if (protectedItem) options.setUnlockedDeviceRequired(true);
    generator.init(options.build());
    return generator.generateKey();
  }

  private synchronized Cipher encryptor(JSONObject options, boolean authenticated) throws Exception {
    String alias = alias(options, authenticated);
    KeyStore store = keyStore();
    SecretKey key = existing(store, alias);
    int auth = authenticated ? KeyProperties.AUTH_BIOMETRIC_STRONG : 0;
    Cipher cipher = Cipher.getInstance("AES/GCM/NoPadding");
    try {
      cipher.init(Cipher.ENCRYPT_MODE, key == null ? newKey(alias, auth, false) : key);
    } catch (KeyPermanentlyInvalidatedException invalidated) {
      store.deleteEntry(alias);
      cipher.init(Cipher.ENCRYPT_MODE, newKey(alias, auth, false));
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
    return decryptor(bytes, key);
  }

  private static Cipher decryptor(byte[] bytes, SecretKey key) throws Exception {
    Cipher cipher = Cipher.getInstance("AES/GCM/NoPadding");
    cipher.init(Cipher.DECRYPT_MODE, key, new GCMParameterSpec(128, bytes, 0, IV_BYTES));
    return cipher;
  }

  private static String open(Cipher cipher, byte[] bytes) throws Exception {
    return new String(cipher.doFinal(bytes, IV_BYTES, bytes.length - IV_BYTES), StandardCharsets.UTF_8);
  }

  private static byte[] seal(Cipher cipher, String value) throws Exception {
    byte[] encrypted = cipher.doFinal(value.getBytes(StandardCharsets.UTF_8));
    byte[] iv = cipher.getIV();
    byte[] bytes = new byte[iv.length + encrypted.length];
    System.arraycopy(iv, 0, bytes, 0, iv.length);
    System.arraycopy(encrypted, 0, bytes, iv.length, encrypted.length);
    return bytes;
  }

  private synchronized void write(Cipher cipher, String key, String value, JSONObject options,
      boolean authenticated) throws Exception {
    String blob = Base64.encodeToString(seal(cipher, value), Base64.NO_WRAP);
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

  private static String protectedError(String method, String code, String detail) {
    return "E_PROTECTED_STORE_" + code + ": ProtectedStore." + method + ": " + detail;
  }

  void protectedCall(String method, JSONObject options, BiConsumer<String, String> reply) {
    queue.execute(() -> {
      try {
        protectedItem(method, options, reply);
      } catch (Exception failure) {
        reply.accept(null, protectedError(method, method.equals("getItem") ? "GET" : "WRITE",
            failure.getMessage()));
      }
    });
  }

  private void protectedItem(String method, JSONObject options, BiConsumer<String, String> reply)
      throws Exception {
    boolean create = method.equals("createItem");
    boolean update = method.equals("updateItem");
    boolean delete = method.equals("deleteItem");
    String policy = options.optString("policy");
    boolean credentials = policy.equals("userPresence");
    Object key = options.opt("key");
    Object title = create ? "Save protected item" : options.opt("reason");
    Object value = options.opt("value");
    if (!(key instanceof String) || ((String) key).trim().isEmpty() ||
        !(title instanceof String) || ((String) title).trim().isEmpty() ||
        (!credentials && !policy.equals("biometryCurrentSet")) ||
        ((create || update) && !(value instanceof String)) ||
        (!create && !update && !delete && !method.equals("getItem"))) {
      reply.accept(null, protectedError(method, "INPUT", "invalid key, policy, reason or value"));
      return;
    }
    if (requesting) {
      reply.accept(null, protectedError(method, "AUTH", "another authentication is in progress"));
      return;
    }
    byte[] id = MessageDigest.getInstance("SHA-256").digest(((String) key).getBytes(StandardCharsets.UTF_8));
    String prefix = "One.ProtectedStore." + Base64.encodeToString(id,
        Base64.URL_SAFE | Base64.NO_WRAP | Base64.NO_PADDING) + ".";
    String alias = prefix + policy;
    File directory = activity.getNoBackupFilesDir();
    File file = new File(directory, alias);
    File other = new File(directory, prefix + (credentials ? "biometryCurrentSet" : "userPresence"));
    if (create && (file.exists() || other.exists())) {
      reply.accept(null, protectedError(method, "EXISTS", "key already exists"));
      return;
    }
    if (other.exists()) {
      reply.accept(null, protectedError(method, "POLICY", "policy does not match the item"));
      return;
    }
    if (!create && !file.exists()) {
      if (update) reply.accept(null, protectedError(method, "NOT_FOUND", "key is missing"));
      else reply.accept("null", null);
      return;
    }

    KeyStore store = keyStore();
    AtomicFile data = new AtomicFile(file);
    byte[] bytes = create || update ? null : data.readFully();
    Cipher cipher;
    try {
      int auth = KeyProperties.AUTH_BIOMETRIC_STRONG;
      if (credentials) auth |= KeyProperties.AUTH_DEVICE_CREDENTIAL;
      SecretKey secret = create ? newKey(alias, auth, true) : existing(store, alias);
      if (secret == null) throw new KeyPermanentlyInvalidatedException();
      if (create || update) {
        cipher = Cipher.getInstance("AES/GCM/NoPadding");
        cipher.init(Cipher.ENCRYPT_MODE, secret);
      } else cipher = decryptor(bytes, secret);
    } catch (KeyPermanentlyInvalidatedException invalidated) {
      if (delete) {
        store.deleteEntry(alias);
        Files.delete(file.toPath());
        reply.accept("null", null);
      } else reply.accept(null, protectedError(method, "AUTH", "key has been invalidated"));
      return;
    } catch (java.security.GeneralSecurityException failure) {
      reply.accept(null, protectedError(method, "AUTH", failure.getMessage()));
      return;
    }

    prompt((String) title, credentials, cipher, (unlocked, cancelled, detail) -> {
      try {
        if (unlocked == null) {
          if (create) store.deleteEntry(alias);
          reply.accept(null, protectedError(method, cancelled ? "CANCELLED" : "AUTH", detail));
          return;
        }
        if (create || update) {
          byte[] sealed = seal(unlocked, (String) value);
          FileOutputStream output = data.startWrite();
          try {
            output.write(sealed);
            data.finishWrite(output);
          } catch (IOException failure) {
            data.failWrite(output);
            throw failure;
          }
        } else if (delete) {
          unlocked.doFinal(bytes, IV_BYTES, bytes.length - IV_BYTES);
          store.deleteEntry(alias);
          Files.delete(file.toPath());
        } else {
          reply.accept(JSONObject.quote(open(unlocked, bytes)), null);
          return;
        }
        reply.accept("null", null);
      } catch (Exception failure) {
        reply.accept(null, protectedError(method, method.equals("getItem") ? "GET" : "WRITE",
            failure.getMessage()));
      }
    });
  }

  private interface Unlock {
    String finish(Cipher cipher) throws Exception;
  }

  private void authenticate(String method, JSONObject options, Cipher cipher, Unlock unlock,
      BiConsumer<String, String> reply) {
    String title = options.optString("authenticationPrompt", "Authenticate to access this item");
    prompt(title, false, cipher, (unlocked, cancelled, detail) -> {
      if (unlocked == null) {
        reply.accept(null, error(method, "", detail));
        return;
      }
      try {
        reply.accept(unlock.finish(unlocked), null);
      } catch (Exception failure) {
        reply.accept(null, error(method, "", failure.getMessage()));
      }
    });
  }

  private interface PromptResult {
    void complete(Cipher cipher, boolean cancelled, String detail);
  }

  private void prompt(String title, boolean credentials, Cipher cipher, PromptResult result) {
    if (requesting) {
      result.complete(null, false, "another authentication is in progress");
      return;
    }
    requesting = true;
    activity.runOnUiThread(() -> {
      if (closed) return;
      CancellationSignal signal = new CancellationSignal();
      authentication = signal;
      class Callback extends BiometricPrompt.AuthenticationCallback {
        void finish(Cipher unlocked, boolean cancelled, String detail) {
          if (authentication != signal || closed) return;
          authentication = null;
          queue.execute(() -> {
            requesting = false;
            result.complete(unlocked, cancelled, detail);
          });
        }

        @Override public void onAuthenticationSucceeded(BiometricPrompt.AuthenticationResult response) {
          BiometricPrompt.CryptoObject crypto = response.getCryptoObject();
          finish(crypto == null ? null : crypto.getCipher(), false, "missing authenticated cipher");
        }

        @Override public void onAuthenticationError(int code, CharSequence message) {
          finish(null, code == BiometricPrompt.BIOMETRIC_ERROR_CANCELED ||
              code == BiometricPrompt.BIOMETRIC_ERROR_USER_CANCELED, message.toString());
        }
      }
      Callback callback = new Callback();
      if (activity.isFinishing() || activity.isDestroyed()) {
        callback.finish(null, false, "no foreground biometric prompt is available");
        return;
      }
      try {
        BiometricPrompt.Builder prompt = new BiometricPrompt.Builder(activity).setTitle(title);
        int methods = BiometricManager.Authenticators.BIOMETRIC_STRONG;
        if (credentials) methods |= BiometricManager.Authenticators.DEVICE_CREDENTIAL;
        else prompt.setNegativeButton(activity.getString(android.R.string.cancel), activity::runOnUiThread,
            (dialog, which) -> callback.finish(null, true, "cancelled"));
        if (Build.VERSION.SDK_INT >= 30) prompt.setAllowedAuthenticators(methods);
        prompt.build().authenticate(new BiometricPrompt.CryptoObject(cipher), signal,
            activity::runOnUiThread, callback);
      } catch (RuntimeException failure) {
        callback.finish(null, false, failure.getMessage());
      }
    });
  }

  void close() {
    closed = true;
    if (authentication != null) authentication.cancel();
    queue.shutdownNow();
  }
}
