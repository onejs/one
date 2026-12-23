package android.os;

import java.util.ArrayDeque;
import java.util.Queue;

public class Handler {
  public static final Queue<Runnable> messages = new ArrayDeque<>();

  public Handler(Looper looper) {}
  public boolean post(Runnable message) { return messages.add(message); }

  public static void runMessages() {
    for (Runnable message; (message = messages.poll()) != null;) message.run();
  }
}
