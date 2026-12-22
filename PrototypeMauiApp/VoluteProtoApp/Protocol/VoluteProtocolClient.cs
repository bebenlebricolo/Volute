using System.Globalization;

namespace VoluteProtoApp.Protocol;

public sealed class VoluteProtocolClient : IDisposable
{
    private static readonly TimeSpan DefaultResponseTimeout = TimeSpan.FromSeconds(5);
    private static readonly HashSet<string> ValidRates = new(StringComparer.OrdinalIgnoreCase)
    {
        "60S", "30S", "20S", "10S", "5S", "1HZ", "2HZ", "4HZ"
    };

    private readonly IProtocolTransport _transport;
    private readonly ProtocolLineDecoder _decoder = new();
    private readonly SemaphoreSlim _commandLock = new(1, 1);
    private readonly object _pendingSync = new();
    private readonly TimeSpan _responseTimeout;
    private PendingRequest? _pending;
    private uint _nextSequence;
    private bool _disposed;

    public VoluteProtocolClient(IProtocolTransport transport, TimeSpan? responseTimeout = null)
    {
        _transport = transport ?? throw new ArgumentNullException(nameof(transport));
        _responseTimeout = responseTimeout ?? DefaultResponseTimeout;
        if (_responseTimeout <= TimeSpan.Zero)
            throw new ArgumentOutOfRangeException(nameof(responseTimeout));

        _transport.DataReceived += OnDataReceived;
        _transport.Disconnected += OnTransportDisconnected;
    }

    public bool IsConnected => _transport.IsConnected;

    public event EventHandler<TemperatureSample>? TemperatureReceived;
    public event EventHandler<ProtocolEvent>? EventReceived;
    public event EventHandler<ProtocolClientErrorEventArgs>? Error;
    public event EventHandler? Disconnected;

    public async Task ConnectAsync(string deviceId, CancellationToken cancellationToken = default)
    {
        ThrowIfDisposed();
        _decoder.Reset();
        await _transport.ConnectAsync(deviceId, cancellationToken);
    }

    public void Disconnect() => _transport.Disconnect();

    public async Task<DeviceInfo> GetInfoAsync(CancellationToken cancellationToken = default)
    {
        var response = await SendCommandAsync(VoluteCommands.GetInfo, cancellationToken: cancellationToken);
        return DeviceInfo.FromResponse(response);
    }

    public async Task<WorkingMode> SetModeAsync(WorkingMode mode, CancellationToken cancellationToken = default)
    {
        var response = await SendCommandAsync(
            VoluteCommands.SetMode,
            WorkingModeParser.ToWire(mode),
            cancellationToken);
        return WorkingModeParser.Parse(response.Payload);
    }

    public async Task<DeviceStatus> GetStatusAsync(CancellationToken cancellationToken = default)
    {
        var response = await SendCommandAsync(VoluteCommands.GetStatus, cancellationToken: cancellationToken);
        return DeviceStatus.FromResponse(response);
    }

    public async Task<bool> IsPaginatedSessionAsync(CancellationToken cancellationToken = default)
    {
        var response = await SendCommandAsync(VoluteCommands.IsPaginatedSession, cancellationToken: cancellationToken);
        return response.Payload.Trim() switch
        {
            "PAGINATED" => true,
            "NORMAL" => false,
            _ => throw new ProtocolFormatException($"Unknown session state '{response.Payload}'.")
        };
    }

    public async Task CancelPaginatedSessionAsync(CancellationToken cancellationToken = default) =>
        await SendCommandAsync(VoluteCommands.CancelPaginatedSession, cancellationToken: cancellationToken);

    public async Task<TemperatureSample> GetTemperatureAsync(
        bool uncalibrated = false,
        CancellationToken cancellationToken = default)
    {
        var command = uncalibrated ? VoluteCommands.GetTempUncal : VoluteCommands.GetTemp;
        var response = await SendCommandAsync(command, cancellationToken: cancellationToken);
        return TemperatureSample.FromResponse(response, uncalibrated);
    }

    public Task<ProtocolResponse> SetSensorRateAsync(string rate, CancellationToken cancellationToken = default) =>
        SendCommandAsync(VoluteCommands.SetSensorRate, NormalizeRate(rate), cancellationToken);

    public Task<ProtocolResponse> GetSensorRateAsync(CancellationToken cancellationToken = default) =>
        SendCommandAsync(VoluteCommands.GetSensorRate, cancellationToken: cancellationToken);

    public Task<ProtocolResponse> SetWindowSizeAsync(int size, CancellationToken cancellationToken = default)
    {
        if (size is < 1 or > 5)
            throw new ArgumentOutOfRangeException(nameof(size), "The firmware sliding window accepts values from 1 to 5.");
        return SendCommandAsync(
            VoluteCommands.SetWindowSize,
            size.ToString(CultureInfo.InvariantCulture),
            cancellationToken);
    }

    public Task<ProtocolResponse> GetWindowSizeAsync(CancellationToken cancellationToken = default) =>
        SendCommandAsync(VoluteCommands.GetWindowSize, cancellationToken: cancellationToken);

    public Task<ProtocolResponse> SetSmoothingAsync(bool enabled, CancellationToken cancellationToken = default) =>
        SendCommandAsync(VoluteCommands.SetSmoothing, enabled ? "1" : "0", cancellationToken);

    public Task<ProtocolResponse> GetSmoothingAsync(
        string? sensor = null,
        CancellationToken cancellationToken = default)
    {
        var argument = sensor?.ToUpperInvariant();
        if (argument is not null && argument is not ("TEMP1" or "TEMP2"))
            throw new ArgumentException("The sensor must be TEMP1 or TEMP2.", nameof(sensor));
        return SendCommandAsync(VoluteCommands.GetSmoothing, argument, cancellationToken);
    }

    public Task<ProtocolResponse> GetLogRateAsync(CancellationToken cancellationToken = default) =>
        SendCommandAsync(VoluteCommands.GetLogRate, cancellationToken: cancellationToken);

    public Task<ProtocolResponse> SetLogRateAsync(string rate, CancellationToken cancellationToken = default) =>
        SendCommandAsync(VoluteCommands.SetLogRate, NormalizeRate(rate), cancellationToken);

    public async Task ClearMemoryAsync(CancellationToken cancellationToken = default) =>
        await SendCommandAsync(VoluteCommands.ClearMemory, cancellationToken: cancellationToken);

    public Task<ProtocolResponse> SetTemperatureCalibrationAsync(
        double celsius,
        CancellationToken cancellationToken = default)
    {
        if (!double.IsFinite(celsius) || celsius < 0 || celsius > 1024)
            throw new ArgumentOutOfRangeException(nameof(celsius));
        return SendCommandAsync(
            VoluteCommands.SetTempCal,
            celsius.ToString("0.00", CultureInfo.InvariantCulture),
            cancellationToken);
    }

    public Task<ProtocolResponse> SetTimeAsync(uint epoch, CancellationToken cancellationToken = default) =>
        SendCommandAsync(
            VoluteCommands.SetTime,
            epoch.ToString(CultureInfo.InvariantCulture),
            cancellationToken);

    public Task<ProtocolResponse> GetTemperatureSampleAsync(
        string? addressingArguments = null,
        CancellationToken cancellationToken = default) =>
        SendCommandAsync(VoluteCommands.GetTempSample, addressingArguments, cancellationToken);

    public Task<ProtocolResponse> GetTemperatureRangeAsync(
        string? addressingArguments = null,
        CancellationToken cancellationToken = default) =>
        SendCommandAsync(VoluteCommands.GetTempRange, addressingArguments, cancellationToken);

    public Task<ProtocolResponse> NextAsync(CancellationToken cancellationToken = default) =>
        SendFrameAsync(ProtocolCodec.EncodeNext, cancellationToken);

    public Task<ProtocolResponse> SendCommandAsync(
        string commandName,
        string? arguments = null,
        CancellationToken cancellationToken = default) =>
        SendFrameAsync(sequence => ProtocolCodec.EncodeCommand(commandName, sequence, arguments), cancellationToken);

    private async Task<ProtocolResponse> SendFrameAsync(
        Func<uint, byte[]> frameFactory,
        CancellationToken cancellationToken)
    {
        ThrowIfDisposed();
        await _commandLock.WaitAsync(cancellationToken);
        try
        {
            var sequence = NextSequence();
            var frame = frameFactory(sequence);
            var completion = new TaskCompletionSource<ProtocolFrame>(TaskCreationOptions.RunContinuationsAsynchronously);
            lock (_pendingSync)
            {
                _pending = new PendingRequest(sequence, completion);
            }

            try
            {
                await _transport.SendAsync(frame, cancellationToken);
                ProtocolFrame response;
                try
                {
                    response = await completion.Task.WaitAsync(_responseTimeout, cancellationToken);
                }
                catch (TimeoutException)
                {
                    throw new TimeoutException($"No response for SEQ {sequence}; the frame may have been dropped.");
                }

                if (response.Kind == ProtocolFrameKind.Error)
                    throw new ProtocolErrorException(response.Name, response.Sequence, response.ErrorCode!);
                if (response.Kind != ProtocolFrameKind.Ok)
                    throw new ProtocolFormatException($"Unexpected response frame '{response.Kind}'.");

                return new ProtocolResponse(response.Name, response.Sequence, response.Payload);
            }
            finally
            {
                lock (_pendingSync)
                {
                    if (_pending?.Completion == completion)
                        _pending = null;
                }
            }
        }
        finally
        {
            _commandLock.Release();
        }
    }

    private uint NextSequence()
    {
        _nextSequence = _nextSequence == uint.MaxValue ? 1 : _nextSequence + 1;
        return _nextSequence;
    }

    private void OnDataReceived(object? sender, ProtocolDataReceivedEventArgs args)
    {
        foreach (var line in _decoder.Push(args.Data.Span))
        {
            try
            {
                ProcessFrame(ProtocolCodec.ParseFrame(line));
            }
            catch (Exception exception)
            {
                OnError(exception);
            }
        }
    }

    private void ProcessFrame(ProtocolFrame frame)
    {
        if (frame.Kind == ProtocolFrameKind.Event)
        {
            ProcessEvent(frame);
            return;
        }

        if (frame.Kind is not (ProtocolFrameKind.Ok or ProtocolFrameKind.Error))
        {
            OnError(new ProtocolFormatException($"Unexpected inbound frame '{frame.Kind}'."));
            return;
        }

        PendingRequest? pending;
        lock (_pendingSync)
        {
            pending = _pending;
        }

        if (pending is null || pending.Sequence != frame.Sequence)
        {
            OnError(new ProtocolFormatException($"Unsolicited response for SEQ {frame.Sequence}."));
            return;
        }

        pending.Completion.TrySetResult(frame);
    }

    private void ProcessEvent(ProtocolFrame frame)
    {
        EventReceived?.Invoke(this, new ProtocolEvent(frame.Name, frame.Payload));
        if (frame.Name != "TEMP")
            return;

        try
        {
            TemperatureReceived?.Invoke(this, TemperatureSample.FromEvent(frame.Payload));
        }
        catch (Exception exception)
        {
            OnError(exception);
        }
    }

    private void OnTransportDisconnected(object? sender, EventArgs args)
    {
        FailPending(new IOException("The Bluetooth transport was disconnected."));
        Disconnected?.Invoke(this, EventArgs.Empty);
    }

    private void FailPending(Exception exception)
    {
        PendingRequest? pending;
        lock (_pendingSync)
        {
            pending = _pending;
            _pending = null;
        }
        pending?.Completion.TrySetException(exception);
    }

    private void OnError(Exception exception) =>
        Error?.Invoke(this, new ProtocolClientErrorEventArgs(exception));

    private void ThrowIfDisposed()
    {
        if (_disposed)
            throw new ObjectDisposedException(nameof(VoluteProtocolClient));
    }

    public void Dispose()
    {
        if (_disposed)
            return;

        _disposed = true;
        _transport.DataReceived -= OnDataReceived;
        _transport.Disconnected -= OnTransportDisconnected;
        FailPending(new ObjectDisposedException(nameof(VoluteProtocolClient)));
        _transport.Disconnect();
        _transport.Dispose();
        _commandLock.Dispose();
    }

    private static string NormalizeRate(string rate)
    {
        var token = rate.Trim().ToUpperInvariant();
        if (!ValidRates.Contains(token) || token == "STOPPED")
            throw new ArgumentException($"Unsupported rate '{rate}'.", nameof(rate));
        return token;
    }

    private sealed record PendingRequest(uint Sequence, TaskCompletionSource<ProtocolFrame> Completion);
}
