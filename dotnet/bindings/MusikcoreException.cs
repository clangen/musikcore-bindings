namespace Musikcore;

/// <summary>The category reported by the native runtime.</summary>
public enum Status
{
    Success = 0,
    InvalidArgument = 1,
    NotFound = 2,
    Unsupported = 3,
    Busy = 4,
    Cancelled = 5,
    Io = 6,
    Plugin = 7,
    Internal = 8,
    BufferTooSmall = 9,
    QueueFull = 10,
    StaleSnapshot = 11,
    InFlight = 12,
    OutcomeUnknown = 13,
    WrongThread = 14,
    RequestTooLarge = 15,
    LibraryMismatch = 16
}

/// <summary>A native failure with diagnostics copied into managed memory.</summary>
public sealed class MusikcoreException : Exception
{
    /// <summary>Creates an exception from a native status and optional diagnostic.</summary>
    public MusikcoreException(Status status, string? message = null)
        : base(string.IsNullOrEmpty(message) ? $"musikcore returned {status}." : message)
    {
        Status = status;
    }

    /// <summary>The native error category.</summary>
    public Status Status { get; }

    internal static void ThrowIfFailed(Status status, nint error = 0)
    {
        if (status != Status.Success)
        {
            throw new MusikcoreException(status, Interop.mc_error_get_message(error).Decode());
        }
    }
}
