package dev.peach.core;

import android.content.pm.ApplicationInfo;
import androidx.core.app.CoreComponentFactory;

// android makes this before anything else of the app's, so the runtime's libraries and first
// classes load on another processor while the main thread sets the process up
public final class PeachApplicationFactory extends CoreComponentFactory {
  @Override public ClassLoader instantiateClassLoader(ClassLoader loader, ApplicationInfo info) {
    new Thread(() -> {
      try {
        for (String name : new String[] {"PeachHost", "PeachActivity", "PeachMount", "PeachText"})
          Class.forName("dev.peach.core." + name, true, loader);
        PeachHost.prefault();
      } catch (ClassNotFoundException error) {
        throw new AssertionError(error);
      }
    }, "OneStart").start();
    return super.instantiateClassLoader(loader, info);
  }
}
