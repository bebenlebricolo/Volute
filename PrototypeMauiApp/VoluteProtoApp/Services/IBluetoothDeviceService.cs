namespace VoluteProtoApp.Services;

public interface IBluetoothDeviceService
{
	Task<IReadOnlyList<BluetoothDeviceInfo>> GetPairedDevicesAsync(CancellationToken cancellationToken = default);
	Task<IReadOnlyList<BluetoothDeviceInfo>> DiscoverDevicesAsync(CancellationToken cancellationToken = default);
}
