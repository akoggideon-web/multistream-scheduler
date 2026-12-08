# Multistream Scheduler for OBS

Schedule your livestreams and go live on several platforms at once, from a dock inside OBS Studio.

- **Multistream** – add YouTube, Facebook, Twitch, Instagram, Kick, TikTok, LinkedIn, X, Vimeo,
  Restream, BoxCast or any custom **RTMP / RTMPS / SRT** server. Each destination has its own
  Go live / Stop button, live timer, bitrate and dropped-frame readout, and reconnects by itself
  if the connection drops.
- **Follow the OBS stream** – tick it on a destination and it goes live whenever you press
  OBS's own *Start Streaming*, and stops when you stop.
- **No extra encoding by default** – destinations reuse the main stream's encoder, so streaming to
  four places costs the same CPU/GPU as streaming to one (you only need the upload bandwidth).
  Switch any destination to **its own encoder** to give it a different bitrate or resolution, or to
  stream it without the main OBS stream.
- **Schedule** – weekly (any days), daily or one-time events. At the start time it switches to your
  start scene, starts the OBS stream plus the destinations you picked, and can record too. At the
  end it switches to your end scene, holds it for a few seconds, then stops everything.
- **Countdown banner** – 10 minutes before an event the dock shows a countdown with
  *Skip this one* and *Start now*. While it's running: *End now* and *Don't auto-end*.
- **Late start** – if OBS is opened up to 15 minutes after an event's start time, it still goes live.
- **Hotkeys** (Settings → Hotkeys): *Go live on all destinations*, *Stop all destinations* –
  works with a Stream Deck or Bitfocus Companion.

---

## Getting the installers (GitHub builds them for you)

1. Create a new **empty** repository on GitHub (e.g. `multistream-scheduler`).
2. Upload this folder to it:
   ```sh
   cd multistream-scheduler
   git init && git add . && git commit -m "Multistream Scheduler 1.0.0"
   git branch -M main
   git remote add origin https://github.com/<you>/multistream-scheduler.git
   git push -u origin main
   ```
3. Open the **Actions** tab. The *Push* workflow builds macOS, Windows and Ubuntu (~10–15 min).
   Each finished run has downloadable artifacts at the bottom of its page.
4. To publish a release with installers attached, push a version tag:
   ```sh
   git tag 1.0.0 && git push origin 1.0.0
   ```

## Installing

**Windows** – unzip and copy the `multistream-scheduler` folder into
`C:\ProgramData\obs-studio\plugins\`. Restart OBS.

**macOS** – run the `.pkg`. It isn't notarised, so the first time: right-click the .pkg → Open, or
allow it in System Settings → Privacy & Security. If OBS doesn't show the plugin, run
`xattr -dr com.apple.quarantine ~/Library/Application\ Support/obs-studio/plugins/multistream-scheduler.plugin`.

Then in OBS: **Docks → Multistream Scheduler**.

## Using it

1. **Destinations → + Add.** Pick the platform (the server URL fills in), paste the stream key.
   Leave *Go live automatically when I press Start Streaming* ticked for the usual "everywhere at
   once" setup. Your main OBS stream (Settings → Stream) is still the first destination, so don't
   add that platform again here.
2. **Schedule → + Schedule.** Name it, pick the days and time, how long it runs, the scenes for the
   start and end, and anything extra to go live on.
3. Leave OBS open. The header shows what's next and when.

### Good to know

- **OBS has to be running** (and the computer awake) for a scheduled stream to start. Set the
  computer not to sleep, and add OBS to your login items if the machine restarts.
- **Upload bandwidth adds up.** Three destinations at 6 Mb/s need about 18 Mb/s of upload.
- **YouTube:** use a reusable stream key. With a scheduled YouTube broadcast, turn on *Auto-start*
  (and *Auto-stop*) so it goes live when the video arrives.
- **Facebook:** turn on *Use a persistent stream key* in Live Producer so the key doesn't change.
- **Instagram, Kick, TikTok, LinkedIn, X** hand out a server URL and key, and some change them for
  every stream. Edit the destination before going live. Instagram and TikTok expect **vertical**
  video, so a 16:9 OBS canvas will appear letterboxed.
- **Shared-encoder** destinations can only be live while the main OBS stream is. *Go live* on one
  while OBS isn't streaming queues it to start with the next *Start Streaming*.
- Settings are saved in OBS's `plugin_config/multistream-scheduler/` folder
  (`destinations.json`, `schedule.json`). Stream keys are stored there in plain text, the same way
  OBS stores its own key.

## Building locally

Same as any plugin from the OBS plugin template (OBS 31 SDK, Qt 6):

```sh
cmake --preset macos     # or windows-x64 / ubuntu-x86_64
cmake --build --preset macos
```

Schedule unit tests (no OBS needed): configure with `-DBUILD_TESTS=ON` and run
`multistream-scheduler-tests`.

## License

GPL-2.0-or-later, like OBS Studio.
