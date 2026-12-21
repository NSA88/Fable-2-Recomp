using System;
using System.IO;
using System.Linq;
using System.Text;
using System.Diagnostics;
using System.Runtime.InteropServices;
using System.Collections.Generic;
using System.Security.Cryptography;
using System.Text.RegularExpressions;

internal static class Mod {
    static readonly string Root = AppDomain.CurrentDomain.BaseDirectory;
    public static string Local { get { return Path.Combine(Root, "N7 Local"); } }
    static string Profile(bool modified) {
        return Path.Combine(Local,"Profiles",modified ? "Experimental" : "Standard");
    }
    public static string Saves(bool modified) { return Path.Combine(Profile(modified),"saves"); }
    static readonly UTF8Encoding Utf8 = new UTF8Encoding(false);
    const string Marker = "N7-1.0.0-170";
    public static bool Installed { get { return File.Exists(Path.Combine(Local,"ready.txt")); } }
    [DllImport("N7Processor.dll", CallingConvention=CallingConvention.Cdecl)]
    static extern int CheckProcessor();
    public static string Guess() {
        var parent = Directory.GetParent(Root.TrimEnd(Path.DirectorySeparatorChar));
        foreach (var dir in new string[] {Root,parent==null?Root:parent.FullName})
            if (File.Exists(Path.Combine(dir,"fable_2.exe"))) return dir;
        return "";
    }
    static void Require(bool pass,string message) {
        if (!pass) throw new InvalidDataException(message);
    }
    static string Hash(string file) {
        using (var stream = File.OpenRead(file))
        using (var h = SHA256.Create()) return BitConverter.ToString(h.ComputeHash(stream)).Replace("-","").ToLowerInvariant();
    }
    static void Plain(string path) {
        Require((File.GetAttributes(path)&FileAttributes.ReparsePoint)==0,
            "Please choose an ordinary folder without links. Check " + Path.GetFileName(path) + ".");
    }
    static void Verify(string path, string digest) {
        var name = Path.GetFileName(path);
        Require(File.Exists(path),"Missing " + name + ". Check the selected folders or extract the full archive.");
        Plain(path);
        Require(Hash(path)==digest,"Unexpected version of " + name +
            ". Use the original Windows release of Fable II Recomp 1.7.0 and an intact N7 package.");
    }
    static string Full(string path) {
        Require(!String.IsNullOrWhiteSpace(path),"Choose the folder containing the original fable_2.exe.");
        return Path.GetFullPath(path.Trim().Trim('"'));
    }
    static IEnumerable<string> Assets(string path) {
        Plain(path);
        foreach (string child in Directory.EnumerateDirectories(path)) {
            if (child.EndsWith(@"\scripts\recomp", StringComparison.OrdinalIgnoreCase)) continue;
            foreach(string item in Assets(child)) yield return item;
        }
        foreach(string item in Directory.EnumerateFiles(path)) {
            Plain(item);
            string ext = Path.GetExtension(item).ToLowerInvariant();
            if (new [] {".dll",".exe",".cmd",".bat",".ps1",".lnk",".pdb",".log"}.Contains(ext)) continue;
            yield return item;
        }
    }
    static void Copy(string source, string dest) {
        Directory.CreateDirectory(Path.GetDirectoryName(dest));
        File.Copy(source,dest,false);
        File.SetAttributes(dest, FileAttributes.Normal);
    }
    // A single level bank can be several gigabytes. Report progress within
    // that file, even when both folders share a slow mechanical drive.
    static void CopyAsset(string source, string dest, byte[] buffer, Action<int> advance) {
        Directory.CreateDirectory(Path.GetDirectoryName(dest));
        using (var input = new FileStream(source, FileMode.Open, FileAccess.Read, FileShare.Read,
                                         65536, FileOptions.SequentialScan))
        using (var output = new FileStream(dest, FileMode.CreateNew, FileAccess.Write, FileShare.None,
                                          65536, FileOptions.SequentialScan)) {
            int n;
            while ((n = input.Read(buffer,0,buffer.Length)) > 0) {
                output.Write(buffer,0,n);
                advance(n);
            }
        }
    }
    static void AtomicWrite(string path, string text) {
        string tmp=path+"."+Guid.NewGuid().ToString("N")+".tmp";
        File.WriteAllText(tmp,text,Utf8);
        if(File.Exists(path)) { Plain(path); File.Replace(tmp,path,null); }
        else File.Move(tmp,path);
    }
    static void Prepare(string recomp, string data, Action<string,int> progress) {
        Require(!Directory.Exists(Local),"An incomplete or older N7 Local folder already exists. Keep it as a backup and extract N7 to a new folder.");
        recomp=Full(recomp);
        data=String.IsNullOrWhiteSpace(data)?recomp:Full(data);
        string src=Path.Combine(data,"data");
        string xex=Path.Combine(data,"default.xex");
        Require(Directory.Exists(recomp) && Directory.Exists(src) && File.Exists(xex),
            "Select Recomp 1.7.0 and an extracted GOTY folder containing default.xex and data.");
        Require(!Root.StartsWith(src+@"\",StringComparison.OrdinalIgnoreCase),"Extract N7 outside the game's data folder.");
        Plain(recomp); Plain(data); Plain(src); Plain(xex);
        progress("Checking the game edition and Recomp files",3);
        string id=Hash(xex);
        Require(Bundle.Editions.Contains(id),"Unsupported game edition. Use an extracted GOTY release supported by Recomp 1.7.0.");
        Require(File.Exists(Path.Combine(src,"gold_version.txt")) && File.Exists(Path.Combine(src,"startup.vfsconfig"))
                && !File.Exists(Path.Combine(src,"tu1_data.bnk")),"The game data does not match the GOTY release.");
        foreach (var part in Bundle.Patches) {
            Verify(Path.Combine(recomp,part[0]),part[1]);
            Verify(Path.Combine(Root,"patches",part[0]+".n7"),part[2]);
        }
        foreach (var file in Bundle.Resources)
            Verify(Path.Combine(Root,"resources",file[0]),file[1]);
        foreach (var file in Bundle.Stock) Verify(Path.Combine(recomp,file[0]),file[1]);
        var files=Assets(src).Select(p => new FileInfo(p)).ToList();
        long bytes=files.Sum(x=>x.Length);
        Require(bytes>0 && files.All(x=>x.FullName.Length<258 && x.FullName.Length-src.Length+Root.Length+55<258),
            "Use shorter folder names for the game and N7, then try again.");
        string drive=Path.GetPathRoot(Root);
        Require(drive.Length==3 && new DriveInfo(drive).AvailableFreeSpace > bytes+450L*1024*1024,
            "Choose a local drive with at least 7 GB free for an independent game copy.");
        string temp=Path.Combine(Root,"N7-setup-"+Guid.NewGuid().ToString("N").Substring(0,12));
        string bin=Path.Combine(temp,"bin");
        string content=Path.Combine(temp,"content");
        Directory.CreateDirectory(temp);
        try {
            Directory.CreateDirectory(bin);
            int k=0;
            foreach(var part in Bundle.Patches) {
                progress("Preparing "+part[0],8+7*k++);
                string target=Path.Combine(bin,part[0]);
                Delta.Apply(Path.Combine(recomp,part[0]),Path.Combine(Root,"patches",part[0]+".n7"),target);
                Verify(target,part[3]);
            }
            Copy(Path.Combine(bin,"rexgpu-xenos.dll"),Path.Combine(bin,"rexgpu-xenos-vulkan.dll"));
            foreach(var file in Bundle.Stock) Copy(Path.Combine(recomp,file[0]),Path.Combine(bin,file[0]));
            foreach(var file in Bundle.Resources) Copy(Path.Combine(Root,"resources",file[0]),Path.Combine(bin,file[0]));
            progress("Building a private game copy",31);
            Copy(xex,Path.Combine(content,"default.xex"));
            Verify(Path.Combine(content,"default.xex"),id);
            long count=0; int last=-1;
            var buffer=new byte[4*1024*1024];
            Action<int> advance=delegate(int n) {
                count+=n;
                int value=(int)(32+62*count/bytes);
                if(last!=value){progress("Copying game data to N7 Local",value);last=value;}
            };
            foreach(var file in files) {
                string relative=file.FullName.Substring(src.Length+1);
                CopyAsset(file.FullName,Path.Combine(content,"data",relative),buffer,advance);
            }
            Require(count==bytes,"The source files changed during setup. Close the game and retry.");
            Directory.CreateDirectory(Path.Combine(content,"console"));
            File.WriteAllText(Path.Combine(temp,"ready.txt"),Marker+"\n"+id+"\n",Utf8);
            Directory.Move(temp,Local);
        } catch {
            // Only our freshly created, non-linked staging directory is disposable.
            try {
                if(Directory.Exists(temp) && Path.GetDirectoryName(temp).Equals(Root.TrimEnd('\\'),StringComparison.OrdinalIgnoreCase)) {
                    Plain(temp);
                    Directory.Delete(temp,true);
                }
            } catch (IOException) {} catch (UnauthorizedAccessException) {}
            throw;
        }
    }
    static string Set(string text,string key,string value) {
        Regex pat=new Regex(@"(?m)^"+Regex.Escape(key)+@"\s*=[^\r\n]*");
        Require(pat.Matches(text).Count==1,"Unexpected configuration template. Check "+key+".");
        return pat.Replace(text,key+" = "+value);
    }
    internal static ProcessStartInfo Configure(bool coop,bool modified,bool fast,int fps) {
        Require(fps==30||fps==60,"Choose a 30 or 60 FPS limit.");
        Plain(Local);
        string bin=Path.Combine(Local,"bin");
        string content=Path.Combine(Local,"content");
        Plain(bin); Plain(content);
        string[] version=File.ReadAllLines(Path.Combine(Local,"ready.txt"));
        Require(version.Length==2 && version[0]==Marker && Bundle.Editions.Contains(version[1]),"This N7 Local folder belongs to a different build.");
        foreach(var part in Bundle.Patches) Verify(Path.Combine(bin,part[0]),part[3]);
        Verify(Path.Combine(bin,"rexgpu-xenos-vulkan.dll"),Bundle.Patches.Single(x=>x[0]=="rexgpu-xenos.dll")[3]);
        Verify(Path.Combine(content,"default.xex"),version[1]);
        foreach(var file in Bundle.Resources) Verify(Path.Combine(bin,file[0]),file[1]);
        string profile=Profile(modified);
        string profiles=Path.Combine(Local,"Profiles");
        Directory.CreateDirectory(profiles);Plain(profiles);
        Directory.CreateDirectory(profile);Plain(profile);
        Directory.CreateDirectory(Saves(modified));Plain(Saves(modified));
        string settings=Path.Combine(profile,"fable2_config.toml");
        string cfg=File.ReadAllText(Path.Combine(bin,"defaults.toml"));
        if(File.Exists(settings)) { Plain(settings); cfg=File.ReadAllText(settings); }
        cfg=Set(cfg,"enable_coop",coop?"true":"false");
        cfg=Set(cfg,"coop_join_in_game_only","true");
        cfg=Set(cfg,"coop_player2_profile","true");
        cfg=Set(cfg,"device_assignment",coop?"\"P1:gamepad1,P2:gamepad2\"":"\"P1:keyboard,P2:gamepad1\"");
        cfg=Set(cfg,"player1_device",coop?"\"gamepad1\"":"\"keyboard\"");
        cfg=Set(cfg,"player2_device",coop?"\"gamepad2\"":"\"gamepad1\"");
        cfg=Set(cfg,"toggle_key",coop?"\"P\"":"\"F6\"");
        AtomicWrite(settings,cfg);
        string runtime=Path.Combine(profile,"fable_2.toml");
        if(!File.Exists(runtime)) AtomicWrite(runtime, "window_width = 1280\nwindow_height = 720\nresolution_scale = 1\nfullscreen = false\nvsync = false\nguest_vblank_pacing = true\ngpu_plugin = \"xenos-vulkan\"\nuser_language = 1\nf5_lua_path = \"\"\n");
        var info=new ProcessStartInfo(Path.Combine(bin,"fable_2.exe"));
        info.UseShellExecute=false;
        info.WorkingDirectory=profile;
        info.Arguments="--game_data_root=\""+content+"\" --gpu_plugin=xenos-vulkan --user_language=1 --resolution_scale=1 --frame_limit="+fps+" --host_frame_limit="+fps+" --gpu_sync_at_frame_start="+(fast?"false":"true")+" --fable_ring_progress=true";
        var env=info.EnvironmentVariables;
        foreach(string key in env.Keys.Cast<string>().ToArray())
            if(key.StartsWith("FABLE_",StringComparison.OrdinalIgnoreCase)||key.StartsWith("FABLE2_",StringComparison.OrdinalIgnoreCase))env.Remove(key);
        env["RECOMPLAUNCHER_DATA"]=profile;
        foreach(string key in new []{"N7_MENU","N7_GC","N7_WORLD_GC","N7_LOOKUP","N6_DRAW","N6_COPY","N6_MENU","N6_CACHE","N5_STREAM","N5_PARTICLES","N5_FX","N4_CURVES"}) env["FABLE_"+key]="1";
        env["FABLE2_STREAM_CACHE"]="1";
        env["FABLE2_CONSOLE"]="0";
        if (coop) {
            env["FABLE_N7_PADS"]="1";env["FABLE_N6_F6"]="1";env["FABLE2_PRIMARY_SLOT_REMAP"]="0";
            env["FABLE_N7_PAD_FILE"]=Path.Combine(profile,"controls.txt");
        }
        if(modified)env["FABLE_N7_NPC"]="1";
        return info;
    }
    public static void Run(string recompFolder,string dataFolder,bool coop,bool mortality,bool fast,int fps,bool play,Action<string,int> progress) {
        Require(Environment.Is64BitOperatingSystem && CheckProcessor()==1,
            "This build needs an x64 CPU with AVX2, FMA, F16C, BMI1/2 and related Haswell instructions.");
        Require(Process.GetProcessesByName("fable_2").Length==0,"Close Fable II before starting N7.");
        if(!Installed) Prepare(recompFolder,dataFolder,progress);
        progress("Checking the local installation",96);
        var info=Configure(coop,mortality,fast,fps);
        AtomicWrite(Path.Combine(Local,"options.txt"),(fast?"1":"0")+(fps==30?"1":"0")+(coop?"1":"0")+(mortality?"1":"0"));
        if(play) {
            progress("Starting Fable II",100);
            using(var game=Process.Start(info)) {
                if(game==null || game.WaitForExit(1600))
                    throw new InvalidOperationException("The game stopped during startup. Check Vulkan, the VC++ x64 runtime and the profile logs.");
            }
        } else progress("Ready. Your original installation is unchanged.",100);
    }
}
