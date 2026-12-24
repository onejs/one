# Scaled corners check

Run `tests/scaled-corners/run.sh` with a C++20 compiler.

It compiles Skia's `SkRRect` from the engine's copy and carries 100,000 boxes with equal corners through random moves, scales, mirrors and quarter turns. Every one has to come out with equal corners, bit for bit, where its corners belong: only such a box draws its shadow from the mask it shares with the boxes like it. Corners that differ have to keep their places.

It cannot verify that a shadow is drawn from the shared mask, or what that saves; record a page of scaling cards on a device for that.
