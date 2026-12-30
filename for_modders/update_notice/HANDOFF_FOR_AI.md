# Handoff: add the TWS2-Fixing-Project notice boxes to a Shogun 2 mod

You are an AI assistant helping a modder. Their Total War: SHOGUN 2 mod needs or recommends the TWS2-Fixing-Project
DLL (`dinput8.dll`), and they want their mod to tell players when the DLL is missing or outdated. This file has
everything you need. Statements marked *(tested)* were checked in the running game (May 2023 build).

Project: https://github.com/Psychocrysma/Total-War-Shogun-2-Fixing-and-Convenience-project
Player link used in the boxes: `tinyurl.com/tws2fix`

## 1. How it works

The DLL hooks the engine's test "must this UI component stay hidden?" (asked when a component is built from a layout,
and each time it is set visible) and answers by the component's **name**:

| Name starts with | In the layout | What the DLL does | Needs DLL |
| --- | --- | --- | --- |
| `tws2fix_hide` | visible | always hides it *(tested)* | 0.9.1+ |
| `tws2fix_show_update` | hidden | shows it only if GitHub's latest release is newer than the installed DLL *(tested)* | 0.9.2+ |

- Case-sensitive prefix match, in any layout file. No script in the mod, no version number in the mod.
- The DLL asks `api.github.com` once per start, in the background, and compares the release tag (`vX.Y.Z`) with its own
  version. The last answer is kept in `tws2fix_update.txt` in the game folder.
- INI switches: `mod_notice_hide=1` and `update_check=1` (defaults).

**A new DLL release never needs a mod update.**

## 2. Ask the modder first

1. Is the DLL **required** or only **recommended**? (Changes the install text.)
2. Both boxes, or only the update box?
3. What name should the title of the install box use?
4. May you work on a copy of the pack? Never edit the original, `data.pack` or any other game file.

## 3. Do it with the script

Files, all in `for_modders/update_notice/` of the repository (branch `main`). Raw base URL:
`https://raw.githubusercontent.com/Psychocrysma/Total-War-Shogun-2-Fixing-and-Convenience-project/main/for_modders/update_notice/`

- `add_notice.py` (Python 3.8+, no packages)
- `tws2fix_notice.pack` (must sit beside the script)

If you cannot download them, ask the modder to attach that folder.

```
python add_notice.py MyMod.pack --check                 # has it its own main menu? boxes already in it?
python add_notice.py MyMod.pack --name "My Mod"         # writes MyMod_with_notice.pack
```

Options: `--update-only`, `--install-text FILE`, `--update-text FILE`, `--x N --y N`, `--out FILE`.
Exit code 0 means done; otherwise it prints `NOT DONE: <reason>` and no usable pack was made.

What it does:
- pack without `ui\frontend ui\main`: adds the game's own main menu with the boxes in it;
- pack with one: inserts the boxes into the mod's menu and leaves everything else in it alone;
- copies every other file byte for byte, reads the new pack back, and replaces boxes it added earlier.

Limits it enforces: install text 18 lines, update text 13 lines, 88 characters per line. For a *recommended* DLL, write
your own `--install-text`: "needs" and "REQUIRED" would be wrong. Keep the advice about "Assets" versus "Source code".

Then verify: run `--check` on the result, and compare the file list with the original. The only additions or changes
should be:

```
text\db\tws2fix_notice.loc
ui\frontend ui\main
ui\frontend ui\skins\tws2fix_notice_panel.tga      (not with --update-only)
ui\frontend ui\skins\tws2fix_update_panel.tga
```

## 4. Tell the modder about conflicts

A layout file is replaced as a whole. If two active mods both contain `ui\frontend ui\main`, only one is used: the one
higher in the Mod Manager's list *(tested)*. Expanded Japan ships one. If the mod is meant to run beside another mod
with its own main menu, say so before you add one, and offer to merge the boxes into the menu that wins.

## 5. An existing box

Some mods already show their own "install the DLL" box to everybody. To make the DLL hide it, rename its component so
that the name starts with `tws2fix_hide`, for example `tws2fix_hide_mymod`. In the layout a name is a u16 length
followed by the characters, so change both. Check that no script or other file of the mod uses the old name. The loc key
is a separate string and can stay.

To add the update box to such a mod, run `add_notice.py --update-only` **before** you rename the old box. Afterwards the
script refuses the pack, because it finds a `tws2fix_...` box that it did not make.

## 6. Formats, if you must do it by hand

All numbers are little-endian. `str` = u16 byte count + latin-1. `wstr` = u16 character count + UTF-16LE.

**Layout** (`ui\frontend ui\main`): starts with `Version054`. The game's own file is 79,348 bytes. A component is:

```
u32 uid | str name | str callback | i32 x | i32 y | 12 flag bytes | str | ff ff ff ff | ... | u32 child count | children | ...
```

- **The 8th flag byte is "visible"** (1 or 0). The engine reads it into component+0xF5.
- x and y are in a 1280x1024 frame.
- `component()` in `add_notice.py` writes a complete text box, field by field. Use it as the reference.

**Inserting into the menu:**
1. Find `str "main"` + `str "MainMenuCallbackComponent"`.
2. Find the next `events_end` after it, then skip 8 zero bytes. If they are not zero, the component has events or
   animations: parse them instead of guessing.
3. The next u32 is the child count (6 in the game's file, at 0x255). Add the number of boxes.
4. Insert the box bytes right after the count. `tws2fix_notice_boxes.bin` has both boxes, `..._update_only_boxes.bin`
   the update box. Later children are drawn on top.

**Text**: the game shows the text of the `.loc` entry, not the copy inside the layout *(tested)*. The key is
`ui_component_localisation_localised_string_` + the key stored in the component's state. Change the `.loc`, and keep
the layout copy the same. File: `ff fe` `LOC` `00`, u32 1, u32 entry count, then per entry `wstr key`, `wstr text`,
byte `01`. Use a file name of your own; a vanilla name would replace vanilla text.

**Images**: uncompressed 32-bit TGA (header bytes 16-17 = `20 08`), the size of the box. In the layout the path is
`UI\FrontEnd UI\Skins\name.tga`; in the pack `ui\frontend ui\skins\name.tga`.

**Pack** (PFH3): `PFH3`, u32 type (3 = mod), u32 0, u32 size of the dependency list, u32 file count, u32 index size,
u64 date (Windows FILETIME), dependency list, index (`u32 size` + path + `00` per file; 8 more bytes after the size if
type has bit 0x40), then the files in the same order.

**The date must not be 0.** With 0, the layout and the text load but none of the pack's images show, with no error
*(tested: same pack, only the date changed)*. `add_notice.py` fills it in when it is missing.

## 7. Testing in the game

| Test | How | Expected |
| --- | --- | --- |
| Install box | rename `dinput8.dll`, or set `mod_notice_hide=0` in `tws2fix.ini` | box with a dark background |
| Update box | install the release before the latest (0.9.2 or newer), start with internet | update box only |
| Nothing | newest DLL, default INI | neither box |

Without a second DLL: with the network **off**, put `v9.9.9` in `tws2fix_update.txt` in the game folder and start. The
box shows. Delete that file afterwards. (With the network on, the real answer replaces it.)

`tws2fix.log` in the game folder should have lines like these:

```
mod_notice_hide: tws2fix_hide_notice hidden
update_check: newer release v0.9.4 on GitHub (checked now); this is 0.9.3
update_check: tws2fix_show_update_notice shown (GitHub has v0.9.4, this is 0.9.3)
```

| Problem | Likely cause |
| --- | --- |
| No box at all | another mod's `ui\frontend ui\main` wins (section 4), or the pack is not switched on |
| Text without background | pack date is 0, or a wrong image path |
| Install box shows although the DLL is installed | DLL older than 0.9.1, `mod_notice_hide=0`, or a wrong name prefix |
| Update box never shows | DLL older than 0.9.2, `update_check=0`, or offline with no earlier answer |
| Update box always shows | the player's DLL really is old; compare the version in `tws2fix.log` |
| Update box shows without the DLL | its visible byte is 1 in the layout; it must be 0 |

You probably cannot run the game. Say which tests you did not do, and give the modder the table above.

## 8. When you hand the result back

Tell the modder: which file to use, which files were added, whether their own menu was kept, the main-menu conflict if it
applies, and which in-game tests are still open. Suggest a link to the project in the mod's description.
