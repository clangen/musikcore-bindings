import musikcore_c

/// Select which normalization tags to apply on subsequent track loads.
public enum ReplayGain: Sendable {
    case disabled, track, album
}

/// Process-wide preferences for subsequent track loads.
public struct GainSettings: Sendable, Equatable {
    public let preampDB: Double
    public let replayGain: ReplayGain
}

/// Copied settings in ascending frequency order, including when the equalizer is bypassed.
public struct EqualizerState: Sendable, Equatable {
    public struct Band: Sendable, Equatable {
        public let frequencyHz: UInt32
        public let gainDB: Double
    }

    public static let bandCount = Int(MC_EQUALIZER_BAND_COUNT)
    public let isEnabled: Bool
    public let bands: [Band]
}

extension Context {
    /// Read the configured preamp and ReplayGain mode.
    public func gainSettings() throws -> GainSettings {
        var value = mc_playback_gain_settings()
        try CoreError.check(mc_playback_get_gain_settings(&value))
        let mode: ReplayGain
        switch value.replay_gain {
        case MC_REPLAY_GAIN_DISABLED: mode = .disabled
        case MC_REPLAY_GAIN_TRACK: mode = .track
        case MC_REPLAY_GAIN_ALBUM: mode = .album
        default: throw CoreError(MC_ERROR_UNSUPPORTED, "Unknown ReplayGain mode.")
        }
        return GainSettings(preampDB: value.preamp_db, replayGain: mode)
    }

    /// Save a finite preamp adjustment from -20 to +20 dB for future track loads.
    public func setPreamp(decibels: Double) throws {
        try CoreError.check(mc_playback_set_preamp(decibels))
    }

    /// Persist the process-wide normalization mode for future track loads.
    public func setReplayGain(_ mode: ReplayGain) throws {
        let value: mc_replay_gain_mode =
            switch mode {
            case .disabled: MC_REPLAY_GAIN_DISABLED
            case .track: MC_REPLAY_GAIN_TRACK
            case .album: MC_REPLAY_GAIN_ALBUM
            }
        try CoreError.check(mc_playback_set_replay_gain(value))
    }

    /// Read the current bands. Throws `.unsupported` if the equalizer plugin is unavailable.
    public func equalizer() throws -> EqualizerState {
        var value = mc_swift_equalizer_state()
        try CoreError.check(mc_equalizer_get_state(handle, &value))
        let bands = (0..<EqualizerState.bandCount).map { index in
            let band = mc_swift_equalizer_band(&value, index)
            return EqualizerState.Band(frequencyHz: band.frequency, gainDB: band.gain)
        }
        return EqualizerState(isEnabled: value.enabled, bands: bands)
    }

    /// Enable or bypass equalization while retaining the stored gains.
    public func setEqualizerEnabled(_ enabled: Bool) throws {
        try CoreError.check(mc_equalizer_set_enabled(handle, enabled))
    }

    /// Set exactly `EqualizerState.bandCount` finite gains in ascending frequency order.
    /// Each gain must be between -20 and +20 dB.
    public func setEqualizerGains(decibels: [Double]) throws {
        try CoreError.check(mc_equalizer_set_gains(handle, decibels, decibels.count))
    }

    /// Each observer receives an initial signal and coalesced changes on the main actor.
    /// Call `equalizer()` on each signal. Cancelling a stream leaves other observers active.
    public func equalizerChanges() throws -> AsyncStream<Void> {
        try equalizerObservers.listen(initial: ()) { data, listener in
            mc_equalizer_register_listener(
                handle,
                { data, event in
                    guard event?.pointee.type == MC_EQUALIZER_CHANGED else { return }
                    let observers = Unmanaged<Observers<Void>>.fromOpaque(data!).takeUnretainedValue()
                    MainActor.assumeIsolated { observers.yield(()) }
                }, data, &listener)
        }
    }
}
