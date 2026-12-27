<p align="center"><img src="docs/logo.svg" alt="Retriobox logo" width="200"></p>

# retriobox-wiiu

A small Wii U homebrew app that lets another computer control the console over
the network: list what is installed, install or uninstall games, start a game,
or go back to the Wii U Menu. Nobody has to touch the GamePad.

It was written for Retriobox, a system that starts games on a room full of
consoles from a web page. This page calls that controlling computer **the
brain**, but any program that can speak FTP, wiiload and UDP can take its place.

The app does one job per run. The brain sends it to the console each time, so
nothing is installed there and nothing stays running. It draws nothing on
screen.

**Status:** version 0.3.2. `list`, `dryrun`, `install`, `uninstall`, `launch`
and `menu` have all run on a real console. `shutdown` does not switch the
console off (see [Jobs](#jobs)).

> **Use at your own risk.** `install` switches off some of the console's
> signature checks in memory while it works, and puts them back afterwards.
> `uninstall` deletes the titles you name. Only install software you have the
> right to use. No games or keys are included here.

## What you need

- A Wii U running [Aroma](https://aroma.foryour.cafe/) with the **wiiload**
  plugin (TCP port 4299) and the **FTPiiU** plugin (port 21).
- A USB drive formatted by the Wii U, for `install`. Games only ever go to USB.
- Docker, to build the app.
- **Auto Power-Down set to off** in System Settings → Power Settings. The app
  holds it off while installing, but not while you are uploading files.

## Build

```sh
./build.sh                              # writes retriobox-wiiu.rpx
make -C tests && ./tests/test_host      # tests; need only a C compiler
```

The build images are pinned by digest in the `Dockerfile`. They are amd64 only,
so on an Apple Silicon Mac they run under emulation.

The tests cover the parts that need no console: the command parser, the folder
rules, the order of work, the patch marker and the status format. Everything
else is only checked on a real Wii U.

## Try it

List the installed titles. Replace `WIIU` with the console's address and
`192.0.2.20` with your computer's.

1. Write `command.json`:

   ```json
   {"id": "test-1", "op": "list", "report": "192.0.2.20:4406"}
   ```

2. In a second terminal, listen for the answer: `nc -u -l 4406`
   (some versions of netcat want `nc -u -l -p 4406`).

3. With the console at the Wii U Menu, upload the command, then send the app:

   ```sh
   curl --ftp-create-dirs -T command.json \
     ftp://WIIU/fs/vol/external01/install/.retrobox/command.json
   WIILOAD=tcp:WIIU wiiload retriobox-wiiu.rpx
   ```

The listener shows a `running` status, the final status three times, and then
an `exited` event. Use a new `id` for every job.

### Three things that freeze the console

- **Do not use FTP while the app is running.** Reading the SD card over FTP
  during a run left the Wii U Menu frozen, with no network. This is why the app
  reports over UDP. Wait for `exited` before using FTP again.
- **Do not send the app too soon after power-on.** The wiiload port answers
  before the Wii U Menu is ready. Sending 22–23 seconds after the power button
  was pressed failed; about 30 seconds worked. Retriobox waits 35.
- **Do not test port 4299 by connecting and closing.** The plugin then loops
  until the Wii U Menu restarts.

## Jobs

| `op` | What it does |
|---|---|
| `list` | Lists every title on USB with its version, plus free space on USB and SD |
| `dryrun` | Checks each folder waiting in `sd:/install/`; installs nothing |
| `install` | Installs those folders to USB |
| `uninstall` | Removes the titles named in `titles` from USB; saves are kept |
| `launch` | Starts the first title in `titles` |
| `menu` | Returns to the Wii U Menu |
| `shutdown` | Asks the system to shut down. **The console stays on**, showing a white Wii U page until its power button is pressed |

After `launch` the console goes to the game. After every other job except
`shutdown`, and after a failure, it goes to the Wii U Menu.

### Folders to install

Put each title in its own folder in `sd:/install/`, in NUS format
(`title.tmd`, `title.tik` and the `.app` files). Name it
`NNN-<TITLEID>-<base|update|dlc>`, for example `001-0005000010180600-base`:

- `NNN` is a three-digit number that sets the order.
- The title ID is 16 uppercase hex digits. It must start `00050000` for a base
  game, `0005000E` for an update and `0005000C` for DLC.

A folder whose name and contents disagree is reported as failed. Folders with
any other name are ignored. If a base game fails, its update and DLC are
skipped. The app never deletes these folders, so clear them yourself.

## Command file

`sd:/install/.retrobox/command.json`:

```json
{"id": "job-42", "op": "launch", "titles": ["0005000010180600"],
 "report": "192.0.2.20:4406", "stop_port": 4407}
```

| Field | Meaning |
|---|---|
| `id` | Required. Any text under 64 bytes; it comes back in every answer |
| `op` | Required. A job from the table above |
| `titles` | Title IDs, 16 **uppercase** hex digits. Required for `launch` and `uninstall` |
| `report` | IPv4 address and port to send answers to. Without it, the only answer is `status.json` |
| `stop_port` | UDP port the app listens on for a stop request. Default 4407 |

The app deletes the command before it writes its final status. A bad command
fails with the reason. A missing one fails too, unless a finished `status.json`
is already there: that is then left alone.

The folder is spelled `.retrobox`, without the second "i". That is an older
spelling, kept because existing controllers write there.

## Answers

Each status is written to `sd:/install/.retrobox/status.json` and sent to
`report` as one UDP message. A final status is sent three times, because UDP can
lose messages.

```json
{"id": "job-42", "op": "launch", "state": "done", "error": "",
 "app": "retriobox-wiiu 0.3.2",
 "titles": [{"title": "0005000010180600", "dir": "", "result": "ok",
             "code": 0, "version": 0, "error": ""}],
 "progress": null, "installed": null, "usb_free": null, "sd_free": null}
```

| Field | Meaning |
|---|---|
| `state` | `running`, `done` or `failed` |
| `error` | Why the job failed. On a `done` status, empty or a note |
| `titles` | One result per finished title: `ok`, `failed`, `skipped`, `missing` or `would_install`. `code` is the Wii U's own error code |
| `progress` | During an install: the folder (`dir`) and the bytes `done` and `total` |
| `installed` | For `list`: each title and its version |
| `usb_free`, `sd_free` | Free bytes, or `null` if not read |

A status over 60,000 bytes is sent without `installed` and with `"file": true`.
Read `status.json` for the full list once the app has exited.

There are two more messages:

- `{"id": "...", "event": "alive"}`, about once a second while the app is
  waiting and has no new status to send.
- `{"id": "...", "event": "exited"}`, once, as the app ends. FTP is safe again.

**To stop an install**, send `{"id": "job-42", "stop": true}` over UDP to the
console's `stop_port`. The app finishes the title it is on, then stops. A stop
sent before the app has started is lost, so send it again once you hear from it.

Debug logs are broadcast on UDP port 4405.

## The signature patches

`install` changes six words of the running system so that it accepts the
titles. This lasts only for the install and is only in memory: a power cycle
always clears it.

The original values are saved to `sd:/install/.retrobox/patched` before the
first change. If a run dies partway, the next run restores them. If they cannot
be restored, `install` refuses to run: power-cycle the Wii U, then delete that
file.

## Licence and credits

MIT, see [LICENSE](LICENSE). The app uses:

- [wut](https://github.com/devkitPro/wut) (Zlib)
- [libmocha](https://github.com/wiiu-env/libmocha) (LGPL-3.0, linked statically)
- [cJSON](https://github.com/DaveGamble/cJSON) 1.7.19 (MIT, unmodified, in
  `src/vendor/`)

[NUSspli](https://github.com/V10lator/NUSspli) (GPL-3.0) was read as a reference
for the order of the install calls and for the patch addresses and values. No
code was copied from it.
