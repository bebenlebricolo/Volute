namespace VoluteProtoApp.Protocol;

public sealed class ProtocolDataReceivedEventArgs : EventArgs
{
    public ProtocolDataReceivedEventArgs(ReadOnlyMemory<byte> data)
    {
        Data = data;
    }

    public ReadOnlyMemory<byte> Data { get; }
}

public interface IProtocolTransport : IDisposable
{
    bool IsConnected { get; }
    event EventHandler<ProtocolDataReceivedEventArgs>? DataReceived;
    event EventHandler? Disconnected;

    Task ConnectAsync(string deviceId, CancellationToken cancellationToken = default);
    Task SendAsync(ReadOnlyMemory<byte> data, CancellationToken cancellationToken = default);
    void Disconnect();
}
