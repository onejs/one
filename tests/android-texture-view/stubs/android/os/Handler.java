package android.os;

import java.util.ArrayDeque;
import java.util.Queue;

public class Handler {
  public static final Queue<Runnable> messages = new ArrayDeque<>();
  public static void runMessages() {
    for (Runnable message; (message = messages.poll()) != null;) message.run();
  }
}
