@echo off
if exist demo.exe del demo.exe
echo [1/2] Compiling resources...
windres resource.rc -o resource.o
echo [2/2] Compiling and Linking (Confirmed 48KB Build)...
gcc demo.c hxcmod.c resource.o -o demo.exe -lgdi32 -lwinmm -mwindows -Os -s
echo Done!