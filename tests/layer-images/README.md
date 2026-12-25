# Layer images check

Run `tests/layer-images/run.sh` on a Mac with Xcode.

It runs `PeachLayerImages.h` through Mac Catalyst and has it paint the side of a border into a layer, box after box. Two boxes alike have to show one picture, and a box that differs in its size, its corners, its widths, its color or its scale a picture of its own. A picture drawn again has to hold the same pixels, and the pictures kept have to stay within their limit, the one shown longest ago leaving first.

It cannot verify what a picture costs or that the host asks for one; record a list of bordered rows on a device for that.
