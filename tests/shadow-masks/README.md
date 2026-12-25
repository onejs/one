# Shadow masks check

Run `tests/shadow-masks/run.sh` on a Mac with Xcode.

It has `PeachBoxShadow` mask the shadow of boxes with round, square, unequal and elliptical corners, outside and inset, and draws each mask. A plain layer, with no picture and no path, has to cover all the shadow draws on and leave the box bare, or cover the padding box of an inset shadow, but for the pixels its contour crosses. Corners a layer cannot draw have to keep a path. A shadow that changes from any of these to any other has to end on the same mask.

It cannot verify what the masks cost or how the render server draws them; record a list of shadowed rows on a device for that.
