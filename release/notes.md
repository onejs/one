## What's changed

### Features

- Color the selected tab's pill on Android, and give tab labels their tint #1786
- Light pages until CSS asks for dark, on iPhone and Android #1735 #1750
- Styles on a slider's track, range and thumb work on iPhone
- Let an app keep chosen links instead of opening a route #1768
- Prefetch a page's code without its data, and keep masks on early taps #1767
- Font smoothing on Mac, and wrapped highlights that follow each line by Tanishq Kancharla
- Generate Windows clipboard and file picker bindings from WinRT metadata
- Let Linux apps answer D-Bus calls from JavaScript
- Open a live Windows app with one dev
- Run app tests against native Windows executables

### Fixes

- Keep menus open after a mouse press in Safari
- Keep a table's rows, index and backfill through guarded migrations
- Keep JavaScript values alive while native code gathers them for a call
- Keep percent corners and gradient borders from ending iPhone and iPad apps
- Check each migration drop after earlier writes and preserve main indexes
- Identify Swift workspace imports by their real directory
- Keep child rows when migrate.ts or a bigint driver drops a table
- Keep clearcoat highlights finite through bloom
- Refuse cascading table drops inside an active migration transaction
- Preserve child rows and sync indexes through qualified table rebuilds
- See generated columns in migration guards and rebuilt sync indexes
- Resolve imported Swift modules consistently in prebuilt dev sessions
- Deliver every typed key in Mac app tests
- Draw data URL pictures that contain spaces on macOS and iOS 26 #1785
- Let apps read and watch the network in headless iOS tests #1788
- Compile the shared font resolver into iPhone apps
- Load imported files in one dev on Android #1782
- Load routes.ts helpers in the compiled CLI and keep routes.d.ts the same for every target #1781
- Archive symbols for service frameworks, widgets and share extensions #1779
- Follow a slider drag to where the finger lifts
- Bring Android fields, blur, masks, storage and rotation up to iOS, and keep motion smooth on both #1774
- Keep list markers with their elements across layout detaches
- Restore resolution when the last reduction stops helping
- Give pixels back when a smaller image draws no sooner
- Style desktop fields as their text, and stop undo from crashing a cleared Mac field #1747 #1780 by Tanishq Kancharla
- Suppress VirtualList scroll anchoring at top edge for non-followEnd lists
- Build every typed Apple SDK import from an installed CLI
- Draw a new screen's content in its first frame
- Reject invalid mesh radii before publishing assets
- Share ocean setup across initial and native asset requests
- Keep backdrop blur working inside a navigation stack
- Scroll right-to-left rows across their negative range
- Align grid text to flex baselines and truncate bidi lines at the visual end
- Keep rows when a selection ends during a scheme change
- Restore the app color scheme after a forced appearance
- Keep field focus, keyboard insets and scroll positions in sync
- Check browser components and their imports with DOM types
- Size the starter to the phone and preserve browser selection colors
- Stage development workers beside the simulator entry point
- Keep watching imported folders across a checkout by @YevheniiKotyrlo
- Recognize platform checks in aliases, switches and compound conditions
- Dispatch pointer capture events in both phases by @YevheniiKotyrlo
- Check service calls and controls against the target platform
- Apply document styles at the root and preserve update order by @YevheniiKotyrlo
- Keep unchanged web bundles stable across builds by @YevheniiKotyrlo
- Ship desktop UI.Image and the stylesheet asset loader
- Stop a folded iOS Split from resetting its columns on every update
- Keep an iOS Split sidebar's hide button on a stack's own bar
- Let an iOS Split's detail stack reach the window's far edge, and leave the sidebar button to apps that control the columns
- Ship the Android Markdown entry and enum methods and scope build errors to app files
- Let preserved during-escalation WebKit GC batch fire
- Spread directional soft shadows across both texel axes
- Read numeric Linux output arguments in their scalar storage
- Keep temporal sampling inside each camera viewport
- Keep scrolling smooth under a moving gradient mask #1723 by @YevheniiKotyrlo
- Preserve numeric font variants in authored styles
- Trigger WebKit old-space GPU texture GC without raising heap target
- Let every account on a machine queue for a browser
- Let headless tests mount an app's own Swift view
- Record resolved Swift imports outside the app root for dev servers

### Performance

- Publish material assets only when their values change
- Size reflection storage to active probes
- Skip redundant scene buffer copies and covered sky shading
- Reuse entity columns during transform and visibility propagation
- Publish new mesh references before the first draw
- Apply view changes with the next camera pose
- Skip empty material dependency visits in the asset sweep
- Update only affected queries on component changes
- Draw each view once per display timestamp
- Compile the large iOS mount file four ways instead of 32
- Prepare ocean waves and share default surface pipelines at launch
- Prepare a nested push in the stack that owns its key
- Skip snapshots of list rows that stay in the viewport
- Keep the previous screen’s detached list rows drawn on push
- Keep an iOS Split's sidebar mounted while it collapses, on a UIKit bar of its own
- Decode glTF indices straight into integer buffers
- Group compatible surfaces by their shader functions
- Scan shaders by token and compile active shadow layers
- Build primitives directly in their final buffers
- Reuse rigid glTF meshes across translated nodes

### Docs

- Distinguish biometric storage and orientation support by platform
- Describe Android widgets and how copies share content
- Show which controls and services ship on Windows

### Contributors

- Tanishq Kancharla
- @YevheniiKotyrlo

**Full changelog**: https://github.com/onejs/one/compare/v3.27.1...v3.28.0
