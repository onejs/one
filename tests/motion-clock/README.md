# Motion clock check

Run `bun install` in `source/`, then `tests/motion-clock/run.sh` with a C++20 compiler (`c++`, or the one `CXX` names).

A browser times an animation from the first picture that shows it, whatever that picture took to lay out and mount. The check sets effects of 200 ms at 1000, draws them first at 1060 and then at 1200, on a display that takes a picture each 10 ms:

- a transition of any property, a transform, a filter or a shadow, and a keyframes animation, is one step further with each of its pictures, and from the second on it keeps the display's time;
- a page hears one `transitionrun`, `transitionstart` and `transitionend` for it, however its start moved;
- frames that come in time change nothing, and a display of no known pace counts from the commit;
- an animation that is resumed goes on from its first picture;
- a layer is given an animation once, with the start that no longer moves;
- `getAnimations()[].finished` waits on while the core says the effect has time left.

It cannot see a frame dropped. Film a drawer that mounts a form as it slides in for that.
