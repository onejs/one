# Frame loop scroll check

Run `tests/frame-loop-scroll/run.sh` with a C++20 compiler installed (`CXX` names another than `c++`).

It builds the actual `PeachHostLoop` without JavaScript, over type stubs of JavaScriptCore, and asks it within a frame how long React may render there. A frame that shows no scroll leaves React its whole refresh. One that shows a scroll leaves it a moment, whether the scroll asked for the frame or the frame's own turn stepped it, as Android's flings are.

It cannot tell what React does with the time; measure a flung list that mounts its rows on a phone for that.
