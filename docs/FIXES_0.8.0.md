# CR1-U 0.8.0: every fix

Every fix since v0.7.5, by area. Each line links its pull request, and the player's report where there is
one. The release notes are in [packaging/release-notes.md](../packaging/release-notes.md).

## Bugs the original game has too

Chaos Rings (iOS 2.2.0) has these bugs too. Each was checked against the original's code; the port fixes
them anyway.

- **Walking along a wall:** standing against a wall, you now slide along it instead of sticking. The
  original undoes your whole step when it starts on the wall's surface.
  ([#11](https://github.com/DuIslingr/CR1-U/pull/11))
- **Field effects stopping each other:** a scene that stops one effect no longer stops another too. The
  original files them by effect number times character number, so effect 3 on the leader and effect 1 on
  the second character share a number and stop together. ([#11](https://github.com/DuIslingr/CR1-U/pull/11))
- **Save and Return to Title when the save fails:** you go back to "Save data?" instead of leaving for the
  title unsaved. The original never checks that `data.dat` was written: it carries on as saved and goes to
  the title. ([#11](https://github.com/DuIslingr/CR1-U/pull/11))
- **Saves that can't be deleted:** Reset Data says which save it couldn't remove and keeps your game, and an
  old resume point is never offered over a newer save. The original ignores whether its files were
  removed, so a resume point left behind came back at the next start.
  ([#11](https://github.com/DuIslingr/CR1-U/pull/11))

## The port's own bugs

Everything below was this port's own bug (v0.7.5 or earlier), unless it says *original too* (see above).

### Setup and copies

- Setting up the Vita Prequel Trilogy no longer deletes the other ports' (CRO-U, CR2-U, CR3-U) copies in a
  shared game folder. ([#13](https://github.com/DuIslingr/CR1-U/pull/13))
- The four ports take turns setting up the shared Vita trilogy folder; one that has to wait says so.
  ([#13](https://github.com/DuIslingr/CR1-U/pull/13))
- A setup cut short (closed, crashed) is put right at the next start: the copy you had goes back, a
  half-made one is removed. ([#11](https://github.com/DuIslingr/CR1-U/pull/11),
  [#13](https://github.com/DuIslingr/CR1-U/pull/13))
- An Android APK and OBB go in as one: a try cut short is undone whole.
  ([#11](https://github.com/DuIslingr/CR1-U/pull/11))
- CR1-U's setup files now carry `.cr1` in their names, so it never touches another port's files in a
  shared folder, nor your own `.old` folders. ([#11](https://github.com/DuIslingr/CR1-U/pull/11),
  [#15](https://github.com/DuIslingr/CR1-U/pull/15))
- An archive another port had unpacked first is no longer skipped by CR1-U.
  ([#15](https://github.com/DuIslingr/CR1-U/pull/15))
- A `.apks` / `.xapk` dropped into `android/` is unpacked only if it is Chaos Rings', and its APKs are
  named after the game's package, so another port's `base.apk` is left alone.
  ([#15](https://github.com/DuIslingr/CR1-U/pull/15), [#16](https://github.com/DuIslingr/CR1-U/pull/16))
- A broken or cut archive (zip, `.ipa`, APK, Vita dump) fails cleanly instead of putting in part of a copy;
  the copy you had stays when its replacement fails. ([#11](https://github.com/DuIslingr/CR1-U/pull/11))
- A full or read-only game folder falls back to your user folder, Vita decryption included.
  ([#11](https://github.com/DuIslingr/CR1-U/pull/11))
- An `.ipa` whose app name could reach outside the game folder (`..`, `\`, `:`) is refused.
  ([#11](https://github.com/DuIslingr/CR1-U/pull/11))
- The search for a macOS `.app` no longer loops forever at the disk's root.
  ([#11](https://github.com/DuIslingr/CR1-U/pull/11))
- Two starts or setups at once no longer step on each other.
  ([#11](https://github.com/DuIslingr/CR1-U/pull/11))
- `--prepare`: cancelling no longer asks for the copy again next time; a `prepared.txt` that can't be written
  is a failure (exit 1); a different copy at the same path is set up again.
  ([#11](https://github.com/DuIslingr/CR1-U/pull/11))
- A fan translation is never read from a setup's leftover folder.
  ([#15](https://github.com/DuIslingr/CR1-U/pull/15))

### Saves

- Android (and likely iOS): saves and settings failed on a fresh install with "The save couldn't be
  written"; the save folder was removed at every start. A failed save now logs why.
  ([#14](https://github.com/DuIslingr/CR1-U/pull/14), [issue #12](https://github.com/DuIslingr/CR1-U/issues/12))
- A `data.dat` the game can't read is no longer replaced by the old `save1..4.dat`; saving over it keeps a
  copy as `data-unreadable-<time>.dat`. ([#11](https://github.com/DuIslingr/CR1-U/pull/11))
- Save and Return to Title when the save fails: back to "Save data?". *Original too.*
  ([#11](https://github.com/DuIslingr/CR1-U/pull/11))
- Reset Data that can't delete a save says so and keeps your game; an older resume point is never offered
  over a newer save. *Original too.* ([#11](https://github.com/DuIslingr/CR1-U/pull/11))
- Loading a save whose map your copy lacks goes back to the title instead of an empty field.
  ([#11](https://github.com/DuIslingr/CR1-U/pull/11))
- A damaged save is refused instead of half-read; item counts stay within 0 to 99.
  ([#11](https://github.com/DuIslingr/CR1-U/pull/11))
- Portable folder: copying an earlier install's saves resumes properly after a cut-short start, and no
  longer brings back saves that Reset Data removed. ([#11](https://github.com/DuIslingr/CR1-U/pull/11))
- Vita save import: one closed, crashed or killed partway is finished at the next start, or you are told
  before the title; one import at a time per profile. ([#16](https://github.com/DuIslingr/CR1-U/pull/16))
- Vita save import: when the game's save can't be made from the imported files, your earlier save stays in
  use and you are told (it said "imported"). ([#11](https://github.com/DuIslingr/CR1-U/pull/11),
  [#16](https://github.com/DuIslingr/CR1-U/pull/16))
- Vita save import: an earlier unfinished import (a hidden file phones can't delete) no longer blocks new
  ones. ([#16](https://github.com/DuIslingr/CR1-U/pull/16))
- Vita save import: odd files in the save folder (a pipe, huge numbers) no longer hang or break it.
  ([#11](https://github.com/DuIslingr/CR1-U/pull/11))

### Vita/Android add-ons

- *Options > Game*'s Vita Assets / Android Assets rows name the copy in use, instead of "None (next start)".
  ([#16](https://github.com/DuIslingr/CR1-U/pull/16), [issue #10](https://github.com/DuIslingr/CR1-U/issues/10))
- Left / Right turns an add-on on or off, a copy found in `vita/` or `android/` too; on Android, Enter does
  the same (there's no folder dialog). ([#16](https://github.com/DuIslingr/CR1-U/pull/16),
  [issue #10](https://github.com/DuIslingr/CR1-U/issues/10))
- `vita=none` in `settings.ini` now turns off a copy found in `vita/`; `android=none` no longer stops an
  Android copy that is the whole game. ([#16](https://github.com/DuIslingr/CR1-U/pull/16),
  [issue #10](https://github.com/DuIslingr/CR1-U/issues/10))
- "Used from the next start" is shown only once `settings.ini` was written.
  ([#11](https://github.com/DuIslingr/CR1-U/pull/11))
- A Vita music track that can't be decoded falls back to the Android or iOS one.
  ([#11](https://github.com/DuIslingr/CR1-U/pull/11))
- An Android copy given as a bare file name (an OBB in the working folder) is found.
  ([#11](https://github.com/DuIslingr/CR1-U/pull/11))
- With an Android copy added over iPad data, the title, logos and a few other screens kept the Android
  release's iPhone-laid art, so the title was cut off with a black band. They now keep the iPad's.
  ([#22](https://github.com/DuIslingr/CR1-U/pull/22), [issue #10](https://github.com/DuIslingr/CR1-U/issues/10))
- A decrypted Prequel Trilogy `app/` + `addcont/` dropped into `vita/` is found and set up.
  ([#22](https://github.com/DuIslingr/CR1-U/pull/22), [issue #10](https://github.com/DuIslingr/CR1-U/issues/10))
- Over a Vita copy, the Android Assets row says why it is off instead of offering on / off.
  ([#22](https://github.com/DuIslingr/CR1-U/pull/22))

### Controls and touch

- Phone taps land the first time: a resting finger's tremble counted as a slide.
  ([#20](https://github.com/DuIslingr/CR1-U/pull/20), [issue #18](https://github.com/DuIslingr/CR1-U/issues/18))
- Esc, and Android's Back, ask "Quit the game?" instead of closing at once.
  ([#20](https://github.com/DuIslingr/CR1-U/pull/20), [issue #17](https://github.com/DuIslingr/CR1-U/issues/17))
- Quit's question: a puzzle block held as it opens does nothing when you let go; no scene skips behind it;
  the pad's cancel answers No on the title. ([#20](https://github.com/DuIslingr/CR1-U/pull/20))
- A skip held while Options, the manual or Quit's question opens no longer skips the scene behind it.
  ([#20](https://github.com/DuIslingr/CR1-U/pull/20))
- Opening or closing Options with V drops a held press, so a gauge or Yes / No under it isn't answered.
  ([#11](https://github.com/DuIslingr/CR1-U/pull/11))
- A Camp list swipe keeps following your finger. ([#11](https://github.com/DuIslingr/CR1-U/pull/11))

### Display

- The bars beside the screen stay black in every layout; in the iPad layout with Widescreen off, a painted
  room spilled into one side. ([#21](https://github.com/DuIslingr/CR1-U/pull/21))
- Quit's question, the save import's question, the "!" and fades darken the whole window, bars included.
  ([#21](https://github.com/DuIslingr/CR1-U/pull/21))
- Text Outline (Fixed): no background showing through at the letters' soft edges.
  ([#11](https://github.com/DuIslingr/CR1-U/pull/11))
- Translucent PVRTC textures are no longer drawn a little too opaque.
  ([#11](https://github.com/DuIslingr/CR1-U/pull/11))
- Bright additive texture blends are capped as the original's GPU did (Vulkan and OpenGL).
  ([#11](https://github.com/DuIslingr/CR1-U/pull/11))
- OpenGL: Texture Filtering: Sharp works as on Vulkan. ([#11](https://github.com/DuIslingr/CR1-U/pull/11))
- A Vita model's untextured part no longer picks up a texture.
  ([#11](https://github.com/DuIslingr/CR1-U/pull/11))
- HD models: each part takes its own colours. ([#11](https://github.com/DuIslingr/CR1-U/pull/11))
- Smooth movement: no snap at the end of a blend; a move that stops holds its last pose instead of
  starting over. Smooth Models: fixes in how corners are smoothed.
  ([#11](https://github.com/DuIslingr/CR1-U/pull/11))
- Vulkan: running out of video memory, a refused frame or a lost window recovers or stops cleanly instead
  of crashing or hanging. ([#11](https://github.com/DuIslingr/CR1-U/pull/11))
- MSAA uses only sample counts the GPU has. ([#11](https://github.com/DuIslingr/CR1-U/pull/11))
- FSR 4 / DLSS failing at one size is tried again at the next; FSR 3 recovers after a dropped frame.
  ([#11](https://github.com/DuIslingr/CR1-U/pull/11))
- Menu text keeps its layout when video memory runs out. ([#11](https://github.com/DuIslingr/CR1-U/pull/11))
- Chinese, Japanese and Korean text in the port's own menus wraps by character, not off the edge.
  ([#11](https://github.com/DuIslingr/CR1-U/pull/11))
- A bad character in a translation no longer cuts a line short.
  ([#11](https://github.com/DuIslingr/CR1-U/pull/11))

### Menus

- Camp: using a category's last item moves on to the next category with items.
  ([#11](https://github.com/DuIslingr/CR1-U/pull/11))
- Emergency Exit: if home's field can't load, you keep the item.
  ([#11](https://github.com/DuIslingr/CR1-U/pull/11))
- The port's translation files: a few entry forms that were misread are read right.
  ([#11](https://github.com/DuIslingr/CR1-U/pull/11))
- The Vita put-back and save import messages in all eight languages.
  ([#11](https://github.com/DuIslingr/CR1-U/pull/11), [#13](https://github.com/DuIslingr/CR1-U/pull/13),
  [#16](https://github.com/DuIslingr/CR1-U/pull/16))

### Gameplay

- Walking along a wall: you slide along it instead of sticking. *Original too.*
  ([#11](https://github.com/DuIslingr/CR1-U/pull/11))
- Field effects no longer stop each other. *Original too.* ([#11](https://github.com/DuIslingr/CR1-U/pull/11))
- A warp, or the return to the Ark after a lost battle, to a field that can't be read leaves you where you
  are, and the screen no longer stays black. ([#11](https://github.com/DuIslingr/CR1-U/pull/11))
- A warp into a field whose own start point isn't found places you at the warp's point.
  ([#11](https://github.com/DuIslingr/CR1-U/pull/11))
- A floor's edge counts as floor. ([#11](https://github.com/DuIslingr/CR1-U/pull/11))
- A battle's ending no longer starts over when the game catches up frames.
  ([#11](https://github.com/DuIslingr/CR1-U/pull/11))
- Music no longer freezes the game on a track that can't be decoded.
  ([#11](https://github.com/DuIslingr/CR1-U/pull/11))
- Damaged or modded game files (scripts, models, textures, archives, sounds, collision, battle data) are
  refused instead of crashing, hanging or reading past their data.
  ([#11](https://github.com/DuIslingr/CR1-U/pull/11))
- An MP-based heal with cheat-sized MP can't overflow. ([#11](https://github.com/DuIslingr/CR1-U/pull/11))
- Trophies: an odd trophy number no longer lands on the first trophy.
  ([#11](https://github.com/DuIslingr/CR1-U/pull/11))

### Android/iOS

- Android: the port's own launcher icon instead of the robot.
  ([#20](https://github.com/DuIslingr/CR1-U/pull/20), [issue #19](https://github.com/DuIslingr/CR1-U/issues/19))
- Saving on a fresh install: see Saves. ([#14](https://github.com/DuIslingr/CR1-U/pull/14),
  [issue #12](https://github.com/DuIslingr/CR1-U/issues/12))
- The README says where Android and iOS keep `settings.ini` and the saves.
  ([#20](https://github.com/DuIslingr/CR1-U/pull/20), [issue #12](https://github.com/DuIslingr/CR1-U/issues/12))
- Changing a video setting no longer freezes the screen for about a second.
  ([#11](https://github.com/DuIslingr/CR1-U/pull/11))
- Android: the font search prefers one that draws Japanese as well as Latin.
  ([#11](https://github.com/DuIslingr/CR1-U/pull/11))
- iOS / macOS: MetalFX gets the GPU it needs and resets cleanly.
  ([#11](https://github.com/DuIslingr/CR1-U/pull/11))

### Desktop

- The side bars in a window or fullscreen wider than 4:3: see Display.
  ([#21](https://github.com/DuIslingr/CR1-U/pull/21))
- Esc asks before quitting; the window's close button still quits at once.
  ([#20](https://github.com/DuIslingr/CR1-U/pull/20), [issue #17](https://github.com/DuIslingr/CR1-U/issues/17))
- FSR 4: a folder missing the upscaler DLL no longer hides a complete one.
  ([#11](https://github.com/DuIslingr/CR1-U/pull/11))

### Tools

- `--set` always wins over `settings.ini`; `cheats=` on its first line is read.
  ([#11](https://github.com/DuIslingr/CR1-U/pull/11))
- `--android` given twice: the last one counts; `--android none`, `--user-dir --prepare` and
  `--options-page` do as written. ([#11](https://github.com/DuIslingr/CR1-U/pull/11))
- `--export-models` / `--export-textures` exit 1 when anything failed to export.
  ([#11](https://github.com/DuIslingr/CR1-U/pull/11))
- The viewer: Options' Return to Title no longer gets stuck with the leader hidden (P).
  ([#11](https://github.com/DuIslingr/CR1-U/pull/11))
- Self-tests no longer touch your `settings.ini`; the 2.2.0-only checks run only on 2.2.0's files.
  ([#11](https://github.com/DuIslingr/CR1-U/pull/11))
- `crtool`, the Python tools and the Ghidra scripts: bounds and error checks.
  ([#11](https://github.com/DuIslingr/CR1-U/pull/11))
- `tools/import_vita_save.py` is the four ports' newest shared version, with the profile lock.
  ([#11](https://github.com/DuIslingr/CR1-U/pull/11), [#16](https://github.com/DuIslingr/CR1-U/pull/16))
- `packaging/make_icons.py` makes only the targets named. ([#20](https://github.com/DuIslingr/CR1-U/pull/20))
- CI: a tagged release without the Android release key fails; linuxdeploy is a fixed, checked release;
  the macOS library check fails the job; the APK's icon is checked; Windows builds again.
  ([#11](https://github.com/DuIslingr/CR1-U/pull/11), [#16](https://github.com/DuIslingr/CR1-U/pull/16),
  [#20](https://github.com/DuIslingr/CR1-U/pull/20))

## Known gap

- **Black screen on Android with all three copies** couldn't be reproduced on PC, even with the reporter's three
  real copies and low memory limits. v0.7.4 could stop drawing after a refused GPU submit or a failed screen
  rebuild; both are fixed ([#11](https://github.com/DuIslingr/CR1-U/pull/11)). Android now writes
  `chaosrings.log` to the game folder so a recurrence can be diagnosed
  ([#22](https://github.com/DuIslingr/CR1-U/pull/22), [issue #10](https://github.com/DuIslingr/CR1-U/issues/10)).
