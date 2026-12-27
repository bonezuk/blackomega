# AGENTS.md - rules for all agentic work in this repository

These rules apply to every task, on every machine. A task spec may add rules, but may not
relax these. Keep this file short: it is loaded into every session.

## This machine: AGENTS.local.md

Everything that differs between machines is in AGENTS.local.md at the repository root: the OS,
the CPU, the agent's context window, the build folders, the exact configure / build / test
commands and the optimised-build check. It is not in git; each machine has its own.
opencode loads it automatically (see opencode.json); any other agent must read it now.
If it is missing, stop and ask for it. Never put machine-specific facts in tracked files.

## Task specs and previous tasks

The current task spec and its log sit where the task names them (usually source/<component>/).
Specs, logs and notes of finished tasks are archived in source/docs/<component>/, for example
source/docs/engine/. Read an archived file only when the current task spec tells you to.

## Portability

- The code builds on Windows (MSVC), macOS (Clang) and Linux (GCC). Nothing may be specific
  to one of them without a fallback for the others: no compiler builtins or __attribute__
  without a portable fallback, no POSIX-only headers such as <unistd.h>.
- Indentation is tabs. Do not reformat existing code.

## Builds

- Each machine has a Debug and a Release build (RelWithDebInfo is optional), configured from
  CMake presets: shared ones in CMakePresets.json, that machine's own in
  CMakeUserPresets.json (not in git). Their names are in AGENTS.local.md.
- TIGER_DEBUG_BUILD decides the build type: source/build/cmake/OmegaEnviroment.cmake sets
  CMAKE_BUILD_TYPE from it, so -DCMAKE_BUILD_TYPE on its own is IGNORED. ON means -O0 and
  OMEGA_DEBUG defined, whatever the folder is called. A Release build must have it OFF.
- With TIGER_DEBUG_BUILD=OFF, either CMAKE_BUILD_TYPE=RelWithDebInfo or
  OMEGA_RELEASE_WITH_DEBUG=ON gives an optimised build with debug info.
- On macOS and Linux each build type writes its binaries to its own folder:
  Build/Omega/Debug, Build/Omega/Release or Build/Omega/RelWithDebInfo. A Build/Omega/bin or
  Build/Omega/lib there is left over from before this and is out of date: never run it.
- On Windows with Ninja, Debug and Release BOTH write to Build/Omega/bin, so building one
  overwrites the other's binaries, and ninja does not notice.
- Never time anything on a Debug build: timings at -O0 are meaningless, and SIMD code looks
  slower than scalar there because Highway ops are not inlined. Before ANY timing, run the
  optimised-build check in AGENTS.local.md. If it fails, stop and report.
- Always run the unit tests with a --gtest_filter that names only the suites of your task.
  The full unit test program takes a very long time.

## Running commands

- Shell tool timeouts are in MILLISECONDS: "timeout": 300 means 0.3 seconds, not 5 minutes.
  A command that outlives its timeout is moved to the background. Builds and test runs take
  minutes, so always pass the timeouts given in AGENTS.local.md and run them in the
  foreground.
- If a command is moved to the background anyway, do not start it again and do not poll it.
  Do other work, or end your turn with a one-line status; its result arrives as a message
  and resumes you. Never use the question tool to wait.

## Context budget

The context window is limited (the size for this machine is in AGENTS.local.md). When it
fills, the session is compacted: a summary is kept but file contents read so far are lost.
- Write code to files as soon as it is designed, then refine it with edits, so the work
  survives a compaction. After a compaction, do not re-read files the summary says are done
  unless you are about to edit or copy from them.
- Never print a whole large file. Find what you need with grep -n first, then read
  line ranges (sed -n 'A,Bp' or the read tool with offset/limit), at most ~150 lines at once.
- Pipe build and test output through a filter, for example:
      ... 2>&1 | grep -E 'error|warning: unused|FAILED|PASSED|BENCH|TARGET' | head -60
  On a build error, show only the first error and ~20 lines after it.
- Keep notes and logs terse. The log file, not your memory, is the record of past work.

## Git

- Work only on the branch the task spec names. If it is not the current branch, stop and say so.
- Stage files by name. Never "git add -A" or "git add .".
- Never push, reset, rebase, force, amend, stash, or switch/create branches.
- To look at code on another branch, use "git show <commit>:<path>"; never check it out.
- Commit only when the task spec says to, with the message format it gives.
