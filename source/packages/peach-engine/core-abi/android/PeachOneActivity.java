package dev.peach.core;

import android.content.Context;
import android.content.Intent;
import android.net.Uri;
import android.os.Bundle;
import androidx.core.content.FileProvider;
import dev.onejs.keyboard.OneKeyboardHost;
import java.io.File;
import java.util.function.BiConsumer;

public final class PeachOneActivity extends PeachReactActivity {
  private OneKeyboardHost keyboard;
  private PeachOneViewHost oneViews;

  @Override protected void loadNativePackages() {
    System.loadLibrary("OneAndroidServices");
  }

  @Override protected void onCreate(Bundle state) {
    super.onCreate(state);
    keyboard = new OneKeyboardHost(findViewById(android.R.id.content));
  }

  @Override protected void onKeyboardTransition(int phase, float height, long duration, int target) {
    keyboard.transition(phase, height, duration, target);
  }

  private PeachOneViewHost oneViews() {
    if (oneViews == null) oneViews = new PeachOneViewHost(this);
    return oneViews;
  }

  @Override protected PeachMount.KotlinSourceView createKotlinSourceView(Context context, Runnable takeTouch,
      BiConsumer<String, String> events) {
    return oneViews().createKotlinSource(context, takeTouch, events);
  }

  @Override protected PeachMount.ReservedRegionsView createReservedRegionsView(Context context,
      BiConsumer<String, String> events) {
    return oneViews().createReservedRegions(context, events);
  }

  @Override protected String openFile(String uri, String mimeType) {
    Uri source = Uri.parse(uri);
    String host = source.getHost();
    String path = source.getPath();
    if (!"file".equals(source.getScheme()) || path == null || !path.startsWith("/")
        || (host != null && !host.isEmpty() && !"localhost".equals(host))
        || source.getEncodedQuery() != null || source.getFragment() != null)
      return "Expected an absolute file URL.";
    File file = new File(path);
    if (!file.isFile()) return "The file does not exist.";
    Uri content;
    try {
      content = FileProvider.getUriForFile(this, getPackageName() + ".one-native.fileprovider", file);
    } catch (IllegalArgumentException exception) {
      return "Android can only open files from the app cache.";
    }
    String type = mimeType == null ? getContentResolver().getType(content) : mimeType;
    Intent intent = new Intent(Intent.ACTION_VIEW).setDataAndType(content, type)
        .addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION);
    return openIntent(intent) ? null : "No Android app can open this file.";
  }

  @Override protected void onDestroy() {
    keyboard.close();
    super.onDestroy();
  }
}
