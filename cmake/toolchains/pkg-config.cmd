@echo off
rem pkg-config for the R36S cross build: answers from the sysroot (decision 0071).
python -I "%~dp0pkg_config_sysroot.py" %*
