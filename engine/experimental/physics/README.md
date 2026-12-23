# `engine/experimental/physics/`

Nothing is here now. The directory is for physics code that compiles and passes its tests but has no production caller, so that its path says so.

- **Production code must not `#include "experimental/physics/..."`.** Tests may.
- To bring code into production: give it a real caller, move it to `engine/physics/` (its includes and `engine/CMakeLists.txt` with it), and add a test that runs it through the engine.
