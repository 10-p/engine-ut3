# SpeedTreeRT 4.1 (runtime source)

The SpeedTree runtime this engine's tree code (`Engine/Src/SpeedTree*.cpp`) was written against: it reads the tree
data retail's packages hold and gives branch, frond, leaf and billboard geometry and the wind. `include/` is the
SDK's public interface, `src/` its `Source/SourceCode` folder.

**Origin and licence.** Copied from https://github.com/Source-Authors/speedtreesdk (commit `ef7c180`, May 2026),
which publishes "full sources of SpeedTree runtime sdk" 4.1. The source files carry Interactive Data
Visualization's proprietary notice ("supplied under the terms of a license agreement or nondisclosure agreement
with Interactive Data Visualization and may not be copied or disclosed except in accordance with the terms of that
agreement"): this is not open source. It is here on the project owner's instruction, for this local repository.
Whether it may go into anything that is published is a question for the owner to settle before that happens; the
build has `UT3_WITH_SPEEDTREE=OFF` for a build without it (trees are then absent, as they were).

**Build.** `UT3_WITH_SPEEDTREE` (on by default) builds the static library `speedtree` with `FULL_SPEEDTREE_LIB`,
the SDK's own switch for a build that asks for no licence key, and defines `WITH_SPEEDTREE=1` for the engine.
C++17 (the publisher modernised parts of it), Microsoft extensions on, and the C headers the Visual C++ 2005
library used to bring in by itself are force-included (`Thirdparty/CMakeLists.txt`).

**Outside Visual C++** two things are added (`port.h`, force-included, and `msvcrand.c`), without which the trees
come out wrong:

- the library tests `#ifdef BIG_ENDIAN` before swapping the bytes of tree data, and the C libraries of Linux and
  Emscripten define that name on every machine; `port.h` takes it away on a little-endian one;
- trees are grown with the C library's `rand()` among other things, and the game's trees were made with Visual
  C++'s: `rand`, `srand` and `RAND_MAX` are that generator everywhere. The library is also compiled for SSE
  arithmetic on x86, as Visual C++ did, not for the x87.

**Changed against the origin:**

- `src/SpeedTreeRT.h`, `src/SpeedTreeAllocator.h`, `src/SpeedTreeMemory.h` removed: they were copies of the three
  files in `include/`, and both were found.
- `#include` lines with backslashes written with slashes; `"../SpeedTreeMemory.h"` and its like without the `../`.
- `include/SpeedTreeMemory.h`: the allocator template declares its own `pointer`, `reference`, `size_type` and so
  on, and constructs and destroys by itself, instead of taking them from `std::allocator` (not there since C++20,
  and never visible in a dependent base to a conforming compiler).
