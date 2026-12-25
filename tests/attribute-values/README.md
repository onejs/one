# Attribute values check

Run `tests/attribute-values/run.sh` with a C++20 compiler that has the address sanitizer (`c++`, or the one `CXX` names).

The style core keeps every attribute of an element, a field's whole text and a path's `d` among them. The check counts the bytes a style document holds:

- a field whose `value` changes 2,000 times holds its last text and none of the others, and so does a path whose `d` or `fill` changes;
- elements with one value share it, and it goes with the last of them;
- an element whose `id` or `class` changes 2,000 times holds its last names alone, and a rule goes on finding each element by the names it has;
- a sheet read for one `querySelector` or `animate` takes its names with it, and a sheet of the document leaves them;
- a style kept for the next element like it holds its own copy of the texts it was made from, so it stays readable once their element is gone.

It cannot measure an app's memory. Type into a long controlled field for that, with `adb shell dumpsys meminfo` before and after.
