<div align="center">

<img src="data/icon.svg" alt="" width="96">

# Waldrich Logs

**What your computer and its services say, and what went wrong. For KDE Plasma 6, in dark and light glass.**

![KDE Plasma 6](https://img.shields.io/badge/KDE_Plasma-6-1D99F3?logo=kde&logoColor=white)
![Qt 6](https://img.shields.io/badge/Qt-6-41CD52?logo=qt&logoColor=white)
[![GPL-3.0-or-later](https://img.shields.io/badge/license-GPL--3.0--or--later-green)](LICENSE)

<img src="docs/dark.webp" alt="The log with the lines of a backup that failed, and all the fields of the line that says why, in dark glass" width="860">
<img src="docs/light.webp" alt="The same log with the list of the boots to choose from, in light glass" width="860">

</div>

Made to sit next to [Vitro](https://github.com/jvwaldrich0/vitro). It works with any Plasma theme, and follows your colors and accent. The server in the pictures is invented.

- **Every service in a list**, of the system and your own, and the kernel. The ones that failed are at the top. Those that get a new name each time, like `systemd-coredump@…`, are one.
- **[Told when a service fails](#when-a-service-fails)**: one click opens its log.
- **Type to search** the messages. Choose the severity, the time and the boot.
- **Live**: new lines come at the bottom. Scroll up, and what you read stays where it is.
- **Millions of lines** open at once and scroll smoothly. Only what is near the screen is in memory.
- **Everything about a line**: all of its fields, its service, and what happened around it.
- **Export** what you chose, as text or as JSON.
- **It only reads.** There is nothing in it that deletes, cleans or changes a log.
- **Any width**: a narrow window has everything too.

## When a service fails

A small service of your user, `waldrich-logsd`, hears from systemd when a service of the system or of yours fails. It reads no log and asks nothing in between: it only wakes up, for a moment, when systemd says that something started, stopped or failed.

- **One notice for each service.** While it goes on failing and starting again, there is no other: only after an hour without a failure.
- Several that fail together are in one notice, and there is at most one a minute.
- What had failed before you signed in is in the list, without a notice.
- *Preferences* turns the notices off.

They are usual desktop notifications, so they need nothing else. With [Waldrich Island](https://github.com/jvwaldrich0/waldrich-island), they show there.

## Who may read the log

Members of the groups `systemd-journal`, `wheel` or `adm` can usually read the log of the system. When you can't, the app says that what you see isn't all of it, and how an administrator can change that. It doesn't ask for a password and doesn't run as root.

It also says when files of the log were cut short or can't be opened, and shows what can still be read.

## Text that nobody checked

Any program can write anything in the log. Here a line is always plain text: codes for the terminal, invisible characters and those that turn the direction of the text become visible signs, no address is a link, and nothing is opened or run. An exported text file is as harmless. The JSON is the same as that of `journalctl -o json`, with everything as it was written.

## How fast, how light

Measured in a virtual screen without a graphics card:

| | 1,700 lines | 1,000,000 lines |
|---|---|---|
| From the start to the lines on the screen | 0.12 to 0.18 s | 0.14 to 0.15 s |
| The window | 52 MB | 74 MB, 85 MB after scrolling through it |
| At rest, following | 0%, doesn't wake up once in 15 seconds | the same |
| Search all of it | | 0.8 s (`journalctl -g`: 1.0 s) |
| Scrolling | | 63 frames a second |

The service takes 2 MB, and doesn't wake up once in 20 seconds in which no service starts or stops. Memory is PSS, where what is shared with other programs is divided among them.

## Not here

Searching with regular expressions, choosing several lines, logs of other computers over the network and namespaces of the journal, units that aren't services in the list (their lines are in *Everything*), the explanations of the systemd catalog, silencing a single service, following the next one of a service that gets a new name each time (`F5` brings it), log files that aren't of systemd, and anything that changes the log. `journalctl`, KSystemLog and GNOME Logs have some of these.

## Install

You need systemd, Qt 6.9 or later, KConfig 6, KWindowSystem 6, CMake and a C++20 compiler. On Arch Linux:

```sh
sudo pacman -S --needed base-devel git cmake qt6-declarative qt6-svg qt6-tools kconfig kwindowsystem
git clone https://github.com/jvwaldrich0/waldrich-logs
cd waldrich-logs
./install.sh
```

It installs for your user only, in `~/.local`, and starts the service. It doesn't become the default app for anything. `./install.sh --remove` takes it out.

```sh
waldrich-logs --unit nginx              # the log of a service
waldrich-logs --user-unit photo-sync    # of one of yours
waldrich-logs -D /mnt/var/log/journal   # the journal in another folder
systemctl --user status waldrich-logs   # is the service running
```

## Keyboard

| Keys | |
|---|---|
| Typing, or `Ctrl+F` | Search the messages |
| `Ctrl+K` | Find a service |
| Arrows, `Page Up`, `Page Down` | Go through the lines |
| `Enter` | Everything about the line |
| `Home`, `End` | The oldest, the newest |
| `Ctrl+L` | Go to the newest and follow |
| `Ctrl+C`, `Ctrl+Shift+C` | Copy the line, all of its fields |
| `Ctrl+G`, `Ctrl+T`, `Ctrl+B` | Severity, time, boot |
| `Ctrl+0` | Without these choices |
| `Ctrl+1`, `Ctrl+2` | Everything, kernel |
| `Ctrl+S` | Export |
| `F5` | Read again |
| `Ctrl+,` | Preferences |
| `Escape` | Stop the search, close |
| `Ctrl+W`, `Ctrl+Q` | Close the window; the service goes on |

## Status

Early, and developed on one machine: Arch Linux, Plasma 6.7, Qt 6.12, systemd 262.

- The tests make journals with invented lines and compare every filter, in both directions, with what `journalctl` gives. They cover new lines, rotation, files that are cut while they are read, damaged and locked files, and hostile text. They pass in three locales, and with the address and undefined behaviour checks of the compiler.
- The notices are tested with an imitation of systemd and of the desktop, on buses of their own. They were also tried with a real systemd in a virtual machine: a service in a loop of failures, crashes, timeouts, services of the person, and systemd starting itself again.
- Tested on X11 and on Wayland (KWin), in virtual screens.
- Not tried: a real graphics card, a screen reader, big-endian or very old journals.

The interface is in English, Portuguese and Spanish; the languages are in `i18n/`. To run the tests: `cmake --build build --target tst_journal tst_lines tst_watch tst_window && ctest --test-dir build`. They need `systemd-journal-remote`, which is part of systemd on Arch Linux, in a version with `--max-file-size`, show nothing, and don't read the log of the computer.

## License

[GPL-3.0-or-later](LICENSE). See [AUTHORS](AUTHORS).
