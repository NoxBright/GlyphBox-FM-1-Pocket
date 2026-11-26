@echo off
rem Zig as the R36S C/C++ compiler: aarch64 Linux, glibc 2.28, tuned for the RK3326 (Cortex-A35).
if defined ZIG (set "_zig=%ZIG%") else (set "_zig=zig")
"%_zig%" c++ -target aarch64-linux-gnu.2.28 -mcpu=cortex_a35 %*
