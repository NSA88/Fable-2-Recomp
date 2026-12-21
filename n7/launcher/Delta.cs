// N7RAW001, little-endian. See tools/MakeDelta.py for the matching encoder.
// The caller verifies the official source, patch and final output hashes.
using System;
using System.IO;
using System.Runtime.InteropServices;
using System.Security.Cryptography;

public static class Delta
{
    const int Block = 8 * 1024 * 1024;
    const int Margin = Block / 2;
    const int Limit = 160 * 1024 * 1024;

    [StructLayout(LayoutKind.Sequential)]
    struct Input
    {
        public IntPtr Start;
        public UIntPtr Size;
        public int Editable;
    }

    [StructLayout(LayoutKind.Sequential)]
    struct Output
    {
        public IntPtr Start;
        public UIntPtr Size;
    }

    // DELTA_HEADER_INFO on x64, including its 32-byte trailing hash buffer.
    [StructLayout(LayoutKind.Sequential, Size = 80)]
    struct Header
    {
        public long TypeSet, FileType, Flags;
        public UIntPtr TargetSize;
        public long FileTime;
        public uint HashAlgorithm, HashSize;
    }

    [DefaultDllImportSearchPaths(DllImportSearchPath.System32)]
    [DllImport("msdelta.dll", ExactSpelling = true, SetLastError = true)]
    static extern bool GetDeltaInfoB(Input delta, out Header header);

    [DefaultDllImportSearchPaths(DllImportSearchPath.System32)]
    [DllImport("msdelta.dll", ExactSpelling = true, SetLastError = true)]
    static extern bool ApplyDeltaB(long flags, Input source, Input delta, out Output result);

    [DefaultDllImportSearchPaths(DllImportSearchPath.System32)]
    [DllImport("msdelta.dll", ExactSpelling = true)]
    static extern bool DeltaFree(IntPtr pointer);

    static void Check(bool ok, string error)
    {
        if (!ok) throw new InvalidDataException(error);
    }

    static void ReadExactly(Stream stream, byte[] buffer, int count)
    {
        for (int pos = 0; pos < count; )
        {
            int read = stream.Read(buffer, pos, count - pos);
            Check(read > 0, "The source or patch is truncated.");
            pos += read;
        }
    }

    static void WriteBlock(byte[] old, int oldSize, byte[] raw, int rawSize,
                           int expected, Stream destination, byte[] scratch)
    {
        GCHandle a = default(GCHandle), b = default(GCHandle);
        try
        {
            a = GCHandle.Alloc(old, GCHandleType.Pinned);
            b = GCHandle.Alloc(raw, GCHandleType.Pinned);
            Input source = new Input { Start = a.AddrOfPinnedObject(), Size = (UIntPtr)oldSize };
            Input patch = new Input { Start = b.AddrOfPinnedObject(), Size = (UIntPtr)rawSize };
            Header header;
            Check(GetDeltaInfoB(patch, out header) && header.TypeSet == 1 &&
                  header.FileType == 1 && header.Flags == 0 &&
                  header.TargetSize.ToUInt64() == (ulong)expected,
                  "Invalid RAW block header or output size.");
            Output output;
            if (!ApplyDeltaB(0, source, patch, out output))
                throw new InvalidDataException("Windows could not apply the RAW block (error " +
                                               Marshal.GetLastWin32Error() + ").");
            try
            {
                Check(output.Start != IntPtr.Zero && output.Size.ToUInt64() == (ulong)expected,
                      "Windows returned the wrong block size.");
                for (int pos = 0; pos < expected; )
                {
                    int count = Math.Min(scratch.Length, expected - pos);
                    Marshal.Copy(IntPtr.Add(output.Start, pos), scratch, 0, count);
                    destination.Write(scratch, 0, count);
                    pos += count;
                }
            }
            finally
            {
                if (output.Start != IntPtr.Zero) DeltaFree(output.Start);
            }
        }
        finally
        {
            if (b.IsAllocated) b.Free();
            if (a.IsAllocated) a.Free();
        }
    }

    static void Decode(FileStream src, BinaryReader patch, FileStream dest)
    {
        Stream encoded = patch.BaseStream;
        Check(encoded.Length >= 24 && encoded.Length <= 2L * Limit + 1024 &&
              System.Text.Encoding.ASCII.GetString(patch.ReadBytes(8)) == "N7RAW001",
              "This is not a supported N7 patch.");
        long sourceSize = patch.ReadInt64(), targetSize = patch.ReadInt64();
        Check(sourceSize == src.Length && sourceSize <= Limit, "The source size does not match.");
        Check(targetSize > 0 && targetSize <= Limit, "Invalid target size. The limit is 160 MiB.");

        byte[] old = new byte[Math.Max(1, Math.Min((int)sourceSize, Block * 2))];
        byte[] raw = new byte[(int)Math.Min(encoded.Length, Block * 2)];
        byte[] scratch = new byte[128 * 1024], digest = new byte[32], empty = new byte[0];
        for (int offset = 0; offset < targetSize; offset += Block)
        {
            int length = Math.Min(Block, (int)targetSize - offset);
            int first = Math.Min((int)sourceSize, Math.Max(0, offset - Margin));
            int last = Math.Min((int)sourceSize, offset + length + Margin);
            int oldSize = last - first;
            Check(encoded.Length - encoded.Position >= 36, "Missing RAW block header.");
            int rawSize = patch.ReadInt32();
            Check(rawSize > 0 && rawSize <= raw.Length &&
                  rawSize <= encoded.Length - encoded.Position - digest.Length,
                  "Invalid RAW block size.");
            ReadExactly(encoded, digest, digest.Length);
            ReadExactly(encoded, raw, rawSize);
            src.Position = first;
            ReadExactly(src, old, oldSize);
            using (SHA256 h = SHA256.Create())
            {
                h.TransformBlock(old, 0, oldSize, old, 0);
                h.TransformBlock(raw, 0, rawSize, raw, 0);
                h.TransformFinalBlock(empty, 0, 0);
                byte[] actual = h.Hash;
                for (int i = 0; i < digest.Length; ++i)
                    Check(digest[i] == actual[i], "The source or patch failed a block checksum.");
            }
            WriteBlock(old, oldSize, raw, rawSize, length, dest, scratch);
        }
        Check(encoded.Position == encoded.Length && dest.Length == targetSize,
              "Trailing patch data or incorrect output length.");
    }

    public static void Apply(string source, string patch, string output)
    {
        if (IntPtr.Size != 8) throw new PlatformNotSupportedException("Use the 64-bit launcher.");
        string temporary = null;
        bool created = false;
        try
        {
            string target = Path.GetFullPath(output);
            if (File.Exists(target) || Directory.Exists(target))
                throw new InvalidDataException("The output already exists. Choose a new file.");
            temporary = Path.Combine(Path.GetDirectoryName(target), Path.GetRandomFileName());
            using (FileStream src = File.OpenRead(source))
            using (BinaryReader delta = new BinaryReader(File.OpenRead(patch)))
            using (FileStream dest = new FileStream(temporary, FileMode.CreateNew, FileAccess.Write, FileShare.None))
            {
                created = true;
                Decode(src, delta, dest);
                dest.Flush(true);
            }
            // File.Move on .NET Framework refuses to replace an existing file.
            File.Move(temporary, target);
            created = false;
        }
        catch (InvalidDataException) { throw; }
        catch (Exception ex)
        {
            throw new IOException("Cannot apply the N7 patch. Check the files, folder permissions and free space.", ex);
        }
        finally
        {
            if (created)
            {
                try { File.Delete(temporary); }
                catch (IOException) { }
                catch (UnauthorizedAccessException) { }
            }
        }
    }
}
