# Survival frame timing on macOS

Measured at native 3440×1440 with four reported processors, no software cap and Metal display synchronization on. All runs used a local copy of the same Survival world with Steam Cloud writes off. These are live play sessions with different routes, camera movements and cache state. They are useful for identifying stalls. A difference in average FPS cannot be attributed entirely to one change.

## What changed

The host used to call `[current_cursor set]` on every mouse movement, even when the cursor was already correct. In a 2,076-frame stretch with frequent movement, 41 of 42 game intervals over 18 ms spent more than 5 ms inside those calls. The largest total for one frame was 41.38 ms. No measured shader or pipeline call occurred during this stretch.

A first attempt reapplied the hidden cursor every quarter second. An individual refresh still took up to 17.55 ms during that test. It also left visible inventory cursors untouched. In a separate 891-frame inventory sample, all 45 long game intervals spent more than 5 ms resetting the cursor.

The final change skips an unchanged cursor in the interior of the active, focused game window. Cursor changes and edge recovery still run. In the first 10,000 intervals after loading, no mouse-movement handler needed to reset the cursor. Normal show and hide requests still ran.

| Live sample | Game intervals | Game intervals over 18 ms | Display FPS | Display median | Display p99 | Display gaps of 26.55 ms |
|---|---:|---:|---:|---:|---:|---:|
| Before, first two passes | 3,571 | 12 | 109.3 | 9.01 ms | 14.51 ms | 5 |
| After, equal frame count | 3,571 | 0 | 126.1 | 7.49 ms | 13.07 ms | 2 |
| After, longer sample including those frames | 10,000 | 3 | 124.9 | 7.52 ms | 13.37 ms | 10 |

The longer sample contained 9,998 complete display intervals. Game and display samples use independent timestamps. The display count includes only intervals fully inside the selected game time range. There were 32 display intervals over 18 ms.

## Two remaining patterns

**Metal render pipeline creation.** The game loaded 4,232 cached shader records at startup. In the longer sample the bridge still loaded 72 Metal libraries from data and made 84 render pipeline creation calls. There were no observed game HLSL compilation or Metal source library calls in this sample. Synchronous pipeline creation can include driver work and cache lookups.

| Time from sample start | Render pipeline creation | Delay from last call returning to next Metal present encoding | Display interval |
|---|---:|---:|---:|
| 45.77 s | 40.30 ms | 1.33 ms | 35.88 ms |
| 52.12 s | 30.83 and 42.97 ms, overlapping | 0.86 ms | 40.81 ms |

The game thread spent 32.35 and 36.45 ms inside Present in the corresponding long intervals. The timing strongly implicates pipeline creation in these two stalls. It cannot establish which part of the driver took the time or whether a particular shader was compiled from scratch. The older 90 FPS run lacked per-call tracing, so its improvement over time cannot be assigned to shader warm-up. A third display interval above 30 ms had no overlapping pipeline call.

**Repeated 26.55 ms display intervals.** All ten precise repeats in the longer sample were 26.551–26.552 ms. None overlapped a recorded shader or pipeline call or had one in the preceding 33 ms. The presenting command buffer finished a median 20.80 ms before display. In every case the following drawable's command buffer also finished before the stalled frame appeared. The next presentation interval was 5.719 ms in all ten cases. The game's conditional 40 FPS wait was inactive throughout the sample.

The delay is on the presentation side. macOS reported a 5.7155–20.8330 ms variable refresh range for the primary 175 Hz screen. Their sum is close to the measured gap. This suggests adaptive refresh or compositor scheduling. The independent screen timestamp observer did not capture every refresh, so the specific mechanism remains unconfirmed. A fixed-refresh comparison on the same display would help separate these effects. No display settings were changed.

## Three-minute follow-up

Extending the same run through frame 34783 gave 23,000 game intervals and 22,998 complete display intervals. Average throughput was 127.8 FPS. The game p99 was 11.06 ms and the display p99 was 13.22 ms. Seven game intervals and 78 display intervals exceeded 18 ms. There were 17 mouse-movement cursor resets, including one 13.99 ms total in a single frame. The recovery path can therefore still stall.

Of 29 display gaps rounding to 26.55 ms, 28 had no recorded shader or pipeline call during the interval or in the 33 ms beforehand. In those 28 cases the GPU had finished the following drawable as well. The remaining gap coincided with a 29.32 ms pipeline creation call. These observations distinguish the common presentation delay from occasional pipeline stalls that can produce a similar visible gap.

## Repeating the measurement

Run from the repository root. Detailed diagnostics are opt-in and write several megabytes per minute. Use short sessions. Exit through the game menu before switching builds.

```sh
python3 -B launch.py --diagnose
python3 -B timing/diagnose.py --start 11784 --end 21783
```

Select the frame numbers for the session being measured. The example uses the longer sample above. The shorter samples used 16810–20380 before and 11784–15354 after the change. The additional baseline movement and intermediate inventory samples used 21925–24000 and 3820–4710 in their respective logs. Logs rotate locally. The repository excludes game files, save files and raw logs.

- Game intervals span consecutive calls to Present on the game thread. Phase durations cover elapsed time and can include nested work. Thread CPU time, timed waits and cursor time overlap the phases. Do not add them together.
- Display intervals come from Metal drawable presentation timestamps. GPU timings cover only the command buffer that presents the drawable. The bridge timestamp is the point when Metal presentation is encoded.
- The analyzer joins events on a common monotonic clock. It reports strict overlap and a separate 33 ms lookback to allow for queued work. This does not measure earlier DXMT translation, disk cache maintenance or arbitrary asynchronous driver activity.
- Percentiles use nearest ranks across the selected intervals. The older 480-interval summary tool reports medians of window statistics. Those two aggregation methods can give different results.
