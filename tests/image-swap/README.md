# Image swap check

Run `tests/image-swap/run.sh` with a C++20 compiler (`c++`, or the one `CXX` names).

An `<img>` whose `src` changes keeps its picture until the next one can take its place, as the [HTML standard](https://html.spec.whatwg.org/multipage/images.html#updating-the-image-data) has it. The check gives the core's own table of images a page of elements and a loader it answers by hand:

- the picture on screen stays, at its own size, until the next one has loaded, and is let go then; one that is at hand already is shown at once;
- of several asked for one after another, only the last is waited for, and going back to the one on screen loads nothing;
- a picture that cannot be loaded leaves none, and an element that goes lets go of both;
- a list's row that takes another item shows nothing of the last one, and neither does React Native's `Image`, which fades each picture in.

It cannot see a frame. Swap the `src` of an `<img>` every 250 ms on a phone and film it for that.
