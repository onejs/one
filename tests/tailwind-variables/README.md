# Tailwind variables check

Run `tests/tailwind-variables/run.sh` with Bun and a C++20 compiler (`c++`, or the one `CXX` names).

`tailwind.css` is what Tailwind 4.3.5 makes of the utilities that set or read its variables. It registers each variable with `@property`, and ends on a fallback that sets them on every element, for a browser without `@property`. The check styles an element with each utility and says:

- it looks the same, its children and its `::before` and `::after` too, by the variables' registered first values as with the fallback in force;
- an element with no utility sets no variable, and elements alike below two different rows share one computed style;
- `hyphens` is read where a rule sets `-webkit-hyphens` beside it.

It draws nothing. Open a page of a Tailwind app on a phone for that.
