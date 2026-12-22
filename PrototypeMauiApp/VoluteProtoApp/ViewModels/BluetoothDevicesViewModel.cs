using System.Collections.ObjectModel;
using System.ComponentModel;
using System.Runtime.CompilerServices;
using VoluteProtoApp.Protocol;
using VoluteProtoApp.Services;

namespace VoluteProtoApp.ViewModels;

public sealed class BluetoothDevicesViewModel : INotifyPropertyChanged
{
    private readonly IBluetoothDeviceService _deviceService;
    private readonly VoluteProtocolClient? _protocolClient;
    private bool _initialized;
    private bool _isBusy;
    private bool _isConnected;
    private string _statusMessage = "Load paired devices or start a discovery.";
    private string _errorMessage = string.Empty;
    private BluetoothDeviceInfo? _selectedDevice;

    public BluetoothDevicesViewModel(
        IBluetoothDeviceService deviceService,
        VoluteProtocolClient? protocolClient = null)
    {
        _deviceService = deviceService;
        _protocolClient = protocolClient;
        RefreshCommand = new Command(async () => await RefreshAsync(), () => !IsBusy);
        DiscoverCommand = new Command(async () => await DiscoverAsync(), () => !IsBusy);
        ConnectCommand = new Command(async () => await ConnectAsync(), () => CanConnect);
        DisconnectCommand = new Command(async () => await DisconnectAsync(), () => CanDisconnect);

        if (_protocolClient is not null)
        {
            _protocolClient.Disconnected += OnProtocolDisconnected;
            _protocolClient.Error += OnProtocolError;
        }
    }

    public event PropertyChangedEventHandler? PropertyChanged;

    public ObservableCollection<BluetoothDeviceInfo> Devices { get; } = new();
    public Command RefreshCommand { get; }
    public Command DiscoverCommand { get; }
    public Command ConnectCommand { get; }
    public Command DisconnectCommand { get; }

    public bool IsBusy
    {
        get => _isBusy;
        private set
        {
            if (SetProperty(ref _isBusy, value))
                UpdateCommandStates();
        }
    }

    public bool IsConnected
    {
        get => _isConnected;
        private set
        {
            if (SetProperty(ref _isConnected, value))
            {
                OnPropertyChanged(nameof(ConnectionStatus));
                OnPropertyChanged(nameof(CanConnect));
                OnPropertyChanged(nameof(CanDisconnect));
                UpdateCommandStates();
            }
        }
    }

    public string ConnectionStatus => IsConnected ? "Connected" : "Disconnected";
    public bool CanConnect => !IsBusy && !IsConnected && SelectedDevice is not null && _protocolClient is not null;
    public bool CanDisconnect => !IsBusy && IsConnected && _protocolClient is not null;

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
            {
                OnPropertyChanged(nameof(SelectionSummary));
                OnPropertyChanged(nameof(CanConnect));
                UpdateCommandStates();
            }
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

    public Task ConnectAsync() => RunExclusiveAsync(async () =>
    {
        var device = SelectedDevice;
        if (device is null || _protocolClient is null)
            return;

        try
        {
            StatusMessage = $"Connecting to {device.DisplayName}…";
            await _protocolClient.ConnectAsync(device.Id);
            var info = await _protocolClient.GetInfoAsync();
            await _protocolClient.SetModeAsync(WorkingMode.Auto);
            IsConnected = true;
            StatusMessage = $"Connected to {info.HardwareName} / FW {info.FirmwareVersion}. EVT|TEMP enabled.";
        }
        catch
        {
            _protocolClient.Disconnect();
            IsConnected = false;
            throw;
        }
    });

    public Task DisconnectAsync() => RunExclusiveAsync(async () =>
    {
        if (_protocolClient is null)
            return;

        await Task.Run(() => _protocolClient.Disconnect());
        IsConnected = false;
        StatusMessage = "Disconnected.";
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

    private void OnProtocolDisconnected(object? sender, EventArgs args) =>
        MainThread.BeginInvokeOnMainThread(() =>
        {
            IsConnected = false;
            StatusMessage = "Bluetooth disconnected.";
        });

    private void OnProtocolError(object? sender, ProtocolClientErrorEventArgs args) =>
        MainThread.BeginInvokeOnMainThread(() =>
        {
            ErrorMessage = args.Exception.Message;
            StatusMessage = "Protocol error.";
        });

    private void UpdateCommandStates()
    {
        RefreshCommand.ChangeCanExecute();
        DiscoverCommand.ChangeCanExecute();
        ConnectCommand.ChangeCanExecute();
        DisconnectCommand.ChangeCanExecute();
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
