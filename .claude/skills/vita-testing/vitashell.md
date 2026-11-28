# VitaShell links (LINK=ftp or LINK=usb)

Read this only when the project's `LINK` is `ftp` or `usb`, or when the user
picks one of them for a run. Below, `FTP="ftp://$VITA_IP:$FTP_PORT"`.

## Basics

- **VitaShell** is opened from LiveArea through the **VitaDeploy** app:
  VitaDeploy > **File Manager**. "VitaShell" below means that.
- **SELECT** in its File Manager opens either USB transfer or the FTP
  server, depending on its settings (START > **SELECT button** row).
- **USB transfer** mounts `ux0:` at `$MOUNT` (`lsusb`: `054c:05d3`). It
  stops the VitaSync plugin (no video, no input) until it's closed with
  **CIRCLE**; the plugin comes back by itself about 5 s later (`054c:1337`).
  `ur0:` isn't exposed: the user copies a file from there to `ux0:downloads/`
  in VitaShell first.
- **FTP** dialog: **✕ OK** keeps the server in the background, **○ Cancel**
  disconnects. While it runs, a page-with-arrow icon shows left of the clock
  and **PS is locked**: VitaShell (and VitaDeploy) can't be left until FTP is
  closed (SELECT brings the dialog back, then ○ Cancel). Video and FTP work
  at the same time. VitaShell's file list doesn't refresh after an FTP
  change: leave the folder and come back in.
- FTP paths look like `$FTP/ux0:/data/...`. A URL ending in `/` lists a
  folder (`ls -l` style). The server refuses `--list-only` (`502`) and
  answers `curl -sSI` with the file's `Content-Length`.
- **USB transfer freeze:** with plugin build 110 or older (`$VITACTL status`),
  opening USB transfer in a boot where vitactl sent input or ran `status`
  freezes the Vita until it's forced off. In that boot, use FTP, or have
  the Vita rebooted. From build 111 it works, but VitaShell rarely hangs
  ~30 s (PS frees it). After a hang while closing, the Vita hasn't re-read
  `ux0:`: have it rebooted before anything is written to `ux0:`.

## Opening the link

If step 1's check fails, ask the user to open VitaDeploy > File Manager,
then:

- **usb:** press SELECT (set to USB) and plug the Vita in;
- **ftp:** press SELECT (set to FTP), check the dialog shows `$VITA_IP`
  (same network as the PC), and choose ✕ OK.

Then check again. If a different `/media/$USER/*` folder appears, ask
rather than guess.

If FTP doesn't answer at `VITA_IP`, or the dialog shows another address
(the router gave the Vita a new IP), the saved address is out of date. Ask
for the new one the way setup question 4 does in SKILL.md: read it from the
dialog, offer "Find it for me" (SKILL.md, "Finding the Vita's IP address";
close FTP first, since PS is locked while it runs), or let the user type
it. Once the user confirms it, update `VITA_IP` (and `FTP_PORT`) in the
project file's **Connection**.

## Copying

**USB:** copy, compare, flush:

```bash
cp <source> "$MOUNT/<path on ux0:>" && cmp <source> "$MOUNT/<path on ux0:>" && sync
```

**FTP:** upload, then compare the server's size with the local one:

```bash
curl -sS --fail -T <source> "$FTP/ux0:/<path on ux0:>"
size=$(curl -sSI "$FTP/ux0:/<path on ux0:>" | tr -d '\r' | sed -n 's/^Content-Length: //p')
[ "$size" = "$(stat -c %s <source>)" ] && echo "copy OK" || echo "SIZE MISMATCH: $size"
```

Before the test starts, the link is closed: USB transfer with CIRCLE (the
plugin needs USB back for auto and semi), FTP with SELECT, then ○ Cancel
(PS is locked until then). With auto, Claude does it (see "Driving
VitaShell"). Otherwise the user does.

## Driving VitaShell (TESTING=auto)

**Setting SELECT to FTP**, every time before Claude presses SELECT:

1. `$VITACTL press START` opens VitaShell's settings; take a shot.
2. Find the **SELECT button** row. If it says USB, move to it (`press DOWN`
   or `UP`, a shot after each) and `press CROSS` to switch it to FTP.
3. A shot must show FTP. Leave the settings (the key the screen shows, else
   `press CIRCLE`) and check in a shot that the File Manager is back.
4. Only then `press SELECT`.

If a shot doesn't show the row clearly, stop and ask the user. It's left on
FTP afterwards; say so in the report. An FTP dialog already on screen is
closed with `press CIRCLE`, which is always safe.

- **Close FTP:** "Setting SELECT to FTP", SELECT, `press CIRCLE` on the
  dialog, then a shot must show the icon by the clock gone.
- **Open FTP after the test:** from LiveArea, find VitaDeploy's bubble in a
  shot, `touch` it, start it, choose **File Manager**, then "Setting SELECT
  to FTP" and SELECT. A shot must show `$VITA_IP` in the dialog, then
  `press CROSS` (OK, background). Leave the video on.
- Claude never opens USB transfer itself; with `LINK=usb`, ask the user.
  (With build 110 or older, after input in this boot, use FTP instead.)

## Bringing results back

`SRC` and `RESULTS` come from the project file's **Results** block, and
`DEST` from step 3. `SRC` is written the vitactl way (`ux0:<folder>`), so
each script converts it first. Results on `ur0:` can't be reached this way:
the user copies them to `ux0:downloads/` in VitaShell first.

**USB:** `mv` across drives copies first and deletes each original only
after its copy succeeded. It deletes results on the Vita, so ask first
(naming the files):

```bash
SRC="$MOUNT/${SRC#ux0:}"
mkdir -p "$DEST"
for f in $RESULTS; do [ -e "$SRC/$f" ] && mv "$SRC/$f" "$DEST/"; done
sync
ls -la "$DEST"; ls -la "$SRC"
```

**FTP:** downloads each file, compares its size with the server's, and
deletes it on the Vita only when they match. Folders are walked and removed
once empty. Ask first (naming the files), since it deletes:

```bash
SRC="ux0:/${SRC#ux0:}"
mkdir -p "$DEST"
url()     { printf '%s' "$FTP/$SRC/$1" | sed 's/%/%25/g; s/ /%20/g; s/#/%23/g; s/?/%3F/g'; }
entries() { curl -sS --fail "$(url "$1")" | tr -d '\r'; }   # $1: "" or "folder/"
name()    { sed -E 's/^([^ ]+ +){8}//'; }   # the name after "-rw-r--r-- 1 vita vita SIZE Mon DD HH:MM"
files()   { entries "$1" | grep '^-' | name; }
dirs()    { entries "$1" | grep '^d' | name | grep -vxE '\.\.?'; }
fetch() {   # $1: path under SRC; moved to the same path under DEST
    curl -sS --fail "$(url "$1")" -o "$DEST/$1" || return 1
    size=$(curl -sSI "$(url "$1")" | tr -d '\r' | sed -n 's/^Content-Length: //p')
    [ -n "$size" ] && [ "$size" = "$(stat -c %s "$DEST/$1")" ] || return 1
    curl -sS -Q "DELE /$SRC/$1" "$FTP/" > /dev/null
}
move_dir() {   # $1: folder under SRC
    mkdir -p "$DEST/$1"
    files "$1/" | while IFS= read -r g; do fetch "$1/$g" || echo "NOT MOVED: $1/$g"; done
    dirs "$1/" | while IFS= read -r d; do move_dir "$1/$d"; done
    curl -sS -Q "RMD /$SRC/$1" "$FTP/" > /dev/null 2>&1 || echo "NOT REMOVED: $1/"
}
for f in $RESULTS; do
    if dirs "" | grep -qxF "$f"; then move_dir "$f"
    elif files "" | grep -qxF "$f"; then fetch "$f" || echo "NOT MOVED: $f"
    else echo "not on the Vita: $f"; fi
done
ls -laR "$DEST"
```

If the user doesn't want the results deleted, copy them instead (`cp -r` for
USB; for FTP, drop the `DELE`/`RMD` lines).

## Closing at the end

- **USB:** say the Vita can be unplugged, or that USB transfer is closed
  with CIRCLE.
- **FTP:** close it so PS works again. With auto, Claude does it ("Close
  FTP" above), then `$VITACTL watch stop`. Otherwise, tell the user to press
  SELECT, then ○ Cancel, in VitaShell.
