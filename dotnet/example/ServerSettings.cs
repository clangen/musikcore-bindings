using System.Text.Json;
using Windows.Security.Cryptography;
using Windows.Security.Cryptography.DataProtection;

namespace Musikcube.WinUI;

internal sealed record ServerSettings(string Host, string Password, ushort MetadataPort, ushort AudioPort,
    bool Tls, bool AllowUntrustedCertificate, bool ConnectLocal = false, bool ControlPlaybackOnServer = false)
{
    private static string FilePath => Path.Combine(
        Environment.GetEnvironmentVariable("APPDATA") ??
            Environment.GetFolderPath(Environment.SpecialFolder.ApplicationData),
        "musikcube-winui", "server.dat");

    internal static async Task<ServerSettings?> Load()
    {
        try
        {
            var encrypted = await File.ReadAllBytesAsync(FilePath);
            var buffer = await new DataProtectionProvider().UnprotectAsync(CryptographicBuffer.CreateFromByteArray(encrypted));
            CryptographicBuffer.CopyToByteArray(buffer, out var plaintext);
            return JsonSerializer.Deserialize<ServerSettings>(plaintext);
        }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException or
            JsonException or System.Runtime.InteropServices.COMException or System.Security.Cryptography.CryptographicException)
        {
            return null;
        }
    }

    internal async Task Save()
    {
        var input = CryptographicBuffer.CreateFromByteArray(JsonSerializer.SerializeToUtf8Bytes(this));
        var protectedData = await new DataProtectionProvider("LOCAL=user").ProtectAsync(input);
        CryptographicBuffer.CopyToByteArray(protectedData, out var encrypted);
        var path = FilePath;
        Directory.CreateDirectory(Path.GetDirectoryName(path)!);
        var temporary = path + "." + Guid.NewGuid().ToString("N");
        try
        {
            await File.WriteAllBytesAsync(temporary, encrypted);
            File.Move(temporary, path, overwrite: true);
        }
        finally
        {
            File.Delete(temporary);
        }
    }
}
