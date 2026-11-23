using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;
using static Musikcore.Interop;
using static Musikcore.MusikcoreException;

namespace Musikcore;

/// <summary>A Last.fm authorization request. Keep the token until the account is linked.</summary>
public sealed class LastFmLink(string token, string url)
{
    /// <summary>The token returned when completing authorization.</summary>
    public string Token { get; } = token;

    /// <summary>The URL to present to the listener.</summary>
    public string Url { get; } = url;
}

public sealed unsafe partial class Context
{
    /// <summary>Looks up lyrics by artist and track title through the native provider.</summary>
    public Task<string> FindLyricsAsync(string artist, string title, CancellationToken cancellationToken = default)
    {
        var context = DangerousGetHandle();
        ArgumentNullException.ThrowIfNull(artist);
        ArgumentNullException.ThrowIfNull(title);
        var artistText = AllocateUtf8(artist);
        StringView titleText = default;
        try
        {
            titleText = AllocateUtf8(title);
            return SubmitOnlineText(cancellationToken, (nint callback, nint data, out ulong id) =>
                mc_lyrics_find_async(context, artistText, titleText, callback, data, out id));
        }
        finally
        {
            Marshal.FreeCoTaskMem(titleText.Data);
            Marshal.FreeCoTaskMem(artistText.Data);
        }
    }

    /// <summary>Requests a Last.fm authorization URL and token.</summary>
    public Task<LastFmLink> RequestLastFmLinkAsync(CancellationToken cancellationToken = default)
    {
        var context = DangerousGetHandle();
        delegate* unmanaged[Cdecl]<Status, StringView, StringView, nint, void> callback = &CompleteLastFmLink;
        return Submit<LastFmLink>(cancellationToken, (nint complete, nint data, out ulong id) =>
            mc_lastfm_request_link_async(context, complete, data, out id),
            (ref nint payload) =>
            {
                var values = (StringView*)payload;
                return new LastFmLink(values[0].Decode() ?? "", values[1].Decode() ?? "");
            }, callbackAddress: (nint)callback);
    }

    /// <summary>Completes authorization after browser approval and returns the linked account name.</summary>
    public Task<string> CompleteLastFmLinkAsync(string token, CancellationToken cancellationToken = default)
    {
        var context = DangerousGetHandle();
        ArgumentException.ThrowIfNullOrEmpty(token);
        var view = AllocateUtf8(token);
        try
        {
            return SubmitOnlineText(cancellationToken, (nint callback, nint data, out ulong id) =>
                mc_lastfm_complete_link_async(context, view, callback, data, out id));
        }
        finally
        {
            Marshal.FreeCoTaskMem(view.Data);
        }
    }

    /// <summary>Returns the linked Last.fm account name, or null if no account is linked.</summary>
    public string? GetLastFmAccount()
    {
        _ = DangerousGetHandle();
        string? account = null;
        Exception? failure = null;
        var result = mc_lastfm_read_account((status, view, _) =>
        {
            try
            {
                ThrowIfFailed(status);
                account = view.Decode();
            }
            catch (Exception error)
            {
                failure = error;
            }
        }, 0);
        if (result != Status.NotFound)
        {
            ThrowIfFailed(result);
        }

        if (failure is not null)
        {
            System.Runtime.ExceptionServices.ExceptionDispatchInfo.Throw(failure);
        }

        return account;
    }

    /// <summary>Clears the saved Last.fm authorization.</summary>
    public void UnlinkLastFm()
    {
        _ = DangerousGetHandle();
        ThrowIfFailed(mc_lastfm_unlink());
    }

    private Task<string> SubmitOnlineText(CancellationToken token, Submission submit)
    {
        delegate* unmanaged[Cdecl]<Status, StringView, nint, void> callback = &CompleteOnlineText;
        return Submit<string>(token, submit, (ref nint payload) => (*(StringView*)payload).Decode() ?? "",
            callbackAddress: (nint)callback);
    }

    [UnmanagedCallersOnly(CallConvs = [typeof(CallConvCdecl)])]
    private static void CompleteOnlineText(Status status, StringView text, nint data) =>
        FinishRequest(status, (nint)(&text), 0, data);

    [UnmanagedCallersOnly(CallConvs = [typeof(CallConvCdecl)])]
    private static void CompleteLastFmLink(Status status, StringView token, StringView url, nint data)
    {
        StringView* link = stackalloc StringView[2] { token, url };
        FinishRequest(status, (nint)link, 0, data);
    }
}

internal static unsafe partial class Interop
{
    [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
    internal delegate void OnlineText(Status status, StringView text, nint data);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_lyrics_find_async(nint context, StringView artist, StringView title,
        nint callback, nint data, out ulong request);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_lastfm_request_link_async(
        nint context, nint callback, nint data, out ulong request);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_lastfm_complete_link_async(
        nint context, StringView token, nint callback, nint data, out ulong request);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_lastfm_read_account(OnlineText callback, nint data);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_lastfm_unlink();
}
