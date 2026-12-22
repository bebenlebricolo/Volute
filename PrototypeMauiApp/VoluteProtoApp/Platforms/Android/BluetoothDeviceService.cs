using Android.App;
using Android.Bluetooth;
using Android.Content;
using VoluteProtoApp.Services;
using AndroidApplication = Android.App.Application;

namespace VoluteProtoApp;

public sealed class BluetoothDeviceService : IBluetoothDeviceService
{
	private static readonly TimeSpan DiscoveryTimeout = TimeSpan.FromSeconds(15);

	public async Task<IReadOnlyList<BluetoothDeviceInfo>> GetPairedDevicesAsync(CancellationToken cancellationToken = default)
	{
		await EnsurePermissionsAsync();
		cancellationToken.ThrowIfCancellationRequested();

		var adapter = GetAdapter();
		var bondedDevices = adapter.BondedDevices ?? Enumerable.Empty<BluetoothDevice>();
		return bondedDevices
			.Select(CreateDeviceInfo)
			.OrderBy(device => device.DisplayName)
			.ToArray();
	}

	public async Task<IReadOnlyList<BluetoothDeviceInfo>> DiscoverDevicesAsync(CancellationToken cancellationToken = default)
	{
		await EnsurePermissionsAsync();
		cancellationToken.ThrowIfCancellationRequested();

		var adapter = GetAdapter();
		var devices = new Dictionary<string, BluetoothDeviceInfo>();
		var finished = new TaskCompletionSource<bool>(TaskCreationOptions.RunContinuationsAsynchronously);
		using var receiver = new DiscoveryReceiver();

		receiver.DeviceFound += device =>
		{
			var info = CreateDeviceInfo(device);
			lock (devices)
			{
				devices[info.Id] = info;
			}
		};
		receiver.DiscoveryFinished += () => finished.TrySetResult(true);

		var filter = new IntentFilter();
		filter.AddAction(BluetoothDevice.ActionFound);
		filter.AddAction(BluetoothAdapter.ActionDiscoveryFinished);

		var context = AndroidApplication.Context;
		if (OperatingSystem.IsAndroidVersionAtLeast(33))
			context.RegisterReceiver(receiver, filter, ReceiverFlags.Exported);
		else
			context.RegisterReceiver(receiver, filter);

		try
		{
			if (adapter.IsDiscovering)
				adapter.CancelDiscovery();

			if (!adapter.StartDiscovery())
				throw new InvalidOperationException("Android could not start Bluetooth discovery.");

			var completedTask = await Task.WhenAny(
				finished.Task,
				Task.Delay(DiscoveryTimeout, cancellationToken));

			if (completedTask != finished.Task)
				cancellationToken.ThrowIfCancellationRequested();

			lock (devices)
			{
				return devices.Values
					.OrderBy(device => device.DisplayName)
					.ToArray();
			}
		}
		finally
		{
			if (adapter.IsDiscovering)
				adapter.CancelDiscovery();

			context.UnregisterReceiver(receiver);
		}
	}

	private static async Task EnsurePermissionsAsync()
	{
		var activity = Microsoft.Maui.ApplicationModel.Platform.CurrentActivity
			?? throw new InvalidOperationException("No current Android activity is available.");

		if (!await BluetoothPermissions.RequestAsync(activity))
		{
			throw new UnauthorizedAccessException(
				"Bluetooth permission was denied. Grant the nearby devices or location permission in Android settings.");
		}
	}

	private static BluetoothAdapter GetAdapter()
	{
		var manager = AndroidApplication.Context.GetSystemService(Context.BluetoothService) as BluetoothManager
			?? throw new InvalidOperationException("Bluetooth is not available on this device.");
		var adapter = manager.Adapter
			?? throw new InvalidOperationException("No Bluetooth adapter is available on this device.");

		if (!adapter.IsEnabled)
			throw new InvalidOperationException("Bluetooth is disabled. Enable it in Android settings and try again.");

		return adapter;
	}

	private static BluetoothDeviceInfo CreateDeviceInfo(BluetoothDevice device)
	{
		var id = device.Address ?? string.Empty;
		var name = device.Name;
		return new BluetoothDeviceInfo(
			id,
			string.IsNullOrWhiteSpace(name) ? id : name,
			device.BondState == Bond.Bonded);
	}

	private sealed class DiscoveryReceiver : BroadcastReceiver
	{
		public event Action<BluetoothDevice>? DeviceFound;
		public event Action? DiscoveryFinished;

		public override void OnReceive(Context? context, Intent? intent)
		{
			if (intent?.Action == BluetoothDevice.ActionFound)
			{
				BluetoothDevice? device;
				if (OperatingSystem.IsAndroidVersionAtLeast(33))
				{
					device = intent.GetParcelableExtra(
						BluetoothDevice.ExtraDevice,
						Java.Lang.Class.FromType(typeof(BluetoothDevice))) as BluetoothDevice;
				}
				else
				{
					device = intent.GetParcelableExtra(BluetoothDevice.ExtraDevice) as BluetoothDevice;
				}

				if (device is not null)
					DeviceFound?.Invoke(device);
			}
			else if (intent?.Action == BluetoothAdapter.ActionDiscoveryFinished)
			{
				DiscoveryFinished?.Invoke();
			}
		}
	}
}
