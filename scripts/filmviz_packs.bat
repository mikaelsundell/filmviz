@echo off
setlocal
if not defined FILMVIZ_PYTHON set "FILMVIZ_PYTHON=python"
"%FILMVIZ_PYTHON%" -B "%~dp0..\tools\catalogue\generate_packs.py" %*
exit /b %errorlevel%
