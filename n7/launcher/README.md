# N7 Windows launcher

This folder contains the launcher source for the companion Windows archive. The C# manifest pins hashes for that specific build. It does not contain game binaries or the binary deltas. Compiling the launcher does not recreate a particular linked game binary.

Build the processor check in an x64 MSVC developer prompt with Clang. Use the x64 .NET Framework 4.8 C# compiler for the launcher.

~~~bat
clang-cl /nologo /O2 /MT /LD /clang:-mxsave Processor.cpp /link /OUT:N7Processor.dll /Brepro
%WINDIR%\Microsoft.NET\Framework64\v4.0.30319\csc.exe /nologo /target:winexe /platform:x64 /optimize+ /debug- /codepage:65001 /out:"N7 Performance.exe" /r:System.Windows.Forms.dll /r:System.Core.dll /r:System.Drawing.dll /r:System.dll Program.cs MainForm.cs Delta.cs Bundle.cs Mod.cs
~~~

Place both outputs beside the matching resources and patches folders from the Windows package. The launcher can also prepare an installation without starting the game.

~~~bat
"N7 Performance.exe" --prepare "path to Recomp" "path to extracted game"
~~~

The companion Python 3.11+ encoder uses the Windows Microsoft Delta API. For a different build, create each patch from the original 1.7.0 binary and your own corresponding build with an unused output path.

~~~bat
python MakeDelta.py original.exe rebuilt.exe output.n7
~~~

When making a new package update all three SHA-256 values per binary in Bundle.cs (original, delta, reconstructed output). Keep the stock file and edition checks. Rebuild and verify from a clean directory, including rejection of a corrupt patch. Do not distribute local settings, saves, the extracted game, caches, personal paths, PDB files or a prepared installation.
