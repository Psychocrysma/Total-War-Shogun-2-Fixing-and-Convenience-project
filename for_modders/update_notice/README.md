# Show the TWS2 Fixing Project notices in your own mod

For Total War: SHOGUN 2 modders whose mod needs, or works better with, the TWS2-Fixing-Project DLL.

You can put two boxes on the main menu. The DLL looks after them; your mod needs no script.

| Box | Who sees it |
| --- | --- |
| **Install box**: "the DLL is not installed" | Players without the DLL (or with one older than 0.9.1). The DLL hides it. |
| **Update box**: "a newer version is out" | Players whose DLL (0.9.2 or newer) is behind the latest release on GitHub. |

A player with an up-to-date DLL sees neither. **You never have to update your mod when a new DLL comes out**: the
DLL asks GitHub for the latest release each time the game starts.

Using an AI assistant such as Claude? Give it `HANDOFF_FOR_AI.md` and your pack instead of reading on.

## What is in this folder

| File | Use |
| --- | --- |
| `tws2fix_notice.pack` | Ready-made: the main menu with both boxes |
| `tws2fix_notice_update_only.pack` | Ready-made: the main menu with only the update box |
| `add_notice.py` | A script that adds the boxes to your pack, also when your mod has its own main menu |
| `tws2fix_notice_boxes.bin`, `tws2fix_notice_update_only_boxes.bin` | Only the boxes, for a hex editor (way C) |

## First: does your mod change the main menu?

Open your pack in [RPFM](https://github.com/Frodo45127/rpfm) (game: Shogun 2) and look for the file
`ui\frontend ui\main`. It has no extension.

- **It is not there** (most mods): use way A.
- **It is there**: use way B or C. Way A would replace your own menu with the game's.

Make a copy of your pack before you start.

## Way A: copy the ready-made files (no main menu of your own)

1. In RPFM, open your pack and `tws2fix_notice.pack`.
2. Copy everything from `tws2fix_notice.pack` into your pack, keeping the paths: select its files, right-click,
   **Copy To Pack**, and choose your pack. (In older versions: right-click your pack, **Add…**, **Add from PackFile**.)
3. Your pack must now have these four files at exactly these paths:
   ```
   text\db\tws2fix_notice.loc
   ui\frontend ui\main
   ui\frontend ui\skins\tws2fix_notice_panel.tga
   ui\frontend ui\skins\tws2fix_update_panel.tga
   ```
4. Save your pack.

For the update box alone, use `tws2fix_notice_update_only.pack` (three files) instead.

## Way B: the script (works for every mod)

You need [Python](https://www.python.org/downloads/) 3.8 or later. Keep `add_notice.py` and `tws2fix_notice.pack` in
the same folder. Open a terminal there and run:

```
python add_notice.py "C:\path\to\MyMod.pack" --name "My Mod"
```

It writes a new file, `MyMod_with_notice.pack`, and leaves yours alone. If your mod has its own main menu, the boxes
are added to it. Dropping your pack onto `add_notice.py` in Explorer does the same, without the name.

| Option | What it does |
| --- | --- |
| `--name "My Mod"` | The install box is titled "MY MOD: THE DLL IS REQUIRED" |
| `--update-only` | Leaves out the install box |
| `--install-text a.txt`, `--update-text b.txt` | Your own wording, from text files |
| `--x 780 --y 100` | Another position, in the menu's 1280×1024 frame |
| `--check` | Only says what your pack contains |

You can run it again on the result, for example to change the text. It replaces the boxes it added before.

## Way C: a hex editor (your own main menu, no Python)

1. In RPFM, extract `ui\frontend ui\main` from your pack and open it in a hex editor such as HxD.
2. Search for the text `MainMenuCallbackComponent`. From there, search **forward** for the next `events_end`.
3. Right after `events_end` come eight `00` bytes, then four bytes with the number of items in the menu
   (`06 00 00 00` in the game's own file). If the eight bytes are not all `00`, stop and use way B.
4. Add 2 to that number: `06` becomes `08`. (Add 1 for the update box alone.)
5. Put the cursor right after those four bytes and **insert** (do not overwrite) the whole content of
   `tws2fix_notice_boxes.bin`. In HxD: open that file, select all, copy, then **Paste insert**.
6. Save, and put the file back into your pack at the same path.
7. Also copy the other three files from `tws2fix_notice.pack` into your pack: the `.loc` and the two `.tga` files.
   Do **not** copy its `ui\frontend ui\main`.

## Changing the text

Open `text\db\tws2fix_notice.loc` in RPFM and edit the text there. That is what the game shows; the copy inside the
menu file is not used. Check your lines in the game: the install box holds 18 lines and the update box 13, of about
88 characters each.

If your mod works without the DLL, say so in the install box ("recommended" instead of "needs"). Keep the part about
"Assets" and "Source code": players do download the source code by mistake.

## Test it

1. **Install box**: rename `dinput8.dll` in the game folder and start the game. The box must be on the main menu, with
   its dark background. Rename the file back afterwards.
2. **Nothing**: with the newest DLL installed, neither box shows.
3. **Update box**: install the release *before* the latest one from the project's Releases page (0.9.2 or newer) and
   start the game with an internet connection. The box must show. Then install the newest DLL again.

`tws2fix.log` in the game folder says what the DLL did:

```
mod_notice_hide: tws2fix_hide_notice hidden
update_check: tws2fix_show_update_notice shown (GitHub has v0.9.4, this is 0.9.3)
```

## Good to know

- **Two mods with their own main menu:** the game uses only one `ui\frontend ui\main`, from the mod higher in the
  Mod Manager's list. The other mod's boxes and menu changes do not appear. Expanded Japan ships one too.
- **The text shows but the dark background does not:** the pack has no date in its header. `add_notice.py`
  fills it in. It can happen with packs written by home-made scripts; saving the pack in RPFM should fix it.
- **You already have a "please install the DLL" box** that also shows to players who have the DLL: its component only
  needs a name that starts with `tws2fix_hide`. See "An existing box" in `HANDOFF_FOR_AI.md`.
- Players can switch the check off with `update_check=0` in `tws2fix.ini`. Nothing about them or your mod is sent.
- The boxes are free to use and change. A link to the project in your mod's description is appreciated:
  https://github.com/Psychocrysma/Total-War-Shogun-2-Fixing-and-Convenience-project
