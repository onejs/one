package dev.peach.core;

import java.util.ArrayList;
import java.util.function.BooleanSupplier;
import java.util.function.Consumer;

// android tells of a move amid its own work, so the page hears of it once the main thread is free. the frame
// that shows the move tells the page of it first
final class PeachReports {
  interface Report { void deliver(boolean inFrame); }

  private final BooleanSupplier onMain;
  private final Consumer<Runnable> post;
  private final Runnable requestFrame;
  private final Runnable onceFree = this::flush;
  private ArrayList<Report> waiting = new ArrayList<>();

  PeachReports(BooleanSupplier onMain, Consumer<Runnable> post, Runnable requestFrame) {
    this.onMain = onMain;
    this.post = post;
    this.requestFrame = requestFrame;
  }

  void add(Report report) {
    if (!onMain.getAsBoolean()) {
      post.accept(() -> add(report));
      return;
    }
    if (waiting.isEmpty()) post.accept(onceFree);
    waiting.add(report);
  }

  // the page hears of what waits, and has a frame for it
  void flush() { if (deliver(false)) requestFrame.run(); }

  // whether any waited. what the page makes a view report meanwhile waits for the next time
  boolean deliver(boolean inFrame) {
    if (waiting.isEmpty()) return false;
    ArrayList<Report> reports = waiting;
    waiting = new ArrayList<>();
    for (Report report : reports) report.deliver(inFrame);
    return true;
  }
}
