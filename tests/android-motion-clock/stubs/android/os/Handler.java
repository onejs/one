package android.os;

import java.util.ArrayList;
import java.util.Comparator;
import java.util.List;

// the main thread's messages, run as its clock is moved on
public class Handler {
  private record Message(Handler handler, Runnable callback, long due) {}

  private static final List<Message> messages = new ArrayList<>();
  public static long now;

  public Handler(Looper looper) {}
  public static Handler createAsync(Looper looper) { return new Handler(looper); }
  public static void reset() { messages.clear(); }

  public final boolean post(Runnable callback) { return postDelayed(callback, 0); }
  public final boolean postDelayed(Runnable callback, long delayMillis) {
    return messages.add(new Message(this, callback, now + delayMillis));
  }
  public final void removeCallbacks(Runnable callback) {
    messages.removeIf(message -> message.handler == this && message.callback == callback);
  }
  public final void removeCallbacksAndMessages(Object token) { messages.removeIf(message -> message.handler == this); }

  public static void runUntil(long time) {
    now = time;
    List<Message> due = messages.stream().filter(message -> message.due <= time)
        .sorted(Comparator.comparingLong(Message::due)).toList();
    messages.removeAll(due);
    due.forEach(message -> message.callback.run());
  }
}
