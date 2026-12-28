# 3D_E-1807 resolution and upscaling — review loop log

Written by `review-contract`, one row per loop, oldest first.

## Cold-eyes loop log

| Loop | Date | Lanes | Q1 | Q2 | Q3 | Q4 | Outcome |
|---|---|---|---|---|---|---|---|
| 1 | 2026-12-28 | 2 | 2 | 8 | 8 | 0 | 18 findings, 18 verified and fixed, 0 dismissed: 4 found while building the packet, 14 by the lanes, 2 of them by both. Both lanes held every question, one on Sonnet and one on Opus. Main changes: what runs at equal sizes and when the output exceeds the window, one-step enlarging, which step sharpens, `antiAlias` under a temporal method, `effectiveDisplay` and `chosenScale` as the one source for both pages, FSR 2 needing OpenGL 4.6 and C++ code. Open questions resolved clean: SGSR 2 reads no still-camera value in its two-pass form; the 0.25 load clamp only bites above 3840x2160. Speed and picture quality cannot be run here and were judged for consistency only. |
| 2 | 2026-12-28 | 2 | 0 | 2 | 1 | 0 | 3 findings, 3 verified and fixed, 0 dismissed; no lane has read these three fixes. Both lanes held every question, one on Sonnet and one on Opus. Fixed: the exact value each quality level writes, a floor of 0.25 for the chosen scale (loop 1 had passed this over), and a one-run flag that could reach the settings file. Calm cap at 2 loops: 1 of the 3 sat on text an earlier loop of this run added. The document was new, so a share against the change carries no information. Open questions resolved clean: `--stills` runs through `VisualTestRunner`; `frameledger compare` has `--override FIELD=REASON`; the frame-log header can be rewritten after opening; SGSR 2 motion can be encoded for every on-screen pixel. |
