namespace VoluteProtoApp.Services;

public sealed class UnsupportedBluetoothDeviceService : IBluetoothDeviceService
{
	private static PlatformNotSupportedException CreateException() =>
		new("Bluetooth device listing is not implemented for this target yet. Android Classic SPP is the current prototype target.");

	public Task<IReadOnlyList<BluetoothDeviceInfo>> GetPairedDevicesAsync(CancellationToken cancellationToken = default) =>
		Task.FromException<IReadOnlyList<BluetoothDeviceInfo>>(CreateException());

	public Task<IReadOnlyList<BluetoothDeviceInfo>> DiscoverDevicesAsync(CancellationToken cancellationToken = default) =>
		Task.FromException<IReadOnlyList<BluetoothDeviceInfo>>(CreateException());
}
