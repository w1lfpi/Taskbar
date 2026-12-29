# Requires LLVM-MinGW x64 (UCRT), bin directory in PATH or -Tools argument.
param([string]$Tools = '')
$ErrorActionPreference='Stop'
if($Tools){$env:PATH=(Resolve-Path -LiteralPath $Tools).Path+';'+$env:PATH}
Push-Location $PSScriptRoot
try {
  New-Item -ItemType Directory -Force build | Out-Null
  $common=@('-std=c++20','-DUNICODE','-D_UNICODE','-DNOMINMAX','-D_WIN32_WINNT=0x0A00',
    '-DWIN32_LEAN_AND_MEAN','-Wall','-Wextra','-Wno-missing-field-initializers','-O2','-static')
  $libs=@('-lcomctl32','-ldwmapi','-lgdi32','-luser32','-lshell32','-ladvapi32','-lole32')
  windres Taskbar.rc -O coff -o build/resources.o
  if($LASTEXITCODE){throw 'Resource compilation failed'}
  clang++ @common -municode -mwindows Taskbar.cpp build/resources.o -o build/Taskbar.exe @libs
  if($LASTEXITCODE){throw 'Compilation failed'}
  clang++ @common Tests.cpp -o build/TaskbarTests.exe @libs
  if($LASTEXITCODE){throw 'Tests did not compile'}
  & .\build\TaskbarTests.exe
  if($LASTEXITCODE){throw 'Test failed'}
  Get-FileHash build/Taskbar.exe
} finally {Pop-Location}
