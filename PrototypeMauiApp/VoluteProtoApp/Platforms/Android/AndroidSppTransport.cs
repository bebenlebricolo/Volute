using Android.App;
using Android.Bluetooth;
using Java.Util;
using VoluteProtoApp.Protocol;
using AndroidApplication = Android.App.Application;

namespace VoluteProtoApp;

public sealed class AndroidSppTransport : IProtocolTransport
{
    private static readonly UUID SppUuid = UUID.FromString("00001101-0000-1000-8000-00805F9B34FB")
        ?? throw new InvalidOperationException("The SPP UUID could not be created.");

    private readonly object _sync = new();
    private readonly SemaphoreSlim _sendLock = new(1, 1);
    private BluetoothSocket? _socket;
    private CancellationTokenSource? _readCancellation;
    private Task? _readTask;
    private long _generation;
    private bool _disposed;

    public bool IsConnected
    {
        get
        {
            lock (_sync)
            {
                return _socket?.IsConnected == true;
            }
        }
    }

    public event EventHandler<ProtocolDataReceivedEventArgs>? DataReceived;
    public event EventHandler? Disconnected;

    public async Task ConnectAsync(string deviceId, CancellationToken cancellationToken = default)
    {
        ThrowIfDisposed();
        if (string.IsNullOrWhiteSpace(deviceId))
            throw new ArgumentException("A Bluetooth device address is required.", nameof(deviceId));

        Disconnect();
        await EnsurePermissionsAsync();
        var adapter = GetAdapter();
        if (adapter.IsDiscovering)
            adapter.CancelDiscovery();

        var device = adapter.GetRemoteDevice(deviceId)
            ?? throw new InvalidOperationException($"No Bluetooth device exists for address '{deviceId}'.");
        var socket = device.CreateRfcommSocketToServiceRecord(SppUuid)
            ?? throw new InvalidOperationException("The SPP socket could not be created.");
        try
        {
            await Task.Run(() => socket.Connect(), cancellationToken);
            cancellationToken.ThrowIfCancellationRequested();

            var readCancellation = new CancellationTokenSource();
            lock (_sync)
            {
                _socket = socket;
                _readCancellation = readCancellation;
                _generation++;
                var generation = _generation;
                _readTask = Task.Run(() => ReadLoopAsync(socket, readCancellation.Token, generation));
            }
        }
        catch
        {
            socket.Dispose();
            throw;
        }
    }

    public async Task SendAsync(ReadOnlyMemory<byte> data, CancellationToken cancellationToken = default)
    {
        ThrowIfDisposed();
        BluetoothSocket socket;
        lock (_sync)
        {
            socket = _socket ?? throw new InvalidOperationException("The SPP transport is not connected.");
        }

        if (!socket.IsConnected)
            throw new InvalidOperationException("The SPP socket is not connected.");

        await _sendLock.WaitAsync(cancellationToken);
        try
        {
            var output = socket.OutputStream
                ?? throw new InvalidOperationException("The SPP output stream is unavailable.");
            var buffer = data.ToArray();
            await Task.Run(() =>
            {
                output.Write(buffer, 0, buffer.Length);
                output.Flush();
            }, cancellationToken);
        }
        finally
        {
            _sendLock.Release();
        }
    }

    public void Disconnect()
    {
        BluetoothSocket? socket;
        CancellationTokenSource? readCancellation;
        Task? readTask;
        bool wasConnected;
        lock (_sync)
        {
            wasConnected = _socket is not null;
            socket = _socket;
            readCancellation = _readCancellation;
            readTask = _readTask;
            _socket = null;
            _readCancellation = null;
            _readTask = null;
            _generation++;
        }

        readCancellation?.Cancel();
        try
        {
            socket?.Close();
        }
        catch (Exception)
        {
            // The socket may already have been closed by the remote peer.
        }
        socket?.Dispose();

        try
        {
            readTask?.Wait(TimeSpan.FromSeconds(1));
        }
        catch (AggregateException)
        {
            // The read loop reports transport failures through Disconnected.
        }
        readCancellation?.Dispose();

        if (wasConnected)
            Disconnected?.Invoke(this, EventArgs.Empty);
    }

    public void Dispose()
    {
        if (_disposed)
            return;
        _disposed = true;
        Disconnect();
        _sendLock.Dispose();
    }

    private async Task ReadLoopAsync(BluetoothSocket socket, CancellationToken cancellationToken, long generation)
    {
        try
        {
            var input = socket.InputStream
                ?? throw new InvalidOperationException("The SPP input stream is unavailable.");
            var buffer = new byte[1024];
            while (!cancellationToken.IsCancellationRequested && socket.IsConnected)
            {
                var read = await Task.Run(() => input.Read(buffer, 0, buffer.Length), cancellationToken);
                if (read <= 0)
                    break;

                var data = new byte[read];
                Array.Copy(buffer, data, read);
                DataReceived?.Invoke(this, new ProtocolDataReceivedEventArgs(data));
            }
        }
        catch (OperationCanceledException)
        {
        }
        catch (Exception)
        {
            // Closing the socket is the cancellation mechanism for a blocked read.
        }
        finally
        {
            bool isCurrentGeneration;
            lock (_sync)
            {
                isCurrentGeneration = _generation == generation;
            }
            if (isCurrentGeneration)
                Disconnected?.Invoke(this, EventArgs.Empty);
        }
    }

    private static async Task EnsurePermissionsAsync()
    {
        var activity = Microsoft.Maui.ApplicationModel.Platform.CurrentActivity
            ?? throw new InvalidOperationException("No current Android activity is available.");
        if (!await BluetoothPermissions.RequestAsync(activity))
            throw new UnauthorizedAccessException("Bluetooth permission was denied.");
    }

    private static BluetoothAdapter GetAdapter()
    {
        var manager = AndroidApplication.Context.GetSystemService(Android.Content.Context.BluetoothService) as BluetoothManager
            ?? throw new InvalidOperationException("Bluetooth is not available on this device.");
        var adapter = manager.Adapter
            ?? throw new InvalidOperationException("No Bluetooth adapter is available on this device.");
        if (!adapter.IsEnabled)
            throw new InvalidOperationException("Bluetooth is disabled. Enable it in Android settings and try again.");
        return adapter;
    }

    private void ThrowIfDisposed()
    {
        if (_disposed)
            throw new ObjectDisposedException(nameof(AndroidSppTransport));
    }
}
