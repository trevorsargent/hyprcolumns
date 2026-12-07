# hyprcolumns

A column layout for [Hyprland](https://hypr.land). Windows live in columns that
fill the screen, stacked top to bottom inside each column.

- A **new window joins the focused window's column**, right below it.
- **Send a window to column N** with one keybind, or **solo it into a new
  column** to its left or right.
- A column that loses its last window disappears; the rest widen to fill it.
- **Resize** columns and windows by dragging borders or from the keyboard. The
  space comes from every column (or window) on that side, proportionally, like
  the master layout's smart resizing.
- **Drag and drop** a window into any column, at any position, or onto the
  outer edge of the screen to give it a new column there.
- The layout **survives plugin reloads**, so rebuilding doesn't scramble your
  windows.

**[Interactive demo →](https://trevorsargent.github.io/hyprcolumns/)**

Built against Hyprland **0.57.2**. Plugins compile against Hyprland's headers,
so rebuild after every Hyprland update.

## Install

### hyprpm

```sh
hyprpm add https://github.com/trevorsargent/hyprcolumns
hyprpm enable hyprcolumns
```

### Manually

Requires the Hyprland headers (`pkg-config --cflags hyprland` must work),
CMake 3.27 or newer, and a C++23 compiler.

```sh
git clone https://github.com/trevorsargent/hyprcolumns
cd hyprcolumns
cmake -B build
cmake --build build
```

Then load it from your config. In Lua (`hyprland.lua`):

```lua
hl.plugin.load("/path/to/hyprcolumns/build/hyprcolumns.so")
hl.config({ general = { layout = "columns" } })
```

or in `hyprland.conf`:

```ini
plugin = /path/to/hyprcolumns/build/hyprcolumns.so
general {
    layout = columns
}
```

## Commands

Everything is a layout message, so bind it with `layoutmsg` (`hl.dsp.layout`
in Lua).

| Message | Effect |
| --- | --- |
| `movetocol N` | Move the focused window into column `N` (1-based). One past the last column makes a new column. |
| `newcol` / `newcol right` | Take the focused window out of its column into a new column to its right. |
| `newcol left` | The same, to its left. |

The standard dispatchers work too:

- **`movewindow l/r`** moves the window into the neighboring column. At the
  screen edge, a window sharing its column gets a new column there; a window
  already alone moves to the next monitor (if `binds:window_direction_monitor_fallback`
  is on).
- **`movewindow u/d`** swaps the window with the one above or below it. The
  sizes stay where they are.
- **`resizeactive`** grows or shrinks the window's column and its height in the
  column.
- **Mouse drag (`movewindow` bind)** drops the window into the column under the
  cursor, above the first window whose middle is below the cursor. Dropping in
  the outer 5% of the screen on either side makes a new column there.

### Example binds (Lua)

```lua
local mod = "SUPER"

for i = 1, 9 do
    hl.bind(mod .. " + " .. i, hl.dsp.layout("movetocol " .. i))
end

hl.bind(mod .. " + A", hl.dsp.window.move({ direction = "left" }))
hl.bind(mod .. " + S", hl.dsp.window.move({ direction = "right" }))
hl.bind(mod .. " + SHIFT + A", hl.dsp.layout("newcol left"))
hl.bind(mod .. " + SHIFT + S", hl.dsp.layout("newcol right"))
hl.bind(mod .. " + up",   hl.dsp.window.move({ direction = "up" }))
hl.bind(mod .. " + down", hl.dsp.window.move({ direction = "down" }))

hl.bind(mod .. " + mouse:272", hl.dsp.window.drag())
hl.bind(mod .. " + mouse:273", hl.dsp.window.resize())
```

### Example binds (hyprlang)

```ini
bind = SUPER, 1, layoutmsg, movetocol 1
bind = SUPER, A, movewindow, l
bind = SUPER, S, movewindow, r
bind = SUPER SHIFT, A, layoutmsg, newcol left
bind = SUPER SHIFT, S, layoutmsg, newcol right
bindm = SUPER, mouse:272, movewindow
bindm = SUPER, mouse:273, resizewindow
```

## Persistence

Each workspace's layout is saved to `$XDG_RUNTIME_DIR/hyprcolumns/ws-<name>`
whenever it changes. When the plugin is reloaded (or a workspace switches back
to `columns`), windows go back to their columns, positions and sizes.

Windows are matched by their address in the running compositor, so the layout
survives plugin reloads but not a Hyprland restart; `$XDG_RUNTIME_DIR` is
cleared on logout anyway.

## Development

```sh
cmake -B build                    # configure once
cmake --build build               # build build/hyprcolumns.so
cmake --build build -t reload     # build, then unload and reload it in the running Hyprland
```

A crash in a plugin takes the compositor down with it. To try changes safely,
run a nested Hyprland in a window with a test config that loads the plugin:

```sh
Hyprland --config ./test.lua
```

## License

BSD 3-Clause. See [LICENSE](LICENSE).
