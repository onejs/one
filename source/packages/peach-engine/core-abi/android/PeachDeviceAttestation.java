package dev.peach.core;

import android.content.Context;
import android.content.SharedPreferences;
import android.content.pm.PackageManager;
import android.security.keystore.KeyGenParameterSpec;
import android.security.keystore.KeyProperties;
import android.util.Base64;
import java.security.KeyPairGenerator;
import java.security.KeyStore;
import java.security.PrivateKey;
import java.security.Signature;
import java.security.cert.Certificate;
import java.security.cert.CertificateFactory;
import java.security.spec.ECGenParameterSpec;
import java.util.Arrays;
import java.util.UUID;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.function.BiConsumer;
import org.json.JSONException;
import org.json.JSONObject;

// One.DeviceAttestation's App Attest flow on Android Keystore key attestation:
// a key is minted when it is attested, with the client data hash as its
// attestation challenge, so the attestation is the key's certificate chain
// (a base64 PkiPath, root first) and an assertion is its ECDSA signature
// over a client data hash. as on iOS, a key attests once.
final class PeachDeviceAttestation {
  private static final String PREFIX = "one.attest.";
  private final Context context;
  private final SharedPreferences keys;
  private final ExecutorService work = Executors.newSingleThreadExecutor();
  private final PeachIntegrity integrity;

  PeachDeviceAttestation(Context context) {
    this.context = context;
    keys = context.getSharedPreferences("one.deviceAttestation", Context.MODE_PRIVATE);
    integrity = new PeachIntegrity(context);
  }

  private boolean supported() {
    return context.getPackageManager().hasSystemFeature(PackageManager.FEATURE_HARDWARE_KEYSTORE);
  }

  String sync(String method, String options) {
    try {
      if (!method.equals("getAvailability"))
        return new JSONObject().put("error", "E_NATIVE_SOURCE: Unknown DeviceAttestation method " + method).toString();
      return new JSONObject().put("value", new JSONObject().put("appAttest", supported()).put("deviceCheck", integrity.available()))
          .toString();
    } catch (JSONException impossible) {
      throw new IllegalStateException(impossible);
    }
  }

  void call(String method, JSONObject options, BiConsumer<String, String> reply) {
    if (method.equals("generateDeviceToken")) {
      integrity.token(reply);
      return;
    }
    work.execute(() -> {
      try {
        reply.accept(run(method, options), null);
      } catch (Failure failure) {
        reply.accept(null, failure.getMessage());
      } catch (Exception failure) {
        String code = method.equals("attestKey") ? "ATTEST" : method.equals("generateAssertion") ? "ASSERTION" : "GENERATE";
        reply.accept(null, "E_DEVICE_ATTESTATION_" + code + ": " + failure.getMessage());
      }
    });
  }

  private static final class Failure extends Exception {
    Failure(String code, String message) {
      super("E_DEVICE_ATTESTATION_" + code + ": " + message);
    }
  }

  private String run(String method, JSONObject options) throws Exception {
    switch (method) {
      case "generateKey": {
        if (!supported()) throw new Failure("UNAVAILABLE", "App Attest is unavailable on this device");
        String keyId = UUID.randomUUID().toString();
        keys.edit().putBoolean(keyId, false).commit();
        return JSONObject.quote(keyId);
      }
      case "attestKey": {
        String keyId = options.optString("keyId");
        byte[] hash = hash(keyId, options.optString("clientDataHash"));
        if (hash == null)
          throw new Failure("INPUT", "attestKey requires a key identifier and a base64 SHA-256 client data hash");
        if (!supported()) throw new Failure("UNAVAILABLE", "App Attest is unavailable on this device");
        if (!keys.contains(keyId) || keys.getBoolean(keyId, true))
          throw new Failure("ATTEST", "the key is unknown or already attested");
        KeyPairGenerator generator = KeyPairGenerator.getInstance(KeyProperties.KEY_ALGORITHM_EC, "AndroidKeyStore");
        generator.initialize(new KeyGenParameterSpec.Builder(PREFIX + keyId, KeyProperties.PURPOSE_SIGN)
            .setAlgorithmParameterSpec(new ECGenParameterSpec("secp256r1"))
            .setDigests(KeyProperties.DIGEST_SHA256)
            .setAttestationChallenge(hash)
            .build());
        generator.generateKeyPair();
        keys.edit().putBoolean(keyId, true).commit();
        Certificate[] chain = store().getCertificateChain(PREFIX + keyId);
        Certificate[] rootFirst = new Certificate[chain.length];
        for (int index = 0; index < chain.length; index++) rootFirst[index] = chain[chain.length - 1 - index];
        byte[] path = CertificateFactory.getInstance("X.509")
            .generateCertPath(Arrays.asList(rootFirst)).getEncoded("PkiPath");
        return JSONObject.quote(Base64.encodeToString(path, Base64.NO_WRAP));
      }
      case "generateAssertion": {
        String keyId = options.optString("keyId");
        byte[] hash = hash(keyId, options.optString("clientDataHash"));
        if (hash == null)
          throw new Failure("INPUT", "generateAssertion requires a key identifier and a base64 SHA-256 client data hash");
        if (!supported()) throw new Failure("UNAVAILABLE", "App Attest is unavailable on this device");
        KeyStore.Entry entry = store().getEntry(PREFIX + keyId, null);
        if (!(entry instanceof KeyStore.PrivateKeyEntry))
          throw new Failure("ASSERTION", "the key is unknown or not attested");
        PrivateKey key = ((KeyStore.PrivateKeyEntry) entry).getPrivateKey();
        Signature signature = Signature.getInstance("SHA256withECDSA");
        signature.initSign(key);
        signature.update(hash);
        return JSONObject.quote(Base64.encodeToString(signature.sign(), Base64.NO_WRAP));
      }
      default:
        throw new Failure("INPUT", "unknown method " + method);
    }
  }

  private static KeyStore store() throws Exception {
    KeyStore store = KeyStore.getInstance("AndroidKeyStore");
    store.load(null);
    return store;
  }

  // the same rule as iOS: a nonblank key id of at most 1024 characters and
  // canonical base64 of exactly 32 bytes
  private static byte[] hash(String keyId, String base64) {
    if (keyId.trim().isEmpty() || keyId.codePointCount(0, keyId.length()) > 1024) return null;
    byte[] hash;
    try {
      hash = Base64.decode(base64, Base64.NO_WRAP);
    } catch (IllegalArgumentException invalid) {
      return null;
    }
    return hash.length == 32 && Base64.encodeToString(hash, Base64.NO_WRAP).equals(base64) ? hash : null;
  }
}
