# Faster menu layout and Lua updates

**Status** Open for review · **Commits** Pending · **Last checked against** 5162170

The frame counter can look healthy while the menu responds slowly. At the original 16:9 aspect ratio, the menu used to revisit its entire layout on every update. The optional shortcut applies the initial layout, then keeps the menu heartbeat and camera work without walking that tree again. At other aspect ratios, the script reuses a list of menu targets. It still checks animated positions each frame and rebuilds the list when the window shape, page structure or tuning changes.

There are also three independent experiments for Lua. Two reduce the cost of calls within automatic memory cleanup. The third avoids walking a table twice to look up one key. None changes the frame cap or the amount of memory the game is asked to release per step.

## Try it

These options start off. Use a build containing this change. Open PowerShell in its folder and try just the menu change first.

~~~powershell
$env:FABLE_N7_MENU = '1'
.\fable_2.exe
~~~

To try the other options, set any of the following before starting a new process.

~~~powershell
$env:FABLE_N7_GC = '1'
$env:FABLE_N7_WORLD_GC = '1'
$env:FABLE_N7_LOOKUP = '1'
~~~

The variables affect only programs started from this shell. Close it and open the game normally to return to the default settings. If a menu is misplaced, mention the window shape, whether it was resized, the screen involved and which switches were set. No controller, gameplay or save changes are required.

See the [technical notes](technical.md) for the tests and known limits.
