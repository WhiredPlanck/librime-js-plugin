@echo off
rem librime's Windows installer clones plugins without their submodules, and
rem the JavaScript engine is one.

git submodule update --init --filter=blob:none
if errorlevel 1 exit /b 1
