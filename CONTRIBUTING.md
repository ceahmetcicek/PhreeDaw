# Contributing to PhreeDaw

PhreeDaw is an open source, Windows-only digital audio workstation licensed under the GNU Affero General Public License v3 (AGPLv3).

---

## Build and Test

### Toolchain
- Windows 10/11 x64
- Visual Studio 2022+ (VS 18 2026 or VS 17 2022) with C++ desktop workload
- CMake ≥ 3.28
- Git (JUCE 8.0.9 is fetched automatically via CMake FetchContent)

### Build Commands
```powershell
cmake -S . -B build -G "Visual Studio 18 2026" -A x64
cmake --build build --config Release
```
*(If on Visual Studio 2022, use `-G "Visual Studio 17 2022"`.)*

### Test Command
```powershell
ctest --test-dir build -C Release --output-on-failure
```

---

## Hard Rules — Do Not Violate, Do Not "Improve"

These rules are strict architectural invariants:

1. **Audio thread:** no heap allocation, no locks, no mutexes, no `std::shared_ptr` copies,
   no syscalls, no file I/O, no logging, no exceptions, no `std::function` allocation.
   Everything is preallocated at prepare time.
2. **Thread communication:** lock-free SPSC queues only. UI → audio and audio → UI.
3. **Sample-accurate scheduling:** the process block is split at every event boundary.
   Never quantize an event to block start.
4. **PDC:** any node reporting latency must propagate through the graph and be compensated
   at every summing point and at the record path.
5. **One clip model:** `Clip { contentRef, placement, loop }`.
   Every view reads this one type. If you find yourself adding
   a second clip type, stop and ask.
6. **Undo:** every model mutation goes through a command. No direct field writes from UI.
7. **Denormals:** flush-to-zero in every DSP process block.
8. **No speculative abstraction.** If it is used once, it is not an interface.

Violating 1–4 is a correctness bug, not a style issue.

---

## Architectural Decision Records (ADRs)

Any architectural change or decision that is difficult or expensive to reverse requires an ADR under `docs/adr/NNNN-title.md`. Existing ADRs are immutable historical records; new decisions take the next sequential number.

---

## License

All contributions to PhreeDaw must be compatible with the **AGPLv3** license. No dependencies that are incompatible with AGPLv3 (such as the proprietary ASIO SDK in the main build) may be introduced.
