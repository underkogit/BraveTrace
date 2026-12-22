@echo off
if not exist build mkdir build
g++ -shared -static -o hook4.dll logger.cpp main.cpp watch_netlog.cpp paths.cpp -lshell32 -lole32 -luuid
if errorlevel 1 exit /b 1
windres loader.rc -O coff -o build\loader.res
if errorlevel 1 exit /b 1
g++ -o loader.exe loader.cpp paths.cpp build\loader.res -static -Wl,-subsystem,console -lshell32 -lole32 -luuid
if errorlevel 1 exit /b 1
echo DLL built: hook4.dll
echo Loader built: loader.exe
