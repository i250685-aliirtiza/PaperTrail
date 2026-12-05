# PaperTrail

**PaperTrail - A Collaborative Document Explorer with Version Control**

- Course: CS2001 Data Structures, FAST NUCES Islamabad, Fall 2026
- Language: C++
- Application: Single-process, single-threaded, in-memory console program
- Team: Ali Irtiza, Abdul Rehman, Abdullah Khalil

## Purpose

PaperTrail is a collaborative document explorer with version control. The application is implemented as a C++17 console program with manually managed custom data structures.

## Build and run

Use a separate build directory so generated files remain outside the source tree.

```text
cmake -S . -B build
cmake --build build --config Release
build/papertrail tests/abdullah/workspace_demo.txt
```

On Windows, run `build\Release\papertrail.exe` after a Visual Studio or multi-config build. The executable accepts no argument for interactive mode or one script path for script execution.

The focused checks can be built and run with `cmake --build build --target workspace_checks graph_checks`, followed by `build/workspace_checks` and `build/graph_checks` on single-config generators.

## Module ownership

- Ali Irtiza: Version Control Engine and shared ring queue
- Abdul Rehman: Search & Analysis Engine and shared hash map/exact sets
- Abdullah Khalil: Workspace & Document Engine, shared dynamic array/stable sort/stack
- Joint: Shared identity contracts, memory tracker, integration and testing

The official instructor project statement governs requirements.
