---
name: vita-testing
description: Test a build of the current project on the PS Vita. The first time in a project it asks how to test (automated with vitactl, semi-automated, or manual) and how files reach the Vita (the VitaSync plugin's file transfer by default, or VitaShell FTP or USB transfer), and saves the answers in .claude/vita-testing.md, so later runs ask nothing. Then it builds, copies the build, runs or guides the test, brings the results back to a folder in /tmp and reads them. Use when the user asks to test on the Vita, to copy or send a build to the Vita, or to fetch, move or read results from it.
argument-hint: "[flavour]"
---

# Testing a build on the Vita

**Setup** runs only when the project file has no `## Preferences` section.
After that, every run does **1** check the link, **2** build and copy,
**3** test, **4** bring the results back, **5** report.

## Setup (first run in a project)

Read `.claude/vita-testing.md` at the project's root. If it has a
`## Preferences` section, skip this part: ask nothing, go to step 1.

Otherwise, ask the user (AskUserQuestion, one question at a time):

1. **How do you want to test?**
   - **Automated (Recommended):** Claude drives the whole test with vitactl
     (buttons, touch, shots, video recording) and reads the results. Offer it
     only if what the test must show can be checked on screen or in the logs.
     If it can't, drop the (Recommended) tag and put it on Semi-automated.
   - **Semi-automated:** Claude builds, copies, watches the screen (shots,
     recordings) and brings the results back. The user presses the buttons.
   - **Manual:** no vitactl at all. Claude builds, copies, prints the steps
     for the user and brings the results back.
2. **How should files reach the Vita?**
   - **VitaSync file transfer (Recommended):** over the plugin's own cable,
     no VitaShell, PS stays free, works while an app runs. Needs plugin
     build 119+ and the udev rule. Don't offer it with Manual (it uses
     vitactl).
   - **VitaShell FTP:** VitaShell's FTP server, over Wi-Fi.
   - **VitaShell USB transfer:** VitaShell's USB mode mounts the card.
3. **Unless the answers are Manual + FTP/USB: where is `vitactl.py`?**
   Always ask, and don't guess or fill in a path yourself. If the project
   file already has a `VITACTL`, offer it as the first option. Check the
   answer with `<path> --help` (it should list `watch`, `shot`, `push`...),
   and ask again if it fails. Save it as `VITACTL` in **Connection**.
4. **With FTP only: what's the Vita's IP address?** Options:
   - the project file's `VITA_IP`, if it has one, first;
   - **Find it for me (Recommended):** Claude reads it on the Vita's screen
     ("Finding the Vita's IP address" below). Offer it only if vitactl is
     usable: `VITACTL` known (question 3) and `lsusb` shows `054c:1337`;
   - **I'll type it:** tell the user where to find it: Settings > Network >
     Internet Connection Status > IP Address (or VitaShell's FTP dialog).

   With Manual, only "I'll type it". Port: `1337` unless the user gives
   another one. Save both as `VITA_IP` and `FTP_PORT` in **Connection**.

Then fill in what the file is missing, asking only what the choices need
(and skipping what the user says doesn't apply):

- **Connection:** `MOUNT` (where USB mode mounts `ux0:`, USB only; plug it
  in and look under `/media/$USER/`); `VITACTL` comes from question 3, and
  `VITA_IP` and `FTP_PORT` from question 4;
- **Folder on ux0:**: where the program reads and writes its files;
- **Flavours:** for each one, the build command and output, the `.vpk` and
  `.self`, title ID and app name if it's an app, and the default flavour
  (used when `$ARGUMENTS` is empty);
- **Destination:** if the build isn't an installed app: where it goes and
  how it's loaded;
- **Results:** files and folders to bring back, where they are, and what
  each one is;
- **Never touched:** saves, settings and anything else of the user's;
- **What to test from:** the docs that say what a test must show, and what's
  normal;
- **Reading results:** how to read each result;
- **Keeping captures:** where a result may be kept in the project, if
  anywhere.

Write it all to the file with this template. Keep the headings and the
variable names exactly as they are (every step reads them). In the
**Connection** block, write only the lines the choices need. A section that
doesn't apply gets one line saying so. If the file already exists, add the
missing parts and keep what's there.

````markdown
# Testing <project> on the Vita

Project facts for the `vita-testing` skill.

## Preferences

```bash
TESTING=auto         # auto | semi | manual
LINK=plugin          # plugin | ftp | usb
```

## Connection

```bash
VITACTL=<path>/vitactl.py          # auto, semi, or LINK=plugin: the user's answer
VITA_IP=192.168.1.x                # LINK=ftp: VitaShell's FTP server
FTP_PORT=1337                      # LINK=ftp
MOUNT=/media/<user>/<card>         # LINK=usb: ux0: in VitaShell's USB mode
```

## Folder on ux0:

`<folder>/` (`ux0:<folder>/`): what the program reads and writes there.

## Flavours

Default: **<flavour>**.

| flavour | build command | build output | .vpk / .self | title ID | app name |
|---|---|---|---|---|---|
| <name> | `<command>` | `<path>` | `<vpk>` / `<self>` | `<TITLEID>` | <name> |

Warnings already in the code: <list, or "none">.

## Destination

<Only if the build isn't an installed app: the path on the Vita, and how
it's loaded (reboot, henlo...).> Otherwise: "Installed app: app/<TITLEID>/".

## Results

```bash
SRC="ux0:<folder>"                 # where the results are on the Vita
RESULTS="<file> <folder>"          # space-separated, relative to SRC
```

- `<file>`: what it is, and when it's written.

## Never touched

<Saves, settings, other files of the user's.>

## What to test from

<The docs that say what a test must show, and what's normal while testing.>

## Reading results

<How to read each result.>

## Keeping captures

<Where a result may be kept in the project, or "None: results stay in /tmp".>
````

The file holds local settings (the Vita's IP, paths on this PC), so it's
never committed. If the project is a git repository, check it's ignored:

```bash
git check-ignore -q .claude/vita-testing.md || printf '\n# Local settings of the vita-testing skill (IP, paths)\n.claude/vita-testing.md\n' >> .gitignore
git ls-files --error-unmatch .claude/vita-testing.md 2>/dev/null && git rm --cached -q .claude/vita-testing.md
```

The second line only untracks a file that was already committed. The file
stays on disk. Tell the user, since it shows as a deletion in `git status`
and its old content stays in the history.

`SRC` is always written the vitactl way (`ux0:<folder>`, or `ur0:...`),
whatever the link. [vitashell.md](vitashell.md) converts it for FTP and USB.

Tell the user that's saved, and that they can change it by editing the file
or asking. If `LINK` is `ftp` or `usb`, read [vitashell.md](vitashell.md)
now: every step below points to it.

## 1. Check the link

One check, for `$LINK` only:

| `LINK` | check | answers with |
|---|---|---|
| plugin | `$VITACTL ls ux0:` | the card's folders |
| ftp | `curl -sS --connect-timeout 5 "ftp://$VITA_IP:$FTP_PORT/ux0:/"` | the card's folders |
| usb | `ls "$MOUNT/"` | `app/ data/ VitaShell/` among others |

If it fails, say why and how to fix it, then wait for the user:

- plugin: "no file transfer" means build 119+ is needed; "no permission"
  means the udev rule (the message says how to install it); nothing on
  `lsusb | grep 054c:1337` means the plugin isn't running (reboot + henlo).
- ftp / usb: see [vitashell.md](vitashell.md), "Opening the link".

Never switch to another link without saying so. The user may pick another
one for this run, and the preference stays as it is unless they ask.

## 2. Build and copy

1. Build the flavour. New warnings count (the project file lists the ones
   already in the code):

   ```bash
   <build command> 2>&1 | grep -iE "warning|error" -A3
   <build command> 2>&1 | tail -3
   ```

2. Where it goes: an installed app (`app/<TITLEID>/` exists) gets the `.self`
   copied over `app/<TITLEID>/eboot.bin`; an app that isn't installed gets its
   `.vpk` copied to `ux0:downloads/` (installed from VitaShell, ✕ on it);
   anything else goes to the project's **Destination**.
3. If the target already exists, that's an overwrite: ask first (Rules).
4. Copy and check:
   - **plugin:** `$VITACTL push <source> <path>` (`push --yes` only after
     the user's OK for that overwrite). `push` writes `<path>.vstmp`, renames
     it, and checks the size on the Vita.
   - **ftp / usb:** see [vitashell.md](vitashell.md), "Copying".

## 3. Test

`DEST=/tmp/<project>-$(date +%Y%m%d-%H%M)`: create it now, and every shot
and recording goes there, numbered (`$DEST/01-<what>.png`).

What the test must show, and what's normal, come from the project file's
**What to test from**.

If the test needs VitaShell's FTP server and the project file has no
`VITA_IP` (e.g. `LINK=plugin`), ask for it the way setup question 4 does,
offering "Find it for me" first, before FTP is started. Save the answer as
`VITA_IP` and `FTP_PORT` in **Connection**.

### TESTING=auto

1. **Plugin up.** `lsusb | grep 054c:1337`; if VitaShell's USB transfer is
   open, it must be closed first (see [vitashell.md](vitashell.md)). Wait up
   to a minute:
   `for i in $(seq 1 30); do lsusb | grep -q 054c:1337 && break; sleep 2; done`.
   No `1337`: say so and stop.
2. **Video.** `$VITACTL watch start`, one attempt (if it fails, follow its
   advice). Add `--audio` when sound matters. It gives about 60 fps
   at every size (53 at 960x544 with a plugin from before 2026-12-12).
3. **Start the app.** `$VITACTL press PS` for LiveArea, find its bubble in a
   shot (`swipe` between pages), `touch` it, start it, then a shot.
4. **Run the test** with `press`, `hold`, `stick`, `touch`, `swipe`, `run`.
   Look at each shot before the next input and say what it shows. For
   anything under a second (a flash, a stutter, frame rate), run
   `$VITACTL record SECONDS "$DEST/<what>.mkv" [--before S] &` while `run`
   plays the inputs, then `$VITACTL analyze` it and look at the frames it
   flags. Anything unexpected (a dialog, a crash, an error code): stop and
   show the user.
5. **Done:** quit the app. With `LINK=ftp`/`usb`, open the link again as
   [vitashell.md](vitashell.md), "Driving VitaShell", says.

### TESTING=semi

1. Plugin up and video on, as in auto (1, 2).
2. Give the user numbered steps: what to do, what to watch for, what's
   normal. Ask them to say when they start and when they're done.
3. While they play, take shots and record (`record … &`) at the moments that
   matter, and say what you see. Send no input.
4. When they're done, `analyze` the recordings. With `LINK=ftp`/`usb`, ask
   them to open the link (see [vitashell.md](vitashell.md)).

### TESTING=manual

No vitactl. Print, in a few numbered lines:

- how to install or load the build, if needed (install the `.vpk`, reboot +
  henlo for a plugin...), and which app to start;
- what to do, for how long, and what to watch for;
- what's normal;
- when done: quit the app and open the link again (see
  [vitashell.md](vitashell.md)), then say so.

Wait for them.

## 4. Bring the results back

First, run step 1's check again. Nothing is moved or deleted until it
passes.

Then copy each of the project's **Results** into `$DEST`:

- **plugin:**

  ```bash
  # SRC and RESULTS: the project file's Results block
  for f in $RESULTS; do $VITACTL stat "$SRC/$f" >/dev/null 2>&1 && $VITACTL pull -r "$SRC/$f" "$DEST/"; done
  ls -laR "$DEST"
  ```

  Then ask the user before deleting what was pulled (name the files), and
  only then `$VITACTL rm --yes "$SRC/<file>"`, one file per OK.
- **ftp / usb:** see [vitashell.md](vitashell.md), "Bringing results back".

If a copy fails, say which one and leave the rest alone.

## 5. Report

- The results folder (full path).
- What was found, compared with what the test should show (**Reading
  results**), and what it means.
- For auto and semi, the shots that matter.
- With `ftp`/`usb`, what to close on the Vita (see
  [vitashell.md](vitashell.md)). With auto, `$VITACTL watch stop` at the end.

## Rules

- **Deleting or overwriting anything on the Vita** (any link: `rm`, `rmdir`,
  `push`/`mv`/copy onto an existing file, an `eboot.bin` replaced, results
  deleted after copying): ask the user first, every time, naming the command
  and the target. One OK covers that one command. Never pass `--yes` to
  vitactl without it. Saved preferences don't change this.
- Never touch what the project file lists under **Never touched**.
- Commit nothing. Results stay in `/tmp` unless **Keeping captures** says
  otherwise.
- This skill has a copy in sync-vita's `.claude/skills/vita-testing/`.
  Change `~/.claude/skills/vita-testing/`, then copy it over that one and
  check with `diff -r`.

## vitactl notes

- `$VITACTL --help` lists the commands. Paths look like `ux0:data/file`
  (`ux0:` `ur0:` `uma0:` `imc0:` `xmc0:` `grw0:`). File commands: `ls`,
  `stat`, `pull [-r]`, `push [-r]`, `mkdir`, `rm`, `rmdir`, `mv`. `-r` never
  replaces a file.
- `$VITACTL status` shows the plugin build. It can press PS (build 90+).
  Input works again about 1 s after `watch stop` (build 115+); with older
  builds, send input before stopping the video.
- From plugin build 107 the Vita keeps its sound while `--audio` runs; if
  `status` says muted, tell the user, and `watch stop` gives the sound back.

## Finding the Vita's IP address

Claude reads it in the Vita's Settings. It needs vitactl, the plugin running
(`054c:1337`), and VitaShell's FTP server **not** running (PS is locked while
it runs). This only reads a screen: change no setting, and run no connection
test.

1. If the video is off, `$VITACTL watch start` (and `watch stop` at the end).
2. `$VITACTL press PS` for LiveArea, then a shot. Find the **Settings**
   bubble: it may be inside a folder (on sync-vita's Vita: **Système** >
   **Paramètres**), or on another page (`swipe`). `touch` it, then start it.
3. `touch` **Network**, then **Internet Connection Status**, a shot after
   each. Labels follow the Vita's language (French: **Réseau**, **État de la
   connexion Internet**). Touch the label text, on the left: **Airplane
   Mode**'s checkbox is on the right of the first row, and **Test Internet
   Connection** sits just above the status row.
4. **IP Address** (**Adresse IP**) is below the first screen. Scroll with a
   short swipe (`swipe 700 400 700 250`), a shot after each, until it shows;
   a longer swipe goes past it (it's just above **Subnet Mask**). Wait about
   1.5 s before the shot, since the list fades while it scrolls. If Wi-Fi is
   off or there's no address, say so and ask the user to turn Wi-Fi on (FTP
   needs it).
5. `press CIRCLE` back to the Settings home, then `press PS`.
6. Tell the user the address you read. VitaShell's FTP dialog confirms it
   later (`ftp://<IP>:<port>`): if they differ, the dialog wins.
