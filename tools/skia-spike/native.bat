@echo off
rem native.cpp compiled against the spike's Skia (build.sh native): native.bat <skia checkout> <nlohmann include> <out dir>
call "%ProgramFiles(x86)%\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
cd /d "%~3" || exit /b 1
cl /nologo /O2 /MD /std:c++17 /EHsc /I"%~1" /I"%~2" "%~dp0native.cpp" /Fe:native.exe /link "%~1\out\native\skia.lib" user32.lib gdi32.lib ole32.lib dwrite.lib fontsub.lib usp10.lib opengl32.lib windowscodecs.lib
