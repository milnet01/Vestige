# Agent notes

Per-agent settings for this project. Each shared agent under
`~/.claude/agents/` reads only its own section here.

## fixer

- **Modes:** Workspace: shared tree. Commit: no. Build: yes. The caller
  reads the diff, runs a review lane, and commits with the roadmap notes.
- **Never edit** `ROADMAP.md` or `CHANGELOG.md`, and delete no file
  unless the brief names it.
- **Build:** `cc-job start <unique-name> -- quiet-machine run "<reason>" -- cmake --build build --target vestige_tests -j6`,
  then `cc-job wait <unique-name>`. `build/` is a Debug ASan tree that
  other lanes share: before each build, wait until `cc-job status` shows
  no other lane's build running. A script of several steps run this way
  calls `quiet-machine tasks <how many>` first and
  `quiet-machine tasks +1` after each step.
- **Tests:** `LIBGL_ALWAYS_SOFTWARE=1 ./build/bin/vestige_tests --gtest_filter='<suites>'`
  is the software renderer GitHub CI uses. Read the `[  PASSED  ]` line,
  not the exit status: a GL subset ends with a known driver leak report.
- **Red runs:** a file swapped in or restored for a red run needs a fresh
  mtime (`touch`), or ninja keeps the stale object.
- **Running the app:** set `ALSOFT_DRIVERS=null` (a hidden display hides
  the picture, not the sound) and point `XDG_CONFIG_HOME`,
  `XDG_STATE_HOME`, `XDG_DATA_HOME` and `XDG_CACHE_HOME` at your scratch
  folder, or the run plays on the user's speakers and rewrites their
  settings.
- **Scratch:** only under `/mnt/Emulators/.claude/Scratchpad/Vestige/<your-subfolder>/`,
  never `/tmp`.
