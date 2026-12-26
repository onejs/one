package dev.peach.core;

import java.util.ArrayList;
import java.util.function.BooleanSupplier;
import java.util.function.Consumer;

// a native view reports amid its own work, so the page hears of it once the main thread is free. the frame
// that shows a view's move tells the page of it first
final class PeachContainerEvents implements PeachEditText.EventListener {
  interface Page { void deliver(long node, String name, String payload, boolean inFrame); }

  private static final class Event {
    final long node;
    final String name, payload;

    Event(long node, String name, String payload) {
      this.node = node;
      this.name = name;
      this.payload = payload;
    }
  }

  private final BooleanSupplier onMain;
  private final Consumer<Runnable> post;
  private final Page page;
  private final Runnable onceFree;
  private ArrayList<Event> waiting = new ArrayList<>();

  PeachContainerEvents(BooleanSupplier onMain, Consumer<Runnable> post, Page page, Runnable requestFrame) {
    this.onMain = onMain;
    this.post = post;
    this.page = page;
    onceFree = () -> { if (deliver(false)) requestFrame.run(); };
  }

  @Override public void send(long node, String name, String payload) {
    if (!onMain.getAsBoolean()) {
      post.accept(() -> send(node, name, payload));
      return;
    }
    if (waiting.isEmpty()) post.accept(onceFree);
    waiting.add(new Event(node, name, payload));
  }

  // whether any waited. what the page makes a view report meanwhile waits for the next time
  boolean deliver(boolean inFrame) {
    if (waiting.isEmpty()) return false;
    ArrayList<Event> events = waiting;
    waiting = new ArrayList<>();
    for (Event event : events) page.deliver(event.node, event.name, event.payload, inFrame);
    return true;
  }
}
