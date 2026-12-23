# Compiles every shaders\*.hlsl in this mod to a .dxbc beside it, as HellForge wants them: shader model 5.0 (ps_5_0),
# entry point main, reflection kept. It uses Windows' own d3dcompiler_47.dll, so the Windows SDK is not needed.
# Run it from anywhere:  powershell -ExecutionPolicy Bypass -File Compile-Shaders.ps1   (or double-click Compile-Shaders.bat)
$ErrorActionPreference = 'Stop'

Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;

[ComImport, Guid("8BA5FB08-5195-40e2-AC58-0D989C3A0102"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
public interface ID3DBlob
{
    [PreserveSig] IntPtr GetBufferPointer();
    [PreserveSig] UIntPtr GetBufferSize();
}

public static class HfShaderCompiler
{
    [DllImport("d3dcompiler_47.dll", CharSet = CharSet.Unicode)]
    static extern int D3DCompileFromFile(string file, IntPtr defines, IntPtr include,
        [MarshalAs(UnmanagedType.LPStr)] string entry, [MarshalAs(UnmanagedType.LPStr)] string target,
        uint flags1, uint flags2, out ID3DBlob code, out ID3DBlob errors);

    static byte[] Bytes(ID3DBlob blob)
    {
        if (blob == null) return new byte[0];
        var bytes = new byte[(int)blob.GetBufferSize().ToUInt64()];
        Marshal.Copy(blob.GetBufferPointer(), bytes, 0, bytes.Length);
        return bytes;
    }

    // Returns the compiled bytes, or throws with the compiler's messages. Includes resolve beside the file
    // (D3D_COMPILE_STANDARD_FILE_INCLUDE), as fxc's do.
    public static byte[] Compile(string file, out string messages)
    {
        ID3DBlob code, errors;
        int hr = D3DCompileFromFile(file, IntPtr.Zero, new IntPtr(1), "main", "ps_5_0", 0, 0, out code, out errors);
        messages = System.Text.Encoding.ASCII.GetString(Bytes(errors)).TrimEnd('\0', '\r', '\n');
        if (hr < 0) throw new Exception(string.Format("0x{0:X8}\n{1}", hr, messages));
        return Bytes(code);
    }
}
'@

$shaders = Join-Path $PSScriptRoot 'shaders'
$failed = 0
foreach ($file in Get-ChildItem -Path $shaders -Filter *.hlsl) {
    $out = [IO.Path]::ChangeExtension($file.FullName, '.dxbc')
    try {
        $messages = ''
        $bytes = [HfShaderCompiler]::Compile($file.FullName, [ref]$messages)
        [IO.File]::WriteAllBytes($out, $bytes)
        Write-Host ("OK      {0} -> {1} ({2} bytes)" -f $file.Name, [IO.Path]::GetFileName($out), $bytes.Length) -ForegroundColor Green
        if ($messages) { Write-Host $messages -ForegroundColor Yellow }
    } catch {
        $failed++
        Write-Host ("FAILED  {0}" -f $file.Name) -ForegroundColor Red
        Write-Host $_.Exception.InnerException.Message
        if (-not $_.Exception.InnerException) { Write-Host $_.Exception.Message }
    }
}
if ($failed) { Write-Host "$failed shader(s) failed: send me the text above." -ForegroundColor Red } else { Write-Host 'All shaders compiled.' -ForegroundColor Green }
