using System;
using System.Diagnostics;
using System.IO;
using System.Runtime.InteropServices;
using System.Security.Cryptography;

internal static class ShaderHeap
{
    // NVAPI DRS V1 data from NVIDIA's nvapi.h and nvapi_interface.h.
    private const uint Setting = 0x001abc0f;
    private const uint LargeHeap = 0x40000000;
    private const int UnicodeBytes = 2048 * 2;
    private const int ApplicationSize = 8 + 3 * UnicodeBytes;
    private const int ValueBytes = 4096 + 4;
    private const int CurrentValue = 24 + UnicodeBytes + ValueBytes;
    private const int SettingSize = CurrentValue + ValueBytes;

    [DllImport("nvapi64.dll", EntryPoint="nvapi_QueryInterface", CallingConvention=CallingConvention.Cdecl)]
    [DefaultDllImportSearchPaths(DllImportSearchPath.System32)]
    private static extern IntPtr QueryInterface(uint number);
    [UnmanagedFunctionPointer(CallingConvention.Cdecl)] private delegate int Initialize();
    [UnmanagedFunctionPointer(CallingConvention.Cdecl)] private delegate int Create(out IntPtr session);
    [UnmanagedFunctionPointer(CallingConvention.Cdecl)] private delegate int SessionOperation(IntPtr session);
    [UnmanagedFunctionPointer(CallingConvention.Cdecl, CharSet=CharSet.Unicode)]
    private delegate int FindApplication(IntPtr session, string path, out IntPtr profile, [In,Out] byte[] application);
    [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
    private delegate int GetSetting(IntPtr session, IntPtr profile, uint setting, [In,Out] byte[] data);

    private static T Api<T>(uint id) where T:class {
        var address = QueryInterface(id);
        if(address==IntPtr.Zero) throw new InvalidOperationException("The NVIDIA driver does not expose this profile API.");
        return (T)(object)Marshal.GetDelegateForFunctionPointer(address,typeof(T));
    }
    private static void Check(int status,string operation) {
        if(status!=0) throw new InvalidOperationException(operation+" failed (NVAPI "+status+").");
    }
    private static byte[] VersionOne(int size) {
        var data=new byte[size];
        BitConverter.GetBytes(size | 0x10000).CopyTo(data,0);
        return data;
    }
    private static bool InitializeDriver() {
        Check(Api<Initialize>(0x0150e828)(),"NVIDIA initialization");
        return true;
    }
    private static readonly Lazy<bool> initialized=new Lazy<bool>(InitializeDriver);

    internal static uint? Read(string exe) {
        if(!initialized.Value) throw new InvalidOperationException("No NVIDIA driver.");
        var destroy=Api<SessionOperation>(0xdad9cff8);
        IntPtr session,profile;
        Check(Api<Create>(0x0694d52e)(out session),"Opening the NVIDIA profile");
        try {
            Check(Api<SessionOperation>(0x375dbd6b)(session),"Loading driver settings");
            int found=Api<FindApplication>(0xeee566b2)(session,exe,out profile,VersionOne(ApplicationSize));
            if(found==-166) return null; // NVAPI_EXECUTABLE_NOT_FOUND
            Check(found,"Locating the VODKA profile");
            var value=VersionOne(SettingSize);
            int read=Api<GetSetting>(0x73bf8338)(session,profile,Setting,value);
            if(read==-160) return null; // NVAPI_SETTING_NOT_FOUND
            Check(read,"Reading the shader heap");
            if(BitConverter.ToUInt32(value,4+UnicodeBytes)!=Setting || BitConverter.ToUInt32(value,8+UnicodeBytes)!=0)
                throw new InvalidDataException("Unexpected NVIDIA setting format.");
            return BitConverter.ToUInt32(value,CurrentValue);
        } finally { destroy(session); }
    }

    private static void Apply(string exe) {
        using(var stream=File.OpenRead(exe))
        using(var sha=SHA256.Create()) {
            string hash=BitConverter.ToString(sha.ComputeHash(stream)).Replace("-","");
            if(hash!="515E2AF1BBC04FD883DA3E09D1CADDBEEA08D98D00512F2847443D778A55262D")
                throw new InvalidDataException("The installed VODKA version differs from the launcher configuration.");
            var start=new ProcessStartInfo(exe,"nvprofile") {
                WorkingDirectory=Path.GetDirectoryName(exe), UseShellExecute=false, CreateNoWindow=true
            };
            using(var child=Process.Start(start)) {
                if(!child.WaitForExit(30000)) throw new TimeoutException("Profile update has not finished. Check again in a moment.");
                if(child.ExitCode!=0) throw new InvalidOperationException("NVIDIA profile update failed ("+child.ExitCode+").");
            }
        }
    }

    // Interpret the same per-application flag as the launcher. It is not a measurement of used VRAM.
    internal static string Verify(Func<uint?> read,Action apply) {
        uint? before=read();
        bool enabled=(before.GetValueOrDefault() & LargeHeap)!=0;
        if(!enabled) apply();
        uint? after=read();
        if((after.GetValueOrDefault() & LargeHeap)==0)
            throw new InvalidOperationException("The NVIDIA driver did not confirm the 1024 MiB profile. Check again.");
        if(enabled) return "1024 MiB confirmed in two driver reads.";
        return before.HasValue?"512 MiB default changed to 1024 MiB. Verified.":"1024 MiB profile created and verified.";
    }
    internal static string Ensure(string folder) {
        string exe=Path.Combine(RuntimeLocation.AppFolder(folder),"vodka.exe");
        return Verify(()=>Read(exe),()=>Apply(exe));
    }
}
