# Android pager moves check

Run `tests/android-pager-moves/run.sh` with a JDK installed.

`PagerMovesCheck.java` drives the actual `PeachContainerEvents` and `PeachScrollSteps` with a pager that a finger drags and that settles on a page as `ViewPager2` does, by a callback that moves the pages and then asks for the next one. It runs over JVM stubs and orders a frame's callbacks and draws as `Choreographer` and `ViewRootImpl` do, with what is posted to the main thread run once the frame is over.

- Each picture of a pager that is dragged, settles, is caught again or is put on a page by a script shows what its `onPageScroll` handler moved at the pages' own place, a step that rounds to no move included.
- The page hears of every event once and in the order it was sent, whether a frame or the free main thread brings it, one sent while others are delivered included.
- On 5,000 random runs, two pagers do the same, and no frame is asked for once they rest.

It also reads that `PeachPager` asks for its frames this way, and only while the app hears of its moves. It cannot verify the order in which a phone's `RecyclerView` moves and reports; film a pager with something its handler moves for that.
