KeyFlip.exe: main.c
	cl /nologo /W4 /FeKeyFlip.exe main.c /link User32.lib

clean:
	@if exist KeyFlip.exe del /q KeyFlip.exe
	@if exist main.obj del /q main.obj
