# VitaSSH

SSH in both directions on the PlayStation Vita. One tree, one build command, two
homebrew apps that install side by side on the same memory card:

| App | Tile | TitleID | Built on | What it is |
| --- | --- | --- | --- | --- |
| `ssh_client_vita` | VitaSSH | `ROM000069` | libssh2 | Connects **out** to any SSH server, with a vita2d terminal and saved profiles |
| `ssh_server_vita` | VitaSSHd | `ROM000070` | libssh | Listens for connections **in** from a devbox and gives you a shell over the Vita's devices |

Both are experimental. The client is the older, better-traveled half; the server is the
half that makes the device worth logging into, and it is new — read its status note before
planning on it.

## Screenshot

<img width="960" height="544" alt="VitaSSH client terminal" src="https://github.com/user-attachments/assets/6dd46da1-1ae0-4790-9b9a-85d6aa143d9d" />

*The client's interactive shell: `neofetch` on an Alpine box over a pty session. The banner
block at the top is the terminal's limits showing — see [Terminal](#terminal).*

---

## Client — `ssh_client_vita` (`ROM000069`)

A libssh2 client with its own terminal renderer. Pick or define a profile, connect over
WiFi, and run commands on the remote host from the Vita.

- **Connect** to any SSH server that takes a password, on any port you type in.
- **Two ways to run something**: <kbd>○</kbd> sends one command over an exec channel,
  <kbd>△</kbd> opens an interactive pty session (`TERM=xterm`) with Ctrl-C, Tab, arrow
  keys on the shoulders, and a resize that tells the server.
- **Profiles**: up to 10, edited through the on-screen keyboard, kept in
  `ux0:data/vitassh/profiles.dat`.
- **Command history**: the last 32 single commands, kept in `ux0:data/vitassh/history.dat`.
  With the terminal showing, <kbd>↑</kbd> <kbd>↓</kbd> walk the list newest-first and
  <kbd>○</kbd> or <kbd>✕</kbd> opens the keyboard prefilled with the selected command.
- **Network**: sceNet and sceNetCtl bring-up with the state reported to the terminal, so a
  radio that never came up is not mistaken for a server that is down.

### Controls

| Where | Input | Does |
| --- | --- | --- |
| Main menu | <kbd>↑</kbd> <kbd>↓</kbd> <kbd>✕</kbd> | Profiles · About · Exit; <kbd>START</kbd> exits |
| Profiles | <kbd>△</kbd> | New profile (IME: host, port, user, password) |
| Profiles | <kbd>✕</kbd> | Connect with the selected profile |
| Profiles | <kbd>□</kbd> | Edit the selected profile |
| Profiles | <kbd>START</kbd> | Delete the selected profile (press twice) |
| Terminal | <kbd>△</kbd> | Interactive shell |
| Terminal | <kbd>○</kbd> or <kbd>✕</kbd> | One command; the keyboard opens prefilled with the selected history entry |
| Terminal | <kbd>↑</kbd> / <kbd>↓</kbd> | Older / newer command in history |
| Terminal | touch drag | Scroll the output |
| Terminal | back touch | Jump to the bottom |
| Terminal | <kbd>START</kbd> | Leave the shell, or leave to the menu and disconnect |
| Shell | <kbd>△</kbd> | Type a line to the pty |
| Shell | <kbd>□</kbd> | Special-key menu (Ctrl-C, Tab, arrows) |
| Shell | <kbd>✕</kbd> | Ctrl-C |
| Shell | <kbd>○</kbd> | Tab |
| Shell | <kbd>L</kbd> / <kbd>R</kbd> | Up / Down |
| Shell | <kbd>SELECT</kbd> | Resize the terminal |

### Terminal

A 120×24 cell grid drawn with vita2d and the Vita's PGF font. It implements the CSI subset
that ordinary command output needs: cursor movement and positioning, erase line and screen,
SGR colors including bold and bright, save and restore cursor. Scrollback is 1000 lines
with a scrollbar, driven by touch.

What that deliberately leaves out is what full-screen programs ask for — see
[known issues](#known-issues).

### Where it is limited

Honest list, because the useful part of a README is telling you what will disappoint you:

- **Password authentication only.** No public key auth, and no verification of the
  server's host key either: the client authenticates to whatever completed the handshake.
  Do not log in over a network you do not trust. Tracked in `TASK-005`.
- **No full-screen programs.** `vim`, `top` and pagers redraw over themselves because the
  alternate screen and scroll regions are not implemented. `TASK-007`.
- **Fonts, not Unicode.** Output is drawn from the PGF font, so the ASCII range is
  dependable and box-drawing characters, many line-drawing glyphs and non-Latin scripts are
  not — the garbled banner in the screenshot above is exactly this.
- **Profiles store the password in plaintext** on the memory card, next to the host and
  username.
- Single commands are capped at 256 characters of input.

---

## Server — `ssh_server_vita` (`ROM000070`)

A libssh-based server: `ssh` at the Vita from a devbox and you get a shell whose filesystem
is the Vita's own devices.

> **Status.** The shell, exec mode and SFTP have been smoke-tested on a device with `scripts/smoke.sh` (`TASK-001.04`, `TASK-002`), from both a macOS devbox (OpenSSH 10.6) and a Linux one (OpenSSH 9.6), which agree check for check. A few edge cases are still unproven; see Known issues.

### On the Vita's screen

The server app is a console, not a terminal: it shows listening state, the Vita's IP, the
port, the session count, the host key fingerprint and whether that key is on storage, how
you are allowed to sign in and which `authorized_keys` said so, and a rolling log of
connections, logins and commands. <kbd>START</kbd> stops the server.

- Listens on **port 22**, falling back to **2222** if something already holds it. The port
  in use is printed.
- Up to **4 concurrent sessions**, each with its own working directory, driven from one
  poll loop, so a slow `du` in one session cannot starve the others. Four is a hardware
  limit rather than a preference: each session is its own libssh session with its own
  buffers on a device with no swap.

### Where its files live

Each device has two directories under its own `data` directory: the server's, `vitasshd`, which holds `sshd.log`, and the user's home, `home`, which holds `.ssh` (the host key and `authorized_keys`) and the folders `Downloads`, `Documents` and `Pictures`. Devices are tried in the order below, and the first the server can create and write is the one it uses.

| Device | Path in a file manager | Path in the shell | Survives a reboot |
| --- | --- | --- | --- |
| `ux0:` internal storage or memory card | `ux0:data/home` | `/ux0/data/home` | yes — **use this one** |
| `uma0:` a USB drive in the host port | `uma0:data/home` | `/uma0/data/home` | yes, while plugged in |
| `xmc0:` the Vita TV's own card | `xmc0:data/home` | `/xmc0/data/home` | yes, while mounted |
| `ur0:` internal system storage | `ur0:data/home` | `/ur0/data/home` | yes |

Why a list rather than one path: which partition a homebrew app can actually write is something only the device knows. `ux0:` is the one every file manager reaches, but it is not guaranteed to be present (a PCH-2000 with no card), writable, or roomy. So:

- **The host key is read from the first device that has one**, in `<home>/.ssh`. Nothing is generated while a key exists anywhere on the device — a second identity is worse than a slow boot.
- **A new host key is saved in the first device's `.ssh` that accepts it.** If none does, the key lives in memory, the server still runs, and the status line reads `not saved: new fingerprint each boot` so you hear it from the Vita rather than from your client.
- **`authorized_keys` is read from the first device that has the file** — never a merge of all four. Two files both claiming to authorize you is how a card you forgot about starts letting people in.
- **`~` is the home of the first device that can have one.** If none can, it is the first server directory that exists, or `/ux0`, and the console says so.
- **Upgrading from a build that kept those files in `<device>:data/vitasshd`:** at boot the host key, its `.pub` and `authorized_keys` are moved into `<home>/.ssh` when the new place lacks them. It is a rename on one device, so the host key's fingerprint does not change. If a move fails, the file is read where it is.

Nothing about that search is silent: the screen and its log say where the key came from or
went to, which `authorized_keys` was read, how many of its lines were keys, and how many
were not. Read the screen once and you know which directory your device is using.

The screen prints a path the way the server hands it to the device — `ux0:/data/home`,
the first column's directory with the slash moved one character. Both spell the same place;
a file manager takes either.

One letter apart and worth saying: the **client** keeps its profiles in `ux0:data/vitassh`,
the **server**'s directory is `ux0:data/vitasshd`.

### Signing in

The host key is Ed25519, generated on first run and saved as `ssh_host_ed25519_key` with
its `.pub` beside it, in the first directory that will have it. The fingerprint is on the
screen in the `SHA256:…` form OpenSSH prints, and the `.pub` exists so you can check that
the two agree: copy it off the card and `ssh-keygen -lf ssh_host_ed25519_key.pub` prints
the same string.

There are two sign-in states, and the console tells you which one you are in:

1. **`authorized_keys` present** — public key authentication. One key per line in the usual
   `ssh-ed25519 AAAA… comment` form, `#` comments allowed, up to 32 keys; a malformed line
   is skipped, named on the console with its line number, and counted on the screen rather
   than losing you the file. **Any username is accepted; the key is the credential.** The
   console reads `N key(s) in ux0:/data/home/.ssh/authorized_keys`. Option prefixes
   (`from="…"`, `no-pty`) are accepted and ignored — this server has no use for them.
   Trailing `\r` from a Windows editor is tolerated; a line over 4 KB is not.
2. **No `authorized_keys`** — the server generates a 12-character password and prints it on
   the Vita's screen, again for any username. The alphabet drops the letters and digits that
   are hard to tell apart on a small screen at arm's length. This is a bootstrap for getting
   your key onto a device that has no keyboard, not a way to live: it stops working the
   moment `authorized_keys` has a key in it.

A file that is there but yields no keys falls back to the password rather than refusing
everything — and says so, because "my key is installed and it will not let me in" is not
something a person should have to debug over a 12-line screen.

The host key, the password and every key exchange are seeded from the Vita's hardware RNG.
If that seed is not available the server refuses to start rather than mint a predictable
host key and let you find out later.

### From a devbox

Install `ssh_server_vita.vpk`, launch it, and note the IP and the sign-in line.

```sh
# bootstrap: any username, password as shown on the Vita's screen
ssh vita@192.168.1.50

# once your public key is in ux0:data/home/.ssh/authorized_keys
ssh -i ~/.ssh/id_ed25519 vita@192.168.1.50

# one command, no shell
ssh -i ~/.ssh/id_ed25519 vita@192.168.1.50 'ls /ux0/vita'

# if 22 was taken, the console says so and you want:
ssh -p 2222 -i ~/.ssh/id_ed25519 vita@192.168.1.50
```

`ssh-copy-id` will not work yet: it sends a compound `sh -c` command line, and this shell has no `sh`, so install
`authorized_keys` yourself — VitaShell, a USB copy, or any route that writes a file to
`ux0:data/home/.ssh/` — and restart the server so it re-reads it.

### Copying files with sftp and scp

The server speaks SFTP, so `sftp` works as usual and `scp` works through its SFTP mode.

```sh
sftp -i ~/.ssh/id_ed25519 vita@192.168.1.50

scp -s -i ~/.ssh/id_ed25519 game.vpk vita@192.168.1.50:/ux0/data/
scp -s -i ~/.ssh/id_ed25519 vita@192.168.1.50:/ux0/data/vitasshd/sshd.log .
```

Paths are the same POSIX paths the shell uses: `/` lists the devices, `/ux0` is the memory card, and a session starts in its home, `ux0:data/home` (`/ux0/data/home`). `-s` selects scp's SFTP mode, which needs OpenSSH 8.7 or later and is the default from 9.0 (an older client has no `-s`, so use `sftp`); the legacy scp protocol (`scp -O`) is not supported, because the shell has no `scp` command to run.

What to expect, because the Vita is not a Unix filesystem:

- An upload is written to `NAME.part` and renamed over `NAME` when the transfer finishes, so a transfer that is cut off leaves nothing under the real name, and the `.part` file is removed when the session ends.
- Every file reports owner 0:0 and mode 0644 (directories 0755, read-only devices 0444 and 0555), and nothing is ever reported as a symlink.
- `chmod` and `chown` fail with "Operation unsupported" instead of pretending to work. `scp` sends a chmod after every upload, so each upload prints `scp: remote fsetstat: Operation unsupported`; the file still arrives byte for byte and `scp` exits 0, for a 0644 file and for a 0755 one alike (checked with OpenSSH 10.6 on macOS).
- File times cannot be set, so `scp -p` and `sftp put -p` copy the data and leave the times alone.
- `rename` works within a device. Across devices it is refused rather than copied, and renaming onto a directory is refused. `sftp`'s `rename` replaces an existing file.
- At most four sessions run at once; a fifth connection is refused.

### When your client says the host key has changed

```
@    WARNING: REMOTE HOST IDENTIFICATION HAS CHANGED!     @
```

OpenSSH is comparing the key the Vita just offered against the one it recorded for that
address, and it is right to stop: on a normal host that message is what a man in the middle
looks like. Here there are two ordinary causes, and the Vita's own `host key` line tells you
which one you are looking at.

| The screen says | What happened | Do this |
| --- | --- | --- |
| `not saved: new fingerprint each boot` | No data directory would accept the key, so a new one is minted every time you start the server | Fix the write, not the client: see the [data directories](#where-its-files-live) above. Until then expect the warning every boot. |
| `saved in <path>` | That file changed underneath the client — corrupted by a save that did not finish, deleted, or replaced | Copy the `.pub` off the card and run `ssh-keygen -lf ssh_host_ed25519_key.pub`; its `SHA256:…` should match the screen. |

Then drop the stale entry, and note the bracketed form — OpenSSH records a non-standard port
as `[address]:port`, so the plain form will not match:

```sh
ssh-keygen -R 192.168.1.50          # port 22
ssh-keygen -R "[192.168.1.50]:2222" # port 2222
```

Reconnect and compare the fingerprint in the prompt against the Vita's screen before
accepting it. If you verify nothing else about this device, verify that one line: it is the
only thing between you and typing a password to whoever happens to be answering on port 22.

A key change is only a nuisance once, and only if the same fingerprint comes back. Check it
across a reboot: same `SHA256:…` on the screen before and after means the key is genuinely
persisted, and the warning should never come back for this address again.

### The shell

The Vita has no fork or exec, so this is a busybox-style shell: commands are functions
running in the server's own process, the working directory belongs to the session rather
than to libc, and POSIX paths are mapped onto sceIo devices at the boundary.

```
:  alias  awk  cat  cd  cp  curl  date  devices  df  du  echo  env  exit  export  false  grep  head  help
ls   mkdir  mv   printenv  pwd  reboot  rm   rmdir  sed  shutdown  sort  stat  tail  touch  true  unalias  uname  uniq  unset  vcmd  vpk  wc  wget  whoami
```

`env` and `printenv [NAME...]` report this session's own variables, so two sessions never
see each other's. `TERM` is what the client's pty request named (`dumb` until then), and
`LANG` is also taken from a client env request; `COLUMNS` and `LINES` are refused, because
the pty request is the one authority for window size. `PATH` is decorative: commands come
from the builtin table, never from a search path.

`du [-ahks] [PATH...]` prints one `SIZE<TAB>PATH` line per directory, children before their parent and the argument's own total last, with paths as typed (`du .` prints `./src`). Sizes are in 1K units and a file counts its `st_size` rounded up, so they are apparent sizes: the FAT `stat()` has no block count, and a desktop `du` that rounds to clusters will show larger numbers. `-a` adds a line per file, `-s` prints only the total, `-h` prints `254M`-style sizes and `-k` is the default.

`vcmd HOST PORT [LINE]` sends one newline-terminated line to a TCP port and prints the
reply, which is how you drive a plugin's debug socket from a session you are already
sitting in -- `vcmd 127.0.0.1 1339 status` for the Wi-Fi Turbo remote control, `1338`
for the vitacompanion command port. It stands in for that plugin's `tools/bench/vcmd.py`
client, so you do not have to leave the terminal to talk to the device; the command
itself is generic and any request/response port will take it. It is not called `netcat`
because it is not one: one line out, the reply in, then the socket is closed.

Two limits worth knowing. It takes a numeric IPv4 address only -- a name would need
`gethostbyname()`, and a builtin may not block the server's one poll loop on an unbounded
resolver lookup. And the whole exchange gets five seconds, served non-blocking so other
sessions keep running while it waits. Loopback is asymmetric: `:1339` answers because it
lives on the plugin's own thread, but `127.0.0.1:22` is this server waiting on itself, so
it just spends the deadline.

`grep PATTERN [FILE...]` prints the lines that match, and reads a pipe as well as files
(`ls /ux0 | grep data`). **Pattern syntax: POSIX basic regular expressions** — `.`,
`[ ]`, `^`, `$`, and the operators `\( \)`, `\{m,n\}`, `\|`, `\+`, `\?`. This is real
regex, not literal substring matching; unescaped `+ ? ( ) { } |` are ordinary bytes, the
way BRE defines them. Options: `-i` case-insensitive, `-v` invert, `-n` line numbers,
`-c` count only, `-l` file names only, `-q` quiet (exit status only). With no FILE it
reads the session's stdin; with several files each match is prefixed `file:`. Exit status
follows the convention: **0** a line matched, **1** none did, **2** an error (bad pattern,
unreadable file). A file that cannot be read is reported as `grep: FILE: reason` and the
other files are still searched. A line longer than **4096 bytes** is reported as too long
rather than matched, never silently truncated into a wrong answer; and a pattern too
expensive to match in the step budget is refused rather than allowed to hang the session.

`sed [-n] [-e SCRIPT]... [-f FILE] [SCRIPT] [FILE...]` is a deliberately small stream editor that
reads files or the session's stdin (`cat f | sed 's/a/b/'`) and writes to stdout. **Supported
subset:** `s/RE/TEXT/` (first match on each line) and `s/RE/TEXT/g` (all of them) with any
delimiter (`s|/ux0/a|/ux0/b|`; `\|` is a literal `|` there), `d` (delete the line), `p`
(print it again), `q` (print the line, then stop reading, across files too), and `-n` to
turn off the automatic print. Commands are separated by `;` or a newline, `#` starts a
comment, and several `-e` or `-f` scripts apply in the order given. `RE` is exactly grep's
POSIX basic syntax, from the same engine, and a match is the leftmost, then longest, as in
GNU sed; in `TEXT`, `&` is the match and `\&`, `\\` and `\DELIM` are themselves. Anything
else is **refused with a message that names it, before any line is read**: line addresses
and ranges (`1,5d`, `/x/d`, `$d`), hold space (`h H g G x`), labels and branches, `{ }`
blocks, `y a i c w r` and the other commands, back-references (`\1`), `\n` or `\t` in
`TEXT`, the `s` flags other than `g` (`p`, `i`, a number, `w`), an empty `RE`, `-E`/`-r`,
and `-i`. `-i` in particular is never accepted quietly: rewriting a file nobody asked to
rewrite is the failure to avoid, so to edit a file write a new one and move it over the
old (`sed 's/a/b/' f > f.new ; mv f.new f`). Differences from GNU sed that remain: every
output line ends in a newline, including a last line that had none; a line over **4096
bytes** stops the run with `sed: FILE: line N: too long`, and so does a substitution whose
result passes **8192 bytes**, rather than truncating or skipping a line and handing back a
shorter file than the input; at most 32 commands, and a replacement of at most 255 bytes.
Exit status is **0** on success, **1** for a bad script or option or a stopped run, and
**2** when a file could not be read (`sed: FILE: reason`), in which case the other files
are still processed.

`awk [-F SEP] 'PROGRAM' [FILE...]` is a deliberately small awk for pulling fields out of lines: it reads files or the session's stdin (`ls /ux0 | awk '{print $1}'`) and writes to stdout. **Supported subset:** one rule, `[PATTERN] { print ARG, ARG... }`. The pattern is a `/regex/` (POSIX extended, as in awk, run on the same engine as grep) or a comparison `OPERAND == != < <= > >= OPERAND`; with no pattern every line is used and with no action the line is printed. An operand or print argument is a field `$1`, `$2`, ... (`$0` is the whole line, `$NF` the last one), `NF`, `NR`, a number or a `"string"`. A field is compared as a number when it looks like one and the other side is a number, otherwise as a string, as awk does, and a field the line does not have is the empty string. `print` joins its comma-separated arguments with one space; several `print` statements may be separated by `;`. Fields split on runs of blanks and tabs, or with `-F SEP` on one character exactly (`-F:`, `-F ,`, `-F '\t'`), keeping empty fields, so `a::b` has three. `NR` counts across files. Anything else is **refused with a message that names it, before any line is read**, so there is never partial output: `BEGIN` and `END`, variables and assignment (including `$1 = x` and `NF = 2`), arithmetic (including `$(NF-1)`), `if`, `while`, `for` and `do`, functions and calls (`length`, `substr`, `printf`), `getline`, `next`, `exit`, `~` and `!~`, `!`, `&&`, `||`, `?:`, ranges (`/a/,/b/`), more than one rule, output redirection (`print > file`), string concatenation (`print $1 $2`; separate arguments with commas), `-v`, `-f`, `-Ft` and an `-F` longer than one character (real awk reads it as a regular expression). A bare word such as the `x` in `$3 == x` is a variable in awk, so write `$3 == "x"`. A program it cannot parse is `awk: reason` with status 2, never treated as text. Bounds: a line over **4096 bytes**, a line with more than **128 fields**, or a print longer than **8192 bytes** stops the run with `awk: FILE: line N: ...` rather than being cut; at most 16 arguments per `print`, 8 statements and 128 bytes per string literal. Exit status is **0** on success and **2** for a bad program or option, an unreadable file (the other files are still read), or a stopped run.

`head [-n N | -c N] [FILE]` prints the first N lines (**10** by default) or the first N
bytes, and `tail [-n N | -c N] [FILE]` the last — the whole file when it holds fewer lines
than you asked for. With no FILE both read the session's stdin. The two agree with `grep`
on what a line is: one ends at a newline, and a file whose last line has none still prints
that line without inventing one, so a trailing newline never comes back as a blank line.
`head -n 0` and `tail -n 0` print nothing and exit **0**; GNU exits 1 for those, which is
the one place either tool deliberately differs, because an empty answer here is what you
asked for rather than a failure.

`tail` reads the file **backwards in 4 KB steps** and stops as soon as it holds the answer,
so `tail -n 20` of a 12 MB log costs twenty lines of reading and not the file; `head` stops
at the Nth newline. Options are `-n` for lines and `-c` for bytes, written `-n20` or
`-n 20`, and `tail +20` is accepted as the older spelling of `tail -n +20`. A line over
**4096 bytes** is reported as too long (`head: FILE: line too long (limit 4096 bytes)`, exit 1) instead of being cut to the prefix that fits. Both commands stream, so the lines before it have already been written, and `tail` may also have written up to 4096 bytes of the long line before it reports the error; `head` writes none of it. `-f` is refused with a plain
"following a file is not supported": waiting for a file to grow means sleeping, and a
sleeping command parks every other session in this server's one poll loop. Exit status is
**0** on success and **1** on a failure such as an unreadable file or a line over the
bound; a bad option or a count operand that is not a non-negative integer is **2**. With
several FILE arguments each answer is preceded by `==> name <==`, the coreutils header, and
a file that cannot be read is reported as `head: FILE: reason` while the others are still
printed (the exit status is then nonzero, because a partial answer you cannot tell is
partial is the worse result). Each file is streamed in turn and none is held while the next
is read, so several names cost no more memory than one.

`wc [-l] [-w] [-c] [FILE]` counts **lines, words and bytes** of a file or (with no FILE)
the session's stdin. A line is counted the way `grep` and `head` count one — by newline,
so a last line without a newline is still a line and a trailing newline never comes back as
a blank. A word is a run of non-blank bytes. With no flag all three columns print; with any
of `-l`, `-w`, `-c` only those print. With no FILE each count is right-aligned in seven, as
`wc` prints it; with file names the columns share one width (the widest count across every
row) and each row ends with the name, with a `total` row when more than one file is given.
`sort [-n] [-r] [-u] [FILE]` orders whole **lines**, and with no FILE reads stdin. Plain
`sort` is byte order (an unsigned byte compare, a proper prefix first); `-n` compares the
leading numeric value instead — leading blanks, an optional sign, digits and an optional
fraction — with byte order only as the tie-break, so `9` sorts under `10` while `1`, `01`
and `1.0` keep their byte order among themselves. `-r` reverses. `-u` keeps one line per
key, comparing keys *without* the byte tie-break, so `sort -nu` of `1`, `01`, `1.0` prints a
single line. The line kept from a run of equal keys is the one `sort -u` would keep: the
first of that run in the sorted order. `uniq [-c] [-d] [-u] [FILE]` collapses runs of
adjacent **byte-identical** lines and prints one line per run, in input order; unlike
`sort -u` it never reorders, so unsorted input with repeats scattered through it prints
each repeat run separately, which is why `uniq` follows `sort`. `-c` prefixes each line with
its run count right-aligned in seven, `-d` keeps only runs of two or more, `-u` only runs of
exactly one, and `-d` with `-u` prints nothing.

All three hold the whole input in memory before answering (there is no fork, and a walk may
not park the poll loop reading a socket a byte at a time), so an input over **4 MB** is
refused rather than answered short — `wc: FILE: file too large (limit 4194304 bytes)` — a
single line over **65536 bytes** by the two that keep lines is `line too long`, and a `-n`
key with more than **32 digits** is `numeric field too long`. Those bounds are the tool's
own; exit status is **0** on success, **1** on a read or bound failure, **2** on a bad
option or (for `uniq`) a second file name.

[`docs/vcmd.md`](docs/vcmd.md) has the arguments, the error strings, and the command
surfaces both plugins expose on those ports.

`curl [-LJOIfsSk] [-o FILE] URL` fetches one `http://` or `https://` URL with libcurl, so
`cd ~/Downloads && curl -LJO https://github.com/juanjsebgarcia/vita-turbo-wifi/releases/download/v0.7.2/wifiturbo.suprx`
leaves `wifiturbo.suprx` in `~/Downloads`. With no file option the body goes to the terminal
(and through `>`, like any builtin). Flags, which may be clustered (`-LJO`, `-sS`):

| Flag | Does |
| --- | --- |
| `-o FILE` | save to FILE, resolved through the path layer |
| `-O` | save under the URL's last path segment, in the current directory |
| `-J` | with `-O`, use the server's `Content-Disposition` file name when it offers one |
| `-L` | follow redirects, at most **10**; a loop or a longer chain is `more than 10 redirects` |
| `-I` | print the response headers (every hop with `-L`) and no body |
| `-f` | exit **22** on an HTTP 4xx or 5xx and save nothing, instead of saving the error page |
| `-s` | no progress meter and no error messages |
| `-S` | with `-s`, show errors again |
| `-k`, `--insecure` | skip certificate checks; a warning is always printed, even with `-s` |

A file name from the URL or from `Content-Disposition` is untrusted: any directory part is
dropped, and a name that is empty, contains `..`, a control byte, a trailing dot or space, or
a character FAT cannot hold (`: " * ? < > |`) is refused (`-J` says so and saves nothing). A
download goes to `NAME.part` beside the target and replaces `NAME` only when it finishes, so a
failed or abandoned transfer removes its partial file and leaves an earlier `NAME` alone. A
response over **256 MB** stops with an error naming the limit. HTTPS verifies the certificate
against `vs0:data/external/cert/CA_LIST.cer`, the system store, falling back to
`ux0:data/cacert.pem` (curl's `cacert.pem`) if a firmware lacks it, and fails with a sentence
naming the host and the verify result when it cannot. A transfer gives up after **15 s** with no
connection or **30 s** under 1 KB/s, and keeps the other sessions' sockets, handshakes and the
console serving while it runs. Exit status is **0**, curl's own code for a transfer failure
(**28** timeout, **60** certificate, **63** size limit, ...), or **2** for a bad command line or
URL. Name resolution is libc's blocking resolver, so a slow DNS server holds the shell for as
long as it takes to answer.

`wget [-q] [-O FILE] [--no-check-certificate] [--content-disposition] URL` is the same engine under wget's defaults, not a second HTTP client: `wget URL` behaves like `curl -L -f -O URL`, so it follows up to 10 redirects, exits nonzero on an HTTP 4xx or 5xx without saving the error page, and saves into the current directory under the URL's last path segment. Certificate checks, the 256 MB cap, the timeouts, the `NAME.part` handling and the file-name rules above are the same code, so the two can never disagree about whether a download was safe. `-O FILE` names the file (resolved through the path layer, with the writability check) and always wins over a server-supplied name; `-O -` writes the body to the terminal. `--content-disposition` is wget's spelling of `-J`. `-q` hides the progress meter, and an error still prints. `-r`, `-p` and `-m` are refused (`wget: -r: recursive download is not supported`) rather than ignored. Differences from GNU wget: an existing file is replaced, not kept as `NAME.1`, and the exit status is curl's code (**22** for an HTTP error, **28** timeout, **60** certificate, **63** size limit, **2** for a bad command line) rather than wget's 1 to 8.

`/` lists the mounted devices, `/ux0` is the memory card and `/tmp` is the scratch
directory; `devices` and `df` tell you what is actually there. Quoting (`'…'`, `"…"`, `\`)
works, `*` and `?` expand in arguments unless quoted, and the line editor keeps 12 lines of
history per session. `help` and `help COMMAND` are the reference on the device.

`/tmp` is a RAM-backed scratch store the server owns: fixed quotas of **4 MiB** of file
data, **127** files and directories, and **32** open handles, checked apart, so a full
data quota says "No space left on device", a full name table does too, and opening one
handle too many says "Too many open files". It shares nothing with `/ur0/tmp` or any
device, and it exists only while the server app runs: a reboot, a crash or an app exit
clears it, and nothing is written to persistent storage on its behalf. Only shell
commands reach it (SFTP does not yet: it answers `/tmp` names with "Permission denied"
until a later task bridges it); `cd /tmp && cd ..` lands on `/`, and `/tmp/../ux0/data/x`
is the ux0 file. The read-only `$TMPDIR` is `/tmp`. `df /tmp` shows the data quota and
how many names are used, so you can watch it fill. The server keeps its host key,
`authorized_keys`, and log in the data directories listed above, not in `/tmp`.

The Vita has no filesystem root, so two names are answered by the server itself rather
than by sceIo: `/` (the device table) and `/etc/os-release`, which `cat`, `ls` and `stat`
all serve. It reports what the firmware API returns, so `VERSION_ID` and `uname -a` can
never disagree. For a device reporting 3.74:

```
$ uname -a
Vita vita 3.74 VitaSDK armv7a
$ cat /etc/os-release
NAME="PlayStation Vita"
VERSION="3.74"
ID=psvita
ID_LIKE=vitasdk
VERSION_ID="3.74"
BUILD_ID="0x03740000"
PRETTY_NAME="PlayStation Vita 3.74"
VITA_MODEL=vita
VITA_SSHD_BUILD="<__DATE__ __TIME__ of the server build>"
HOME_URL="https://www.reddit.com/r/vitahacks"
SUPPORT_URL="https://github.com/pythoninthegrass/vita_ssh"
```

Bare `uname` still prints just `Vita`. The release is the firmware the kernel reports, not
a compiled-in number, so a quoted `uname -a` or os-release block in a bug report is quoting
the device; a spoofed firmware reports its own spoofed value. `/etc` exists only in the
shell: SFTP and `scp` treat `/etc/os-release` as the unknown path it is, and `>` cannot
write to it, so `cat /etc/os-release > /ux0/data/x` works while `echo hi > /etc/os-release`
fails.

`vpk list FILE` prints a package's title ID, whether it is this app and whether that title is installed or running, and its files, without writing anything.
For the server's own title (`ROM000070`), `vpk install FILE` unpacks and
CRC-checks it under `ux0:data/vitasshd-update/server`, and generates its package header.
The system installer cannot replace a running title, so the server installs its bundled
**VitaSSHd Updater** (`ROM000072`), closes the SSH command, launches the updater and exits.
The updater promotes the staged server and relaunches it, including after an installer
failure. Reconnect after the server returns; SSH success means **staged for handoff**,
not that installation has finished. Read `/ux0/data/vitasshd-update/result.txt` for the
installer result (`0x00000000` means success).

Any other title installs directly, with no updater and no handoff: `vpk install FILE` unpacks and CRC-checks it under `ux0:data/vitasshd-update/third`, generates its package header and calls the system installer, which blocks the server, and so every session, until it finishes, so a large package freezes the shell for that long. A title that is running is refused and never closed, since the system installer cannot replace a running title and a running app is not the server's to stop. A title that is already installed is refused unless the command is `vpk install --reinstall FILE` (`-r` for short), which replaces the whole package: files the new package omits are removed, and the server cannot undo a failed system install. Always refused: the updater title (`ROM000072`), any system app (title IDs beginning `NPXS`), a title that is not nine characters of A-Z and 0-9 starting with a letter, and a package whose `eboot.bin` is missing, under 4 KiB or without the SCE magic. Every refusal happens before anything is installed and leaves the staging directory clean.
This file records the last helper run; failures before handoff are reported on SSH
and do not replace that previous result.

This requires a one-time VitaShell install of an updater-capable server build.
The updater VPK is bundled inside the server VPK; it needs no separate manual install.
Staging never uses VitaShell's `ux0:data/pkg` or the credentials in `ux0:data/home/.ssh`.
A staging failure leaves the installed server unchanged. Promotion is a system operation:
there is no app-managed rollback, and hardware tests show that files omitted from the
new package are removed from the app directory. Keep persistent files in the data
directory and retain a VPK for VitaShell recovery.
After the updater has exited, `/ux0/data/vitasshd-update` can be removed to reclaim staging
space; subsequent installs also replace the previous stage. Do not delete it during a handoff.
The server and updater are built UNSAFE for system installation and app launch.

`reboot now` resets the device, `reboot +90` resets in ninety seconds and `reboot cancel` aborts a pending scheduled reset. `shutdown -r now`, `shutdown -r +90` and `shutdown -c` are the same three things under the Linux spelling — a frontend over the same code, the same shape as `wget` over the `curl` engine — so the two verbs cannot disagree about what a reset does. A delay is capped at 3600 s, which is as far out as a schedule held in RAM is worth trusting.

**Bare `reboot` and bare `shutdown` do nothing** and print a usage line, which is a deliberate divergence from Linux: there, `reboot` alone reboots because root is the gate, and here the ssh login *is* the authentication, so the command line is the only friction between a mistyped line and a reset. There is no "are you sure?" prompt to wait for either — a builtin never blocks on a keystroke — so `ssh host "reboot now"` over a socket with no tty works and exits 0, the way `sudo reboot` does.

The reset comes from the server's poll loop, never from the command itself: `reboot` records the intent and returns, and the loop calls the reset only after every session has received its output, its exit status 0 and a clean channel close, or after a five-second flush grace for a client that never answers. That ordering is what makes `ssh host "reboot now"` exit 0 instead of 255. Every connected session is warned — at schedule time, and again five seconds out — and scheduling reports how many sessions are connected, because all of them go down with it. **Nothing restarts the server after a reset:** it is an app, not a system service, so someone has to press the VitaSSHd icon on the device. `sshd.log` gets the request, the peer that asked and the words as typed (`shutdown -r +90` and `reboot +90` are different lines to a reader afterwards) before the reset happens, which is the only evidence anyone has if the device does not come back.

`-r` is the only action `shutdown` implements. Anything meaning stop-instead-of-reboot — `-h`, `-P`, `-H`, `-p`, `halt`, `poweroff` — is refused with `there is no power-off on this device; only a reset exists` and never reboots: the public ScePower stub exports no shutdown, and a reset is not the answer to a request to power off. An unimplemented flag is refused by name (`shutdown: --force: not implemented`) rather than quietly dropped, because accepting the line and ignoring its flag is the same lie as `-h` rebooting. Where a flag maps honestly it is mapped: `-t N` is what `+N` already is, and `-k` (warn-only) is what scheduling already does.

Three things stop a `now` reset, each with a message naming what it found, and all three are warnings instead of refusals for `+SECONDS` because the delay is often exactly what resolves them. **A staged update:** `ux0:data/vitasshd-update/ready` exists, so a package is staged and waiting for the updater, and resetting between the stage and the promote leaves state `vpk install` does not describe (staging left over *without* that marker warns rather than refuses, because a completed install keeps it on purpose). **Low battery:** a device that dies mid-boot is the one failure nobody can recover over ssh, and `-f` overrides it in output you can read, never silently. **An in-flight sftp transfer:** an open file handle or reply bytes still queued in any session, because an interrupted write is how a silently short file happens; there is no override, since waiting is the answer and `+90` is how to ask for it. Once the sessions are being closed out, `cancel` is too late and says so. A command that never yields — a builtin walking a tree without `sh_session_yield()` — pushes the reset past the flush grace, because the loop cannot reach the reset until the command returns; the yielding walkers (`du`, `rm -r`, `cp -r`, and `cp` of a large file) stop when the close begins.

A line is one command, or commands joined with `|`, and lines can be chained with `;` (run the next), `&&` (run the next only after status 0) and `||` (run the next only after a nonzero status). Chain operators run left to right with equal precedence, so `a && b || c` is `(a && b) || c`, and they bind looser than `|`, so `a | b && c` is `(a | b) && c`. The line's status is that of the last command that ran; a skipped command leaves it unchanged. Like `|` and `>`, a chain operator must be a separate, unquoted word: `echo a;b` and `"&&"` are just text. A line takes at most 16 commands. A leading or doubled operator, or a trailing `&&` or `||`, prints `sh: syntax error near unexpected token` with the operator and exits 2 without running anything; as in sh, one trailing `;` is accepted and ignored. `exit` in a chain ends the session and nothing after it runs. `exit [N]` reports N to the client, reduced modulo 256 (`ssh host "exit 3"` returns 3, `exit 256` returns 0 and `exit 257` returns 1), and with no N reports the status of the last command that ran in the session, so `ssh host "false; exit"` returns 1. A status that is not plain digits (`exit abc`, `exit -1`) prints `exit: ARG: numeric argument required` and ends the session with status 2. More than one argument prints `exit: too many arguments`, keeps the session and returns 1. Ctrl-D on an empty line reports the last command's status. A pipeline runs its commands one after another, not at the same time: each command's output is held in memory (up to 1 MB, past which the pipeline stops with an error naming the limit) and becomes the next command's stdin, so `ls /ux0 | grep data` works. The `|` must be a separate, unquoted word (`echo a|b` is just text, as is `"|"`), and `exit` or `cd` before the last command of a pipeline has no effect. A command name the shell does not know prints `sh: NAME: command not found` and exits 127; a malformed pipeline (`| cat`, `echo x |`) prints `sh: syntax error near unexpected token `|'` and exits 2. Redirection exists in one form: `>` or `>>` as a separate, unquoted word followed by a file name (`echo hi > /ux0/data/x.txt`), and it redirects stdout only. `echo hi>x` is just text.

Variables are per session and die with it, and a second session never sees them. `NAME=value` on its own line sets one (several may share a line: `A=1 B=2`), `unset NAME...` removes one, `export NAME=value` is the same as assignment (there are no child processes for a value to be exported to, so a bare `export NAME` changes nothing and `export` alone lists like `env`), and `env` and `printenv` report them. A name is up to 32 letters, digits or underscores and does not start with a digit; the table holds 32 variables of up to 256 bytes each, and going past either prints an error naming the limit and leaves the session working. `HOME`, `PWD`, `USER`, `LOGNAME`, `TMPDIR` and anything the client sent (`TERM` and `LANG` from a pty or env request) refuse assignment and `unset` with `NAME: readonly variable`, so a typo cannot move `~`, the SFTP landing directory or the download target. `$?` and `${?}` expand to the exit status of the last command that ran in this session (0 in a fresh one; a syntax error leaves 2 and an unknown command 127; in a pipeline it is the last segment's, and a skipped `&&` or `||` item leaves it alone), so `false ; echo $?` prints 1; a single-quoted `'$?'` stays text. The other special parameters exist with fixed values, since there are no scripts, functions, jobs or options for them to describe: `$$` is the session number (unique among sessions since the server started, so two sessions differ), `$0` is `sh`, `$#` is `0`, and `$1`..`$9`, `${10}` and up, `$@`, `$*`, `$!` and `$-` are unset, so unquoted they leave no word and `"$1"` is an empty one (so is `"$@"`, where sh would give no word at all). There is nothing to set the positional parameters, so there is no `set --` or `shift`. `$NAME` and `${NAME}` expand in any word, including a redirect target, when the command runs, so `X=1 ; echo $X` on one line works and `history` shows what you typed. Quoting follows sh: single quotes and a backslash keep a `$` as text, double quotes expand, and a `$` directly before a quote stays a `$` (`$'x'` is `$x`, not bash's ANSI-C string). An unquoted reference is split into words at `$IFS`, as in sh: with `IFS` unset it is space, tab and newline, runs of which are trimmed and merged (`A="x   y"; cmd $A` passes two arguments), and a custom `IFS` such as `:` splits at each of its characters and keeps an empty field between two of them (`P=a::b` gives `a`, an empty argument, `b`; any space, tab or newline in `IFS` still merges and trims). `IFS=` (empty) turns splitting off, `unset IFS` restores the default, and `IFS` is an ordinary variable otherwise. Only the value is split, never text you typed, a double-quoted `"$X"`, or the value in an assignment (`T=$S` keeps `S` as one string). A value is not scanned for anything else: each field is globbed like any unquoted word, as in sh (`P='/ux0/data/*.txt'; ls $P`; a quoted `"$P"` is not), but it is never an operator or an alias, so `>` is not a redirect, `;` and `|` do not chain and a value naming an alias is not expanded. Globbing a value means `rm $P` with `P="*"` removes every file in the current directory, as in sh; quote it to avoid that. A word that also contains typed quotes (`x"$P"`) is not globbed at all. A value may supply the command word and its arguments (`C="echo hi"; $C`). An unquoted reference to an unset variable, or to one that is empty, contributes no word, while `"$X"` contributes an empty one, which is what keeps `rm $UNSET` from running with a stray argument. Command substitution `$(...)`, arithmetic `$((...))` and braced operators such as `${X:-default}` are refused with `sh: unsupported syntax near "..."` and status 2, a malformed brace (`${`, `${}`, `${A`) with `sh: bad substitution near "..."` and status 2, and backticks are not treated specially. An assignment before a command (`A=1 cmd`) is refused, since there is no per-command environment; set it on its own line. In a pipeline, an assignment, `unset` or `export` before a `|` is undone, as in a subshell.

Aliases are per session and die with it. A new session starts with `l` (`ls -l`), `ll` (`ls -la`), `la` (`ls -a`), `..` (`cd ..`) and `...` (`cd ../..`). `alias` lists them as `alias name='value'`, `alias NAME` shows one, and `alias NAME=VALUE` defines or replaces one (quote a value that holds spaces: `alias g='grep -n'`); `unalias NAME` removes one and `unalias: NAME: not found` exits 1 for a name that was never defined. An alias expands only when it is the command word of a command or of a pipeline segment or chain item: `grep ll f` searches for the word `ll`, an alias on the right of `|` or `;` expands, and `l > out.txt` redirects because expansion comes before redirects are read. As in bash, a value that starts with another alias expands through it (`alias l=ll` makes `l` run `ls -la`), and each alias applies at most once per command, so `alias ls='ls -l'` reaches the builtin `ls`. Unlike bash, a definition that would close a ring (`alias ll=l` after `alias l=ll`) is refused with a message, so a loop can never be defined; bash accepts it and fails when it runs. Bash's rule that an alias ending in a blank also expands the next word is not implemented. A `;`, `&&` or `|` inside a value is an ordinary argument, since the line was split before the alias expanded. An alias wins over a builtin of the same name, and `help NAME` and `which NAME` say so. At most 32 aliases of up to 256 bytes each; `history` shows what you typed, not the expansion.

---

## Building

You need [VitaSDK](https://docs.vitasdk.org) (`brew install vitasdk`) and
[`task`](https://taskfile.dev) (`brew install task`, or `mise use -g task`). Nothing else
has to be installed by hand — `task setup` builds the libraries both apps link:

```bash
task setup   # checks the toolchain, then builds OpenSSL, libssh2 and libssh into $VITASDK (skips when installed)
task build   # configures and builds both apps' SELF + VPK into build/ (skips when nothing changed)
task clean   # remove build/, task's fingerprints, and the staged portlib sources
```

`task build` runs CMake; it builds both apps in one invocation and exits non-zero if either
fails. The outputs are `build/ssh_client_vita.vpk` and `build/ssh_server_vita.vpk`.

`task setup` compiles the `libs/*/VITABUILD` recipes into the SDK, in this order because
both SSH libraries configure against the OpenSSL built there:

| Package | Version | Built for |
| --- | --- | --- |
| OpenSSL | 1.1.1 — [SonicMastr/vita-openssl3](https://github.com/SonicMastr/vita-openssl3), branch `OpenSSL_1_1_1-vita` | both, since the two SSH libraries configure against it |
| libssh2 | 1.11.1 | the client |
| libssh | 0.12.2, with `libs/libssh/vita.patch` applied | the server |

Each package checks for the library it installs and skips itself when the SDK already has
it, so re-running `task setup` after a pull is cheap. After editing a recipe, force just
that one: `task --force setup:openssl`, `setup:libssh2` or `setup:libssh`. Sources stage
under `.task/portlibs` (~160 MB, gitignored); `task clean` removes them and leaves the
libraries already installed in `$VITASDK` alone.

`VITASDK` resolves from `task build VITASDK=<path>`, then `.env`, then
`~/.local/opt/vitasdk`. Run `cp .env.example .env` and set it there for a machine-local
default. Changing the SDK path means a fresh `build/`, because `CMakeCache.txt` pins
absolute toolchain paths.

To compile and link one app while you work on it, build its executable target rather than
asking make for a VPK (the `.self` and `.vpk` targets are stamped files):

```bash
cmake --build build --target ssh_server_vita
```

There are no tests, no lint and no CI. A successful `task build` that produces both VPKs is
the verification.

## Installing

1. Copy the `.vpk` to the Vita — VitaShell, the content manager, whatever you already use.
2. Install it. The two apps have different titleids and can both be installed.
3. Get on WiFi. The server shows the address it thinks it has.
4. Client: add a profile under **Profiles** and connect. Server: launch it and read the
   screen.

Each app ships its own tile. The server's is rendered from the SVG sources in `assets/`
(`assets/sshd-icon0.svg`, `assets/sshd-bg0.svg`) by one command — edit the SVG and run
`assets/render_tiles.sh`, never touch the PNGs:

```
assets/render_tiles.sh          # render from assets/*.svg, then verify every tile
assets/render_tiles.sh --check  # verify only; exits 1 if any tile would be rejected
```

The client's tile PNGs (`sce_sys/`) arrived without their sources; giving them SVG originals is
`TASK-009`.

Every tile PNG has to be an **8-bit palette PNG** — color type 3, bit depth 8, `IHDR,PLTE,IDAT,IEND`
and nothing else — or the Vita's package installer refuses the whole VPK and the install dies with
`0x8010113D`. That is why the render goes through a converter instead of straight out of the
renderer, and why the script reads back what it wrote: a 24-bit TrueColor PNG looks fine to most
tools, and the ancillary chunks (`tEXt` dates, `bKGD`) that image libraries add by default are
rejected too. To check a suspect tile by hand:

```
file sce_sys_sshd/icon0.png    # must say: 8-bit colormap, non-interlaced
```

`8-bit/color RGB` or `8-bit/color RGBA` means the installer will reject it. `magick identify`
cannot tell you this — it quotes 8-bit depth per channel for a 24-bit image and calls both
files `Palette`, which is how a TrueColor tile got shipped in the first place. Beware the same
trap in a render command: `-depth 8` means 8 bits *per channel*, so `PNG24:` output looks correct
and is not. This is the first thing to look at when a VPK will not install.

The converter is `scripts/convert_png.py`, a self-contained uv script (`uv run
scripts/convert_png.py <in.png> --out <out.png>`); `assets/render_tiles.sh` calls it. It quantizes
with Pillow by default and `--quantizer pngquant` opts into that instead — measured against the
24-bit renders, Pillow was 50 to 1000 times closer on the livearea gradient and effectively tied
on the icon, and it needs nothing but uv.

---

## How the tree fits together

```
src/main.c input.c network.c ssh_client.c shell.c text.c menu.c   client (libssh2)
src/sshd.c sshd_session.c sshd_builtins.c sshd_hostkey.c          server (libssh)
src/sh_path.c vita_shims.c
src/network.c                                                      the one shared source
include/                                                           headers for both
libs/*/VITABUILD + taskfiles/setup.yml                             portlib recipes
assets/ sce_sys/ sce_sys_sshd/                                     tiles and livearea
backlog/                                                           the queue
```

Two `add_executable` lists in `CMakeLists.txt`, one per app, and nothing globs: a new `.c`
file has to be added to the right list or no compiler ever sees it. The client never links
libssh and the server never links libssh2. `AGENTS.md` is the working document for the
build quirks that cost someone a day each — the flag shadowing in `vita.cmake`, the VPK
rebuild edge, the Homebrew OpenSSL that leaks into a configure probe and lies about it.

A few of the interesting decisions, while we're here:

- The Vita has no fork or exec, so the server's commands run in-process and the shell owns
  its own cwd per session. Two people logged in cannot move each other's relative paths.
- One vita2d context serves the graphics and the text console: this SDK has no
  `sceDebugScreenInit`, so there is no debug screen to fall back to, and `printf` is not
  how anything reaches the user.
- The IME hands over UTF-16; SSH speaks bytes; the conversion is done on the way in.
- libssh's server and SFTP declarations are compiled out of its public headers unless
  `WITH_SERVER` is defined, which only its own private config does — hence the define on
  the server target.
- The host key is imported into the bind (`SSH_BIND_OPTIONS_IMPORT_KEY`) rather than handed
  over as a path, because libssh re-reading it off storage fails on exactly the devices
  where you need it to work.

---

## Known issues

Client:

- Full-screen programs do not work (`TASK-007`); the terminal implements the CSI sequences
  ordinary output uses and ignores the rest.
- No scroll-region support, so a program that draws its own frame scrolls the whole screen.
- A single command's output is collected in a 16 KB buffer before it is drawn; anything past
  that is dropped without a word. Use the interactive shell for output that big.
- Sessions drop out on a weak radio; reconnecting is manual.

Server:

- SFTP cannot set permissions, owners or file times, and the legacy scp protocol (`scp -O`) is not supported; see "Copying files with sftp and scp" for what that means in practice. There is no statvfs over SFTP.
- The exec, pty, sftp and scp checks match between macOS (OpenSSH 10.6) and Linux (OpenSSH 9.6); Windows clients have not been tried.
- A cross-device `mv` is only as testable as the hardware: the checks pass against a Vita with a USB drive mounted as `uma0`, and `scripts/smoke.sh` skips them on a unit with nothing in the USB port. Plug a drive in before running them.
- A running command cannot be interrupted. The server is one thread, so the keystroke that would stop it arrives on the socket the command is blocking; Ctrl-C at the prompt works, Ctrl-C during a `cp -r` does not. Long recursive walks are bounded by a depth limit instead.
- At most 4 sessions are open at once (a hardware limit). A connection that has not logged in within 30 seconds is dropped, and when all 4 slots are taken a new connection takes the slot of the longest-waiting one that has not logged in. So a client that is slow to authenticate can lose its slot to a newcomer while the table is full, and a fifth connection is refused outright only when all 4 sessions have logged in. A session whose client disconnects is freed right away, even while another session is running a long command.
- The bootstrap password is compared in non-constant time, and it exists to be replaced.
  Use `authorized_keys` for anything you care about.
- If no data directory is writable, the host key lives in memory and every boot introduces
  itself with a new fingerprint. The server works; your `known_hosts` file does not. The
  `host key` line on the Vita's screen says which case you are in — see
  [when your client says the host key has changed](#when-your-client-says-the-host-key-has-changed).

---

## Contributing

The queue is the backlog in [`backlog/`](backlog), and it is the place to look for work
before proposing your own:

```bash
backlog task list                 # grouped by status
backlog task view TASK-006        # one task, with its acceptance criteria
```

Unclaimed, self-contained, and reasonable to start on:

| Task | Work |
| --- | --- |
| `TASK-005.01` | private key authentication in the client |
| `TASK-005.02` | host key verification in the client |
| `TASK-007` | alternate screen and scroll regions, so `top` and `vim` work |
| `TASK-008` | touch selection in the menus and profile list |
| `TASK-009` | SVG sources for the client's tile |
| `TASK-010` | dim the server's screen while it runs (needs the brightness call found first; the public ScePower stub has none) |
| `TASK-011` | a full-screen text editor builtin for the server's shell |

Ground rules, all of them inherited from how this repo is built:

- Read [`AGENTS.md`](AGENTS.md) first. It is the build contract, and several lines in it
  exist because the obvious thing does not work.
- `task` is the entry point; never run `cmake` directly. A successful `task build` producing both VPKs is the only check that runs without a device. [`scripts/smoke.sh`](scripts/smoke.sh) checks a running server over the LAN, [`docs/throughput.md`](docs/throughput.md) has the throughput procedure and baseline, and [`docs/development.md`](docs/development.md) covers installing a build on the Vita and debugging it from the log and crash dumps.
- The two apps keep separate link lists. The client stays a libssh2 client and the server
  stays a libssh server.
- Tile PNGs are generated. Edit the SVG in `assets/` and run `assets/render_tiles.sh`; it verifies
  every committed tile on the way out. The installer rejects anything that is not an 8-bit palette
  PNG (`0x8010113D`), so never write a tile PNG with an image tool directly.
- Want something that is not in the backlog? Open a task for it rather than opening a PR
  that assumes it.

---

## Provenance

VitaSSH is its own project: a standalone repo with its own history, no upstream branch to
keep in step with, and no reason to preserve a mistake because it came from somewhere else.
What it stands on:

- It began as a fork of [VitaSSH](https://github.com/rompelhd/VitaSSH) by rompelhd. The
  client's shape is where that started; the code has since diverged past recognition, and
  upstream is unmaintained.
- Packaging and installation follow the conventions of
  [VitaShell](https://github.com/TheOfficialFloW/VitaShell) by TheOfficialFloW. The server's `vpk install` command follows VitaShell's installer (unpack, write `sce_sys/package/head.bin`, call `scePromoterUtilityPromotePkgWithRif`) and separate-updater handoff pattern. It uses its own staging directory. One file from VitaShell is vendored: `third_party/vitashell/head.bin`, the package-header template, under VitaShell's GPL-3.0 with its license text beside it. The code that fills it in, `src/vpk_head.c`, is this repo's own.
- The OpenSSL Vita port that `task setup` compiles is
  [SonicMastr/vita-openssl3](https://github.com/SonicMastr/vita-openssl3).
- The libraries doing the real work — libssh2, libssh, vita2d, VitaSDK — are listed with
  their versions and license terms under [License](#license). None of them is vendored; the
  recipes that build them into `$VITASDK` are in `libs/`. The only third-party file in the tree
  is the VitaShell template above, in `third_party/`.

## License

The sources written for this repository are released into the public domain under the
[Unlicense](LICENSE.md). Do what you want with them, including selling them, without asking.

That dedication does not cover other people's files, and it relicenses nothing anybody else wrote. The one such file in the tree is `third_party/vitashell/head.bin`, VitaShell's package-header template, which stays under VitaShell's GPL-3.0 (the license text is beside it, with the upstream commit and checksum in `third_party/vitashell/README.md`). The server app embeds that file, so a server VPK carries it: check what GPL-3.0 asks of you before you redistribute one. Both apps also ship statically linked third-party code, which stays under its own terms:

**libssh — LGPL-2.1.** The server app links
[libssh](https://www.libssh.org) 0.12.2 statically (copyright Aris Adamantiadis and the libssh
team), under the GNU Lesser General Public License, version 2.1 or any later version. It is not
vendored here: `task setup` fetches it from libssh.org and builds it with
[`libs/libssh/VITABUILD`](libs/libssh/VITABUILD) plus
[`libs/libssh/vita.patch`](libs/libssh/vita.patch), so the exact recipe for the copy in your VPK
is in this repo. That is also what makes the LGPL's relinking condition practical rather than
theoretical — take the sources here, build a modified libssh against the same recipe, and relink
the app. Reverse engineering for the purpose of debugging such modifications is permitted under
LGPL-2.1 §6. The license text is at
<https://www.gnu.org/licenses/old-licenses/lgpl-2.1.html>; libssh's own sources carry the notice
in their file headers.

The other libraries compiled into the VPKs, for completeness:

| Library | Version | License | In |
| --- | --- | --- | --- |
| [libssh2](https://www.libssh2.org) | 1.11.1 | BSD-3-Clause | client |
| [OpenSSL Vita port](https://github.com/SonicMastr/vita-openssl3) | 1.1.1 | dual OpenSSL / SSLeay | both |
| [vita2d](https://github.com/grapheneSystems/Vita2D) | SDK-provided | see upstream | both |
| [VitaSDK](https://docs.vitasdk.org) toolchain and stubs | — | see upstream | both |
| [VitaShell](https://github.com/TheOfficialFloW/VitaShell) `head.bin` | upstream commit `8120486` | GPL-3.0 | server |

None of them is relicensed by this repo's dedication, and nothing above is legal advice — if you
redistribute a VPK, carry the license texts of the libraries inside it.

---

> Experimental. Proof of concept. Vita homebrew.

This software is provided *as-is*, for educational and experimental purposes. Use it
responsibly, on machines you are allowed to touch, and in compliance with applicable laws
and terms of service.
