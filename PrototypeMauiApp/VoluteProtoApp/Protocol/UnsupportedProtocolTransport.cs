namespace VoluteProtoApp.Protocol;

public sealed class UnsupportedProtocolTransport : IProtocolTransport
{
    public bool IsConnected => false;

    public event EventHandler<ProtocolDataReceivedEventArgs>? DataReceived
    {
        add { }
        remove { }
    }

    public event EventHandler? Disconnected
    {
        add { }
        remove { }
    }

    public Task ConnectAsync(string deviceId, CancellationToken cancellationToken = default) =>
        Task.FromException(CreateException());

    public Task SendAsync(ReadOnlyMemory<byte> data, CancellationToken cancellationToken = default) =>
        Task.FromException(CreateException());

    public void Disconnect()
    {
    }

    public void Dispose()
    {
    }

    private static PlatformNotSupportedException CreateException() =>
        new("The Volute protocol transport is currently implemented only for Android Classic SPP.");
}
