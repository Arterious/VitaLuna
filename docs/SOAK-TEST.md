# Soak test

Checks that VitaLuna stays stable over a long session: memory does not creep up, frame pacing holds and audio keeps up. It needs real hardware; nothing here can be simulated on the host.

## What the app logs

While streaming, `log.txt` gets one `Soak` line at the start and then every 5 minutes:

```
Soak t=35.0min heap=21480KiB free user=48212KiB cdram=61440KiB phycont=9216KiB decode-fps=59.8 present-fps=59.7 dropped=3 underruns=0 rtt=31ms
```

* `heap` is memory in use by the app's own allocator.
* `free user`, `cdram` and `phycont` are free system memory. The video decoder and textures use CDRAM and physically contiguous memory.
* `decode-fps`, `present-fps`, `dropped` and `underruns` cover the last interval only.
* `rtt` is the latest round trip time to Luna.

When the session ends you get a `Soak summary` line with total heap change and growth per hour measured after the first 5 minutes. Growth above 4 MiB per hour is marked `POSSIBLE LEAK`.

## Procedure

1. Charge the Vita or keep it plugged in, and sit in your usual play spot.
2. Start a game you can leave running or play continuously. A game with an idle timeout will end the session early. Note which game you used.
3. Play for at least 60 minutes. 90 minutes is better.
4. Quit from the in-game menu (Start + Select, then Quit game), so the summary line is written.
5. Launch and quit a game five more times in a row, so repeated start and stop is covered.
6. Copy `ux0:data/VitaLuna/log.txt` off the Vita.

## Reading the result

**Pass:**

* No `POSSIBLE LEAK` in the summary.
* `free cdram` and `free phycont` are the same at each launch of step 5. If they shrink each time, video memory is not being released.
* `decode-fps` and `present-fps` stay within a few frames of your target for the whole session.
* `underruns` stays near 0.

**Worth investigating:**

* `heap` rising steadily after the first 10 minutes.
* `present-fps` dropping later in the session while `decode-fps` holds, which points to render side drift.
* `rtt` climbing together with drops, which is network, not the app.

If anything looks off, open an issue and attach the log (read it first).
