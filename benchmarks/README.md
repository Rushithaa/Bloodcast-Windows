# Compare two builds on a Mac

`make benchmark` measures how fast two commits open and search, and how much memory they take, without showing a window. It builds and runs both, so give it only commits you trust.

```sh
make benchmark > noise.json
make benchmark BENCH_BASE=main BENCH_CANDIDATE=HEAD > comparison.json
python3 benchmarks/check.py < comparison.json
```

The first line compares HEAD with itself and shows how much the numbers vary. `delta` in the report is the candidate minus the base.

It needs Python 3.9, Blood on the path and a Mac you are logged in to. Only commits are measured, so commit your changes first. `BENCH_ROUNDS=16` runs more rounds than the usual 10. It has to be even.

- `launch_ms`: from the start to the first picture.
- `open_*` and `search_*`: one opening or one search with its picture, in milliseconds. The median of 100, and the 95th.
- `search_first_ms`: the median of the ten queries when each is typed for the first time and its icons have to be made.
- `open_alone_ms`: an opening after a pause, as a person has it. The processor has slept and its caches are empty, so it takes longer than one in a row of 100.
- `round_mcycles`: what one opening and one search cost the processor, in millions of cycles. It is the number to compare: macOS runs the processor at 1.2 to 3.2 GHz as it likes, so the same program takes half as long in one round as in the next.
- `clock_ghz`: how fast it ran. `slow_rounds` counts those below 2.4 GHz on each side, and `check.py` says when they are not alike.
- `idle_cpu_pct` and `idle_mib`: processor and memory in the first minute after it was hidden.
- `end_mib` and `growth_mib`: memory after the 100 searches, and how much it grew.
- `leaked_kib`: what is lost for good after the 100 openings, as `leaks` counts it.
- `rest_mib` and `rest_open_ms`: after a minute out of sight Bloodcast starts itself anew without a window. This is what it takes then, which is most of the day, and how long it needs from there to the first picture. Nothing of the menu bar is in it.
- `peak_rss_mib`: the most memory it had, which macOS counts in another way.
- `later_*`: the same at a second start, which finds what the first one kept. All others are from the very first start.

From macOS 26 on, the dark tint under the palette is a layer of the system's, so it is not painted here either (`tint` in the report says `macos`). Reports without that entry painted it, and their times can't be compared with these.

## Finding files

```sh
benchmarks/files.sh ~/Projects report invoice
benchmarks/files.sh --made-up 1000000
```

The first line looks for each word with Bloodcast's own list and with Spotlight, and says how long both took and what each found. The second makes that many empty files in a temporary folder and measures the list alone. It then looks for the words inside the files, twice, since documents are read only the first time. Both also say how long the list took to make and to bring up to date, and how large it is.

`make check` says when `main.blood` has changed so much that `workload.py` no longer fits it.
