package android.media;
public class AudioAttributes {
  public static class Builder {
    public Builder setUsage(int usage) { return this; }
    public Builder setContentType(int contentType) { return this; }
    public AudioAttributes build() { return new AudioAttributes(); }
  }
}
