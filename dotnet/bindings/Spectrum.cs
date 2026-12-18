using static Musikcore.Interop;
using static Musikcore.MusikcoreException;

namespace Musikcore;

public sealed unsafe partial class Context
{
    /// <summary>The number of bins copied by a spectrum read.</summary>
    public const int SpectrumBinCount = 256;

    /// <summary>Starts or stops collecting playback spectrum data.</summary>
    public void EnableSpectrum(bool enabled = true)
    {
        var context = DangerousGetHandle();
        ThrowIfFailed(mc_visualizer_set_spectrum_enabled(context, enabled ? (byte)1 : (byte)0));
    }

    /// <summary>
    /// Copies the latest spectrum into the supplied buffer and returns its sample rate in Hz.
    /// Returns false if no frame is ready or a concurrent frame update interrupted the copy.
    /// Bins are spaced at the sample rate divided by 512 and are measured in dB above -80 dBFS.
    /// </summary>
    public bool TryReadSpectrum(Span<float> bins, out uint sampleRate)
    {
        var context = DangerousGetHandle();
        ArgumentOutOfRangeException.ThrowIfLessThan(bins.Length, SpectrumBinCount, nameof(bins));
        uint rate = 0;
        fixed (float* buffer = bins)
        {
            var status = mc_visualizer_read_spectrum(context, buffer, (nuint)bins.Length, &rate);
            if (status is not (Status.NotFound or Status.Busy))
            {
                ThrowIfFailed(status);
                sampleRate = rate;
                return true;
            }
        }

        sampleRate = 0;
        return false;
    }
}
