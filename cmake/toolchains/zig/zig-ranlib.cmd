@echo off
if defined ZIG (set "_zig=%ZIG%") else (set "_zig=zig")
"%_zig%" ranlib %*
