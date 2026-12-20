@echo off
rem Run both test suites even when the wallpaper executable is in use.
call "%~dp0build.cmd" tests-only
exit /b %errorlevel%
