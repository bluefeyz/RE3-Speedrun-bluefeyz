@echo off
call "C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\VC\Auxiliary\Build\vcvars32.bat" >nul
cd /d "%~dp0"
if "%OUT%"=="" set OUT=re3timer.dll
cl /nologo /LD /O2 /W3 /D_CRT_SECURE_NO_WARNINGS re3timer.c interp.c hdbg.c shadow.c user32.lib gdi32.lib shell32.lib ole32.lib /link /NOLOGO /OUT:%OUT%
