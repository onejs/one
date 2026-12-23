package android.os;

import java.util.ArrayList;
import java.util.Comparator;
import java.util.List;
import java.util.Optional;

// the main thread's messages, run as its clock is moved on
public class Handler {
  private record Message(Runnable callback, long due) {}

  private static final List<Message> messages = new ArrayList<>();
  public static long now;

  public Handler(Looper looper) {}

  public final boolean postDelayed(Runnable callback, long delayMillis) {
    return messages.add(new Message(callback, now + delayMillis));
  }
  public final void removeCallbacks(Runnable callback) { messages.removeIf(message -> message.callback == callback); }

  public static void runUntil(long time) {
    for (Optional<Message> next = next(time); next.isPresent(); next = next(time)) {
      messages.remove(next.get());
      now = Math.max(now, next.get().due);
      next.get().callback.run();
    }
    now = time;
  }

  private static Optional<Message> next(long time) {
    return messages.stream().filter(message -> message.due <= time).min(Comparator.comparingLong(Message::due));
  }
}
