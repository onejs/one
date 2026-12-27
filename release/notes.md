## What's changed

### Features

- Share VirtualViewTracker across desktop hosts and wire Windows commandRole
- Add Windows commandRole, native Switch/ProgressRing, and consolidate desktop WebView/Blur
- Unify desktop text field CSS styling and close Windows editor parity gaps

### Fixes

- Report what IntersectionObserver measured on each scroll #1700
- Clip and blend mounted backgrounds in CSS paint order #1699 by @YevheniiKotyrlo
- Stage the Android linker for Linux x86_64 builds
- Finish caching native archives before releasing the install lock
- Refresh controls when cascading styles change #1698 by @YevheniiKotyrlo
- Resolve percentage limits and edges against the current container #1697 by @YevheniiKotyrlo
- Cull distant rows with positioned labels #1695 by @YevheniiKotyrlo
- Keep vertex attributes when placing and merging geometry
- Draw SVG child motion and dash transitions from live values #1681 #1684
- Veil active shader children while their first frame compiles #1683
- Draw unstyled Android toggle groups with the system button #1693
- Collect native alert actions through component wrappers #1689
- Honor custom iOS controls and the native progress indicator size #1672 #1688 #1692
- Draw keyboard followers in the same frame as the inset step #1670 by @YevheniiKotyrlo
- Keep passive text accessibility frames relative to their drawing view #1682
- Align DOM controls and placeholders with their computed text #1676
- Preserve CSS transforms through AppKit layout #1673
- Pass slider labels to unnamed thumbs #1694
- Keep server request state out of packed browser imports #1687
- Expose visible overflow to accessibility and touch exploration #1668
- Refresh cached accessibility nodes after semantic changes #1667
- Show and acknowledge HTML select values in the native picker #1675
- Keep React internal imports on its own runtime
- Type static generic getters before encoding their results
- Apply motion on cloned elements and keep child bindings live #1680
- Load gesture assets and report each test file independently #1678 #1679
- Flush One roots with React DOM across layout effects and transitions #1669 by @YevheniiKotyrlo
- Apply field typography and join rounded borders at their corners #1671 #1674 #1685
- Finish nested navigation swipes in a single pop
- Release static template registrations with each surface
- Include the shared desktop font resolver in copied cores
- Share CSS font resolution across desktop text and native editors
- Use the SDK delay hook type and include motion dependencies directly
- Isolate packaged Windows apps from launch directory settings
- Remeasure Windows progress rings and share desktop size constraints
- Retry held files and preserve Windows compiler diagnostics
- Expose desktop control labels and accessibility relationships
- Restore surface cleanup without bundling React listener setup
- Keep previous iOS UI.Code rows during updates, share SkFontMgr across platforms, guard Linux gtk-font-name
- Keep VirtualList string ids monotonic and shift dense native tables by minKey
- Unwrap nested derived materials, cascade unhide in one tick, and fire onAdd on load

### Performance

- Skip formatting discarded Swift binding warnings
- Detach offscreen form controls while preserving focus and edits #1686 by @YevheniiKotyrlo
- Defer mobile SVG image rasters and bound Android URL hashing #1677 by @YevheniiKotyrlo

### Contributors

- @YevheniiKotyrlo

**Full changelog**: https://github.com/onejs/one/compare/v3.26.4...v3.26.5
