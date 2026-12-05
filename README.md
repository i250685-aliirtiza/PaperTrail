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

## Submission verification (Linux / GCC)

From the extracted project root, compile the application directly and run the instructor's first full script:

```sh
g++ -std=c++17 -Wall -Wextra -pedantic -O2 $(find src -name '*.cpp' | sort) -o papertrail
./papertrail script.txt
```

`script.txt` reproduces the first full script example (food/menu.txt). Tests with separate entry points are isolated under `tests/`; do not compile them into the main application. `tests/bloom_experiment.txt` reproduces the report measurements. `tests/integration_walkthrough.txt` exercises the team's extended walkthrough. See the report for observed test results and remaining limitations.

## Reviewed build

See the revision addendum in report.pdf for changes, verification results, and remaining limitations.
