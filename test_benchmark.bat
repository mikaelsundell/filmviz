@echo off
REM SPDX-License-Identifier: BSD-3-Clause
setlocal DisableDelayedExpansion
if defined FILMVIZ_PYTHON goto configured
where py >nul 2>&1
if errorlevel 1 goto python
py -3 "%~dp0tools\development\workflow.py" benchmark %*
exit /b %errorlevel%
:configured
"%FILMVIZ_PYTHON%" "%~dp0tools\development\workflow.py" benchmark %*
exit /b %errorlevel%
:python
where python >nul 2>&1
if errorlevel 1 goto missing
python "%~dp0tools\development\workflow.py" benchmark %*
exit /b %errorlevel%
:missing
echo Python 3 is required for FilmViz development entry points. 1>&2
exit /b 1
