using System;
using System.IO;
using System.Windows.Forms;
using System.Threading;
using System.Reflection;
using System.Runtime.InteropServices;
[assembly:AssemblyTitle("N7 Performance for Fable II Recomp")]
[assembly:AssemblyDescription("Independent Windows performance patch for Fable II Recomp 1.7.0")]
[assembly:AssemblyVersion("1.0.0.0")]
[assembly:AssemblyFileVersion("1.0.0.0")]

internal static class Program {
    [DllImport("user32.dll")] static extern bool SetProcessDPIAware();
    [STAThread] static int Main(string[] args) {
        SetProcessDPIAware();
        Application.EnableVisualStyles();
        Application.SetCompatibleTextRenderingDefault(false);
        bool headless = args.Length > 0;
        try {
            bool first;
            using (var guard = new Mutex(true, @"Local\FableIIRecomp_N7Performance_1", out first)) {
                if (!first) throw new InvalidOperationException("The N7 launcher is already open.");
                if (headless) {
                    if (args.Length != 3 || args[0] != "--prepare")
                        throw new ArgumentException("Expected --prepare followed by the Recomp folder and the extracted game folder.");
                    Mod.Run(args[1], args[2], false, false, true, 60, false,
                        delegate(string label, int percent){Console.WriteLine(percent + "%  " + label);});
                } else Application.Run(new MainForm());
            }
            return 0;
        } catch (Exception ex) {
            if (headless) Console.Error.WriteLine(ex.Message);
            else MessageBox.Show(ex.Message, "N7 Performance", MessageBoxButtons.OK, MessageBoxIcon.Error);
            return 1;
        }
    }
}
