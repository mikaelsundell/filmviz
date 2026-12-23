@echo off
setlocal DisableDelayedExpansion
if defined FILMVIZ_PYTHON goto configured
where py >nul 2>&1
if errorlevel 1 goto python
py -3 -B "%~dp0..\tools\profile_import\review_stock_families.py" %*
exit /b %errorlevel%
:configured
"%FILMVIZ_PYTHON%" -B "%~dp0..\tools\profile_import\review_stock_families.py" %*
exit /b %errorlevel%
:python
python -B "%~dp0..\tools\profile_import\review_stock_families.py" %*
exit /b %errorlevel%
