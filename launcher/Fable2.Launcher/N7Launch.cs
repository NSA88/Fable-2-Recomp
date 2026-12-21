using System.Diagnostics;
using System.IO;

namespace Fable2Launcher;

// Only the marker next to this launcher opts in. A selected disc or game folder
// cannot supply a script, a profile path, or arbitrary command-line options.
internal sealed record N7Launch(string Directory, bool Coop, bool Villagers,
                                bool SynchronizedGpu, string? Error = null)
{
    private const string Marker = "n7-enabled.txt";
    public string Profile => Path.Combine(Directory, "n7", "profiles",
        Villagers ? "modified" : "standard");

    public static N7Launch? Read(string directory)
    {
        if (!OperatingSystem.IsWindows()) return null;
        string path = Path.Combine(directory, Marker);
        if (!File.Exists(path)) return null;

        bool coop = false, villagers = false, synchronized = false;
        try
        {
            foreach (string line in File.ReadLines(path))
            {
                string option = line.Trim();
                if (option.Length == 0 || option.StartsWith('#')) continue;
                switch (option.ToUpperInvariant())
                {
                    case "COOP": coop = true; break;
                    case "VILLAGERS": villagers = true; break;
                    case "SYNCHRONIZEDGPU": synchronized = true; break;
                    default:
                        return new(directory, false, false, false,
                            $"Unknown option in {Marker}. Use Coop, Villagers or SynchronizedGpu on separate lines, then restart the launcher.");
                }
            }
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException)
        {
            // Keep the N7 badge and prevent saving or launching the wrong profile.
            return new(directory, false, false, false, ex.Message);
        }
        return new(directory, coop, villagers, synchronized);
    }

    public void Validate()
    {
        if (Error is not null) throw new InvalidOperationException(Error);
        if (this != Read(Directory))
            throw new InvalidOperationException($"{Marker} changed. Restart the launcher to reload the profile.");
    }

    public ProcessStartInfo CreateStartInfo(GameLaunchPlan plan)
    {
        Validate();
        string script = Path.Combine(Directory, "n7", "windows", "Start-N7.ps1");
        if (!File.Exists(script))
            throw new FileNotFoundException($"Install the N7 start script at {script} or remove {Marker} and restart the launcher.");
        var startInfo = new ProcessStartInfo
        {
            FileName = Path.Combine(Environment.SystemDirectory, "WindowsPowerShell", "v1.0", "powershell.exe"),
            WorkingDirectory = Directory,
            UseShellExecute = false,
            CreateNoWindow = true,
            RedirectStandardError = true,
            ArgumentList =
            {
                "-NoLogo", "-NoProfile", "-NonInteractive", "-File", script,
                "-Bin", Path.TrimEndingDirectorySeparator(plan.WorkingDirectory),
                "-Content", Path.TrimEndingDirectorySeparator(plan.GameRoot),
                "-Profile", Profile, "-UseProfileGraphics"
            }
        };
        if (Coop) startInfo.ArgumentList.Add("-Coop");
        if (Villagers) startInfo.ArgumentList.Add("-Villagers");
        if (SynchronizedGpu) startInfo.ArgumentList.Add("-SynchronizedGpu");
        return startInfo;
    }

    public async Task StartAsync(GameLaunchPlan plan)
    {
        using Process child = Process.Start(CreateStartInfo(plan))
            ?? throw new InvalidOperationException("Could not start Windows PowerShell for N7.");
        Task<string> errors = child.StandardError.ReadToEndAsync();
        await child.WaitForExitAsync();
        if (child.ExitCode != 0)
        {
            string detail = (await errors).Trim();
            throw new InvalidOperationException(detail.Length == 0
                ? $"The N7 start script exited with code {child.ExitCode}." : detail);
        }
    }
}
