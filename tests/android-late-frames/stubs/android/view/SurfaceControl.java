package android.view;

import java.util.concurrent.Executor;

public final class SurfaceControl {
  private SurfaceControl() {}

  public interface TransactionCommittedListener { void onTransactionCommitted(); }

  public static final class Transaction {
    private Runnable committed = () -> {};

    public Transaction addTransactionCommittedListener(Executor executor, TransactionCommittedListener listener) {
      committed = () -> executor.execute(listener::onTransactionCommitted);
      return this;
    }

    /** The display takes the picture this went with. */
    public void commit() { committed.run(); }
  }
}
