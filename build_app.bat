@echo off
REM SPDX-License-Identifier: BSD-3-Clause
REM Optional: set "FILMVIZ_CMAKE_GENERATOR=Visual Studio 17 2022"
setlocal DisableDelayedExpansion
if defined FILMVIZ_PYTHON goto configured
where py >nul 2>&1
if errorlevel 1 goto python
py -3 "%~dp0tools\development\workflow.py" build %*
exit /b %errorlevel%
:configured
"%FILMVIZ_PYTHON%" "%~dp0tools\development\workflow.py" build %*
exit /b %errorlevel%
:python
where python >nul 2>&1
if errorlevel 1 goto missing
python "%~dp0tools\development\workflow.py" build %*
exit /b %errorlevel%
:missing
echo Python 3 is required for Filmviz development entry points. 1>&2
exit /b 1
