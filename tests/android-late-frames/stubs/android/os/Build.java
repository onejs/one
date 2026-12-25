package android.os;

public final class Build {
  private Build() {}

  public static final class VERSION {
    // not a constant, which javac would fold into the host
    public static final int SDK_INT = Integer.parseInt("34");

    private VERSION() {}
  }
}
