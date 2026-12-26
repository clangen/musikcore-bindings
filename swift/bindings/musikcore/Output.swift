import musikcore_c

/// How the playback service moves between tracks.
public enum OutputTransport: Sendable {
    case gapless, crossfade
}

/// An advertised device. Its identifier belongs to one driver.
public struct OutputDevice: Identifiable, Sendable, Equatable {
    public struct ID: Sendable, Hashable {
        public let driver: String
        public let value: String
    }

    public let id: ID
    public let name: String

    fileprivate init?(_ device: mc_output_device, driver: String) {
        guard let value = device.id, value.pointee != 0 else { return nil }
        id = ID(driver: driver, value: String(cString: value))
        name = device.name.map { String(cString: $0) } ?? ""
    }
}

/// Choose an advertised device or follow the system default for a particular driver.
public enum OutputDeviceSelection: Sendable {
    case systemDefault(driver: String)
    case device(OutputDevice)

    fileprivate var identifiers: (driver: String, device: String) {
        switch self {
        case .systemDefault(let driver): (driver, "")
        case .device(let device): (device.id.driver, device.id.value)
        }
    }
}

/// A copy of the available drivers, the inspected driver's devices and the saved transport.
public struct OutputConfiguration: Sendable, Equatable {
    public let drivers: [String]
    /// The effective driver after fallback, or the driver requested for inspection.
    public let selectedDriver: String
    public let devices: [OutputDevice]
    /// Nil when following the system default.
    public let selectedDevice: OutputDevice?
    public let transport: OutputTransport

    fileprivate init(_ value: mc_output_configuration) throws {
        drivers = UnsafeBufferPointer(start: value.drivers, count: value.driver_count).compactMap {
            $0.map { String(cString: $0) }
        }
        let driver = value.selected_driver.map { String(cString: $0) } ?? ""
        selectedDriver = driver
        devices = UnsafeBufferPointer(start: value.devices, count: value.device_count).compactMap {
            OutputDevice($0, driver: driver)
        }
        selectedDevice = OutputDevice(value.selected_device, driver: driver)
        switch value.transport {
        case MC_OUTPUT_GAPLESS: transport = .gapless
        case MC_OUTPUT_CROSSFADE: transport = .crossfade
        default: throw CoreError(MC_ERROR_UNSUPPORTED, "Unknown output transport.")
        }
    }
}

extension Context {
    /// Inspect the effective driver or preview another driver's devices without switching to it.
    public func outputConfiguration(for driver: String? = nil) throws -> OutputConfiguration {
        typealias Response = Result<OutputConfiguration, any Error>
        var response: Response = .failure(CoreError(MC_ERROR_INTERNAL, "Missing output configuration."))
        let read: mc_output_configuration_fn = { data, value in
            guard let value else { return }
            /* the native read runs inline. copy every borrowed name and ID during the callback. */
            data!.assumingMemoryBound(to: Response.self).pointee = Result {
                try OutputConfiguration(value.pointee)
            }
        }
        try withUnsafeMutablePointer(to: &response) { data in
            if let driver {
                try validateCString(driver)
                try CoreError.check(mc_output_read_driver_configuration(handle, driver, read, data))
            } else {
                try CoreError.check(mc_output_read_configuration(handle, read, data))
            }
        }
        return try response.get()
    }

    /// Select an advertised driver by name. Use `reloadOutput()` to apply settings during playback.
    public func selectOutputDriver(_ driver: String) throws {
        try validateCString(driver)
        try CoreError.check(mc_output_select_driver(handle, driver))
    }

    /// Change only the current driver's device. Throws `.notFound` if the driver changed.
    /// Use `reloadOutput()` to apply settings during playback.
    public func selectOutputDevice(_ selection: OutputDeviceSelection) throws {
        let (driver, device) = selection.identifiers
        try validateCString(driver)
        try CoreError.check(mc_output_select_device(handle, driver, device))
    }

    /// Save the driver and device together. Use `reloadOutput()` to apply settings during playback.
    public func configureOutput(_ selection: OutputDeviceSelection) throws {
        let (driver, device) = selection.identifiers
        try validateCString(driver)
        try CoreError.check(mc_output_configure(handle, driver, device))
    }

    /// Save the process-wide transition preference. Call `reloadOutput()` to apply it during playback.
    public func setOutputTransport(_ transport: OutputTransport) throws {
        try CoreError.check(
            mc_output_set_transport(transport == .gapless ? MC_OUTPUT_GAPLESS : MC_OUTPUT_CROSSFADE))
    }

    /// Ask running local playback services to reapply audio settings and restore their positions.
    public func reloadOutput() throws {
        try CoreError.check(mc_output_reload(handle))
    }
}
