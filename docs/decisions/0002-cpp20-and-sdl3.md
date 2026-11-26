# 0002. C++20 and SDL3
Date: 2026-11-19 · Status: accepted

## Context
We need a language and a platform layer for window, gamepad, audio and files on Windows and macOS.

## Options
1. C++20 + SDL3: same language as all three reference projects, so code ports directly; SDL3 covers every platform need.
2. Rust + SDL3: safer threading, but all reference code would need translating.
3. C++20 + raylib: simpler API, weaker gamepad and audio‑device control.

## Decision
C++20 with SDL3, built with CMake.

## Consequences
Only the platform layer includes SDL; engine and UI stay portable and testable. The audio backend sits behind an interface so it can be replaced if latency demands. See DESIGN §7 (the tech stack; §8 before decision 0070).
