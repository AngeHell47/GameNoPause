# GameNoPause

GameNoPause is a small Windows utility that keeps a selected game active when it loses focus, helping games continue running while you use other windows.

## Use

1. Keep `NoPause.exe`, `NoPause32.dll`, and `NoPause64.dll` together.
2. Start your game, then run `NoPause.exe`.
3. Select the game in the process list and click **Inject**.
4. Press **Ctrl+F10** to toggle the no-pause behavior on or off.

## Build

Open a Visual Studio Developer Command Prompt on Windows with the C++ desktop tools installed, then run `build.bat` from the project folder. The output is written to `bin`.
