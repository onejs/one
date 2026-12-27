package dev.peach.core;

import java.util.ArrayList;
import java.util.function.BooleanSupplier;
import java.util.function.Consumer;

// one queue keeps container and keyboard reports in order when a frame precedes root.post.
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

  void flush() { if (deliver(false)) requestFrame.run(); }

  // reports from a listener belong to the next batch.
  boolean deliver(boolean inFrame) {
    if (waiting.isEmpty()) return false;
    ArrayList<Report> reports = waiting;
    waiting = new ArrayList<>();
    for (Report report : reports) report.deliver(inFrame);
    return true;
  }
}
