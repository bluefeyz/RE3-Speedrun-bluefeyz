@echo off
call "C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\VC\Auxiliary\Build\vcvars32.bat" >nul
cd /d "%~dp0"
if "%OUT%"=="" set OUT=re3timer.dll
rc /nologo logo.rc || exit /b 1
cl /nologo /LD /O2 /W3 /MT /EHsc /D_CRT_SECURE_NO_WARNINGS re3timer.c interp.c hdbg.c shadow.c video.cpp logo.res user32.lib gdi32.lib shell32.lib ole32.lib oleaut32.lib d3d11.lib dxguid.lib mfplat.lib mfreadwrite.lib mfuuid.lib mmdevapi.lib delayimp.lib runtimeobject.lib /link /NOLOGO /OUT:%OUT% /DELAYLOAD:mfplat.dll /DELAYLOAD:mfreadwrite.dll /DELAYLOAD:d3d11.dll /DELAYLOAD:mmdevapi.dll
