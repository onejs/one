# Android scroll steps check

Run `tests/android-scroll-steps/run.sh` with a JDK installed.

`ScrollStepsCheck.java` drives the actual `PeachScrollSteps` with a scroll view that coasts as `ScrollView` and `OverScroller` do, over small JVM stubs that order a frame's callbacks, invalidations and draws as `Choreographer` and `ViewRootImpl` do, and take a frame asked for within One's turn for that one, as `PeachHostLoop` does. Whichever of One's frame and the view's own comes first:

- a fling, one that begins at the frame's own time, one that lasts a single frame, and one held at the list's edge before it springs back all come to rest, at the frame they would without One;
- a glide to a page, which React Native's animator takes the view through and asks for its next frame after each move, does the same;
- each picture shows the scroll where One's frame placed what follows it;
- the scroller is asked for its place once a frame;
- a list held past its edge, which Android draws again at every refresh, asks for no frame of One's;
- on 5,000 random runs, two views that are flung or turned to a page again as they move do the same, one that leaves the window takes no more steps, and no frame is asked for once they rest.

It also reads that the scroll views of `PeachMount` and those of the React Native host both take their steps this way, and none again in the draw. It cannot verify what a vendor's own scroll view asks for; film a flung list with a sticky header on a phone for that.
