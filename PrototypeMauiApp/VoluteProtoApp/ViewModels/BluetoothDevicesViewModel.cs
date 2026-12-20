using System.Collections.ObjectModel;
using System.ComponentModel;
using System.Runtime.CompilerServices;
using VoluteProtoApp.Services;

namespace VoluteProtoApp.ViewModels;

public sealed class BluetoothDevicesViewModel : INotifyPropertyChanged
{
    private readonly IBluetoothDeviceService _deviceService;
    private bool _initialized;
    private bool _isBusy;
    private string _statusMessage = "Load paired devices or start a discovery.";
    private string _errorMessage = string.Empty;
    private BluetoothDeviceInfo? _selectedDevice;

    public BluetoothDevicesViewModel(IBluetoothDeviceService deviceService)
    {
        _deviceService = deviceService;
        RefreshCommand = new Command(async () => await RefreshAsync(), () => !IsBusy);
        DiscoverCommand = new Command(async () => await DiscoverAsync(), () => !IsBusy);
    }

    public event PropertyChangedEventHandler? PropertyChanged;

    public ObservableCollection<BluetoothDeviceInfo> Devices { get; } = new();
    public Command RefreshCommand { get; }
    public Command DiscoverCommand { get; }

    public bool IsBusy
    {
        get => _isBusy;
        private set
        {
            if (SetProperty(ref _isBusy, value))
            {
                RefreshCommand.ChangeCanExecute();
                DiscoverCommand.ChangeCanExecute();
            }
        }
    }

    public string StatusMessage
    {
        get => _statusMessage;
        private set => SetProperty(ref _statusMessage, value);
    }

    public string ErrorMessage
    {
        get => _errorMessage;
        private set
        {
            if (SetProperty(ref _errorMessage, value))
                OnPropertyChanged(nameof(HasError));
        }
    }

    public bool HasError => !string.IsNullOrWhiteSpace(ErrorMessage);

    public BluetoothDeviceInfo? SelectedDevice
    {
        get => _selectedDevice;
        set
        {
            if (SetProperty(ref _selectedDevice, value))
                OnPropertyChanged(nameof(SelectionSummary));
        }
    }

    public string SelectionSummary => SelectedDevice is null
        ? "No device selected."
        : $"Selected: {SelectedDevice.DisplayName} ({SelectedDevice.Id})";

    public async Task InitializeAsync()
    {
        if (_initialized)
            return;

        _initialized = true;
        await RefreshAsync();
    }

    public Task RefreshAsync() => RunExclusiveAsync(async () =>
    {
        var pairedDevices = await _deviceService.GetPairedDevicesAsync();
        ReplaceDevices(pairedDevices);
        StatusMessage = pairedDevices.Count == 0
            ? "No paired devices. Pair a HC-0x in Android settings or start a discovery."
            : $"{pairedDevices.Count} paired device(s). Start a discovery to find nearby devices.";
    });

    public Task DiscoverAsync() => RunExclusiveAsync(async () =>
    {
        var pairedDevices = await _deviceService.GetPairedDevicesAsync();
        StatusMessage = "Discovering nearby Bluetooth devices…";
        var discoveredDevices = await _deviceService.DiscoverDevicesAsync();
        var devices = pairedDevices
            .Concat(discoveredDevices)
            .GroupBy(device => device.Id)
            .Select(group => group.OrderByDescending(device => device.IsPaired).First())
            .OrderBy(device => device.DisplayName)
            .ToArray();

        ReplaceDevices(devices);
        StatusMessage = devices.Length == 0
            ? "No Bluetooth devices found."
            : $"{devices.Length} device(s) found.";
    });

    private async Task RunExclusiveAsync(Func<Task> action)
    {
        if (IsBusy)
            return;

        IsBusy = true;
        ErrorMessage = string.Empty;
        try
        {
            await action();
        }
        catch (OperationCanceledException)
        {
            StatusMessage = "Bluetooth discovery cancelled.";
        }
        catch (Exception exception)
        {
            ErrorMessage = exception.Message;
            StatusMessage = "Bluetooth operation failed.";
        }
        finally
        {
            IsBusy = false;
        }
    }

    private void ReplaceDevices(IEnumerable<BluetoothDeviceInfo> devices)
    {
        Devices.Clear();
        foreach (var device in devices)
            Devices.Add(device);

        SelectedDevice = null;
    }

    private bool SetProperty<T>(ref T field, T value, [CallerMemberName] string? propertyName = null)
    {
        if (EqualityComparer<T>.Default.Equals(field, value))
            return false;

        field = value;
        OnPropertyChanged(propertyName);
        return true;
    }

    private void OnPropertyChanged([CallerMemberName] string? propertyName = null) =>
        PropertyChanged?.Invoke(this, new PropertyChangedEventArgs(propertyName));
}
