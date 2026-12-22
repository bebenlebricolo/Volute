using System.Text;
using VoluteProtoApp.Protocol;

namespace VoluteProtoCore.Tests;

public sealed class VoluteProtocolClientTests
{
    [Test]
    public async Task GetInfoAsync_EncodesCommandAndDecodesResponse()
    {
        var transport = new FakeProtocolTransport();
        using var client = new VoluteProtocolClient(transport, TimeSpan.FromSeconds(1));

        var pending = client.GetInfoAsync();
        Assert.That(transport.SentMessages.Single(), Is.EqualTo("CMD|GET_INFO|1\n"));
        transport.Receive("OK|GET_INFO|1|PROT=1,FW=0.1.0,HW=PICO\n");
        var info = await pending;

        Assert.That(info.ProtocolVersion, Is.EqualTo("1"));
        Assert.That(info.FirmwareVersion, Is.EqualTo("0.1.0"));
        Assert.That(info.HardwareName, Is.EqualTo("PICO"));
    }

    [Test]
    public async Task SendCommandAsync_ErrorResponse_ThrowsProtocolErrorException()
    {
        var transport = new FakeProtocolTransport();
        using var client = new VoluteProtocolClient(transport, TimeSpan.FromSeconds(1));

        var pending = client.GetTemperatureAsync();
        transport.Receive("ERR|GET_TEMP|1|NOT_FOUND\n");
        var exception = await Assert.ThrowsAsync<ProtocolErrorException>(async () => await pending);

        Assert.That(exception!.ErrorCode, Is.EqualTo("NOT_FOUND"));
        Assert.That(exception.CommandName, Is.EqualTo("GET_TEMP"));
        Assert.That(exception.Sequence, Is.EqualTo(1));
    }

    [Test]
    public async Task GetTemperatureAsync_DecodesCorrectedAndInvalidProbes()
    {
        var transport = new FakeProtocolTransport();
        using var client = new VoluteProtocolClient(transport, TimeSpan.FromSeconds(1));

        var pending = client.GetTemperatureAsync();
        transport.Receive("OK|GET_TEMP|1|TEMP1=23.50,TEMP2=NA,TIMESTAMP=8\n");
        var sample = await pending;

        Assert.That(sample.Timestamp, Is.EqualTo(8));
        Assert.That(sample.Probe1, Is.EqualTo(23.5));
        Assert.That(sample.Probe2, Is.Null);
        Assert.That(sample.IsUncalibrated, Is.False);
    }

    [Test]
    public void TemperatureReceived_ParsesEvtTemperatureAndNa()
    {
        var transport = new FakeProtocolTransport();
        using var client = new VoluteProtocolClient(transport, TimeSpan.FromSeconds(1));
        TemperatureSample? received = null;
        client.TemperatureReceived += (_, sample) => received = sample;

        transport.Receive("EVT|TEMP|4,23.50,NA\n");

        Assert.That(received, Is.Not.Null);
        Assert.That(received!.Timestamp, Is.EqualTo(4));
        Assert.That(received.Probe1, Is.EqualTo(23.5));
        Assert.That(received.Probe2, Is.Null);
    }

    [Test]
    public async Task NextAsync_UsesNextFrameAndDecodesBadState()
    {
        var transport = new FakeProtocolTransport();
        using var client = new VoluteProtocolClient(transport, TimeSpan.FromSeconds(1));

        var pending = client.NextAsync();
        Assert.That(transport.SentMessages.Single(), Is.EqualTo("NEXT|1\n"));
        transport.Receive("ERR|NEXT|1|BAD_STATE\n");
        var exception = await Assert.ThrowsAsync<ProtocolErrorException>(async () => await pending);

        Assert.That(exception!.ErrorCode, Is.EqualTo("BAD_STATE"));
        Assert.That(exception.CommandName, Is.EqualTo("NEXT"));
    }

    [Test]
    public async Task SendCommandAsync_WithoutResponse_ThrowsTimeout()
    {
        var transport = new FakeProtocolTransport();
        using var client = new VoluteProtocolClient(transport, TimeSpan.FromMilliseconds(20));

        var exception = await Assert.ThrowsAsync<TimeoutException>(
            async () => await client.SendCommandAsync("GET_INFO"));

        Assert.That(exception!.Message, Does.Contain("SEQ 1"));
    }

    [Test]
    public async Task GetStatusAsync_DecodesFlatStatusPayload()
    {
        var transport = new FakeProtocolTransport();
        using var client = new VoluteProtocolClient(transport, TimeSpan.FromSeconds(1));

        var pending = client.GetStatusAsync();
        transport.Receive("OK|GET_STATUS|1|MODE=AUTO,TEMP1_RATE=4HZ,TEMP2_RATE=4HZ,TEMP1_WINDOW=5,TEMP2_WINDOW=5,TEMP1_SMOOTH=1,TEMP2_SMOOTH=0\n");
        var status = await pending;

        Assert.That(status.Mode, Is.EqualTo(WorkingMode.Auto));
        Assert.That(status.Temperature1Rate, Is.EqualTo("4HZ"));
        Assert.That(status.Temperature1Window, Is.EqualTo(5));
        Assert.That(status.Temperature1Smoothing, Is.True);
        Assert.That(status.Temperature2Smoothing, Is.False);
    }

    private sealed class FakeProtocolTransport : IProtocolTransport
    {
        public List<string> SentMessages { get; } = new();
        public bool IsConnected { get; private set; }

        public event EventHandler<ProtocolDataReceivedEventArgs>? DataReceived;
        public event EventHandler? Disconnected;

        public Task ConnectAsync(string deviceId, CancellationToken cancellationToken = default)
        {
            IsConnected = true;
            return Task.CompletedTask;
        }

        public Task SendAsync(ReadOnlyMemory<byte> data, CancellationToken cancellationToken = default)
        {
            SentMessages.Add(Encoding.ASCII.GetString(data.Span));
            return Task.CompletedTask;
        }

        public void Disconnect()
        {
            IsConnected = false;
            Disconnected?.Invoke(this, EventArgs.Empty);
        }

        public void Dispose()
        {
        }

        public void Receive(string text) =>
            DataReceived?.Invoke(this, new ProtocolDataReceivedEventArgs(Encoding.ASCII.GetBytes(text)));
    }
}
