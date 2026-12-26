import musikcore_c

/// A copied FFT frame. The first bin is DC and the Nyquist bin is omitted.
public struct Spectrum: Sendable, Equatable {
    public static let binCount = Int(MC_VISUALIZER_SPECTRUM_BINS)
    public let sampleRateHz: UInt32
    /// Decibels above a -80 dBFS floor. Values range from zero to 80.
    public let bins: [Float]

    /// Multiply a bin's zero-based index by this spacing to get its frequency.
    public var binSpacingHz: Double { Double(sampleRateHz) / Double(Self.binCount * 2) }
}

extension Context {
    /// List installed visualizers by name in display order. An empty list is valid.
    public func visualizers() throws -> [String] {
        var names: [String] = []
        try withUnsafeMutablePointer(to: &names) { output in
            try CoreError.check(
                mc_visualizer_list(
                    handle,
                    { data, values, count in
                        data!.assumingMemoryBound(to: [String].self).pointee =
                            UnsafeBufferPointer(start: values, count: count).map(copyString)
                    }, output))
        }
        return names
    }

    /// Show the visualizer at this zero-based position in `visualizers()`.
    public func showVisualizer(at index: Int) throws {
        guard index >= 0 else { throw CoreError(MC_ERROR_INVALID_ARGUMENT, "Negative visualizer index.") }
        try CoreError.check(mc_visualizer_show(handle, index))
    }

    /// Close the visible visualizer. Throws `.notFound` if none is open.
    public func hideVisualizer() throws {
        try CoreError.check(mc_visualizer_hide(handle))
    }

    /// Check whether the selected visualizer is currently visible.
    public func isVisualizerVisible() throws -> Bool {
        var visible = false
        try CoreError.check(mc_visualizer_is_visible(handle, &visible))
        return visible
    }

    /// Enable capture for this runtime. Disable it when finished to avoid extra processing.
    public func setSpectrumEnabled(_ enabled: Bool) throws {
        try CoreError.check(mc_visualizer_set_spectrum_enabled(handle, enabled))
    }

    /// Sample the latest frame. Returns nil until a frame is available. A concurrent update
    /// may throw `.busy`, in which case the view can try again on its next refresh.
    public func spectrum() throws -> Spectrum? {
        var bins = [Float](repeating: 0, count: Spectrum.binCount)
        var sampleRate: UInt32 = 0
        let result = mc_visualizer_read_spectrum(handle, &bins, Spectrum.binCount, &sampleRate)
        if result == MC_ERROR_NOT_FOUND { return nil }
        try CoreError.check(result)
        return Spectrum(sampleRateHz: sampleRate, bins: bins)
    }
}
