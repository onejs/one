package dev.peach.core;

import android.graphics.Path;

// a box's background, which has a padding box to clip to where the box has a border
final class PeachBackground {
  final Path contentClip;

  PeachBackground(Path contentClip) { this.contentClip = contentClip; }
}
