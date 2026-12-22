using System.Text;
using Moq;
using VoluteProtoApp.Protocol;
using VoluteProtoApp.Services;
using VoluteProtoApp.ViewModels;

namespace VoluteProtoCore.Tests;

public sealed class BluetoothDevicesViewModelConnectionTests
{
    [Test]
    public async Task ConnectAsync_ConnectsReadsInfoAndEnablesAutoTelemetry()
    {
        var transport = new FakeTransport();
        using var client = new VoluteProtocolClient(transport, TimeSpan.FromSeconds(1));
        var viewModel = new BluetoothDevicesViewModel(
            new Mock<IBluetoothDeviceService>().Object,
            client);
        viewModel.SelectedDevice = new BluetoothDeviceInfo("AA", "HC-05", true);

        await viewModel.ConnectAsync();

        Assert.That(viewModel.IsConnected, Is.True);
        Assert.That(viewModel.ConnectionStatus, Is.EqualTo("Connected"));
        Assert.That(viewModel.HasError, Is.False);
        Assert.That(viewModel.IsBusy, Is.False);
        Assert.That(viewModel.StatusMessage, Does.Contain("PICO"));
        Assert.That(transport.SentMessages, Is.EqualTo(new[]
        {
            "CMD|GET_INFO|1\n",
            "CMD|SET_MODE|2|AUTO\n"
        }));
    }

    [Test]
    public void ConnectCommand_RequiresASelectedDevice()
    {
        using var client = new VoluteProtocolClient(new FakeTransport());
        var viewModel = new BluetoothDevicesViewModel(
            new Mock<IBluetoothDeviceService>().Object,
            client);

        Assert.That(viewModel.CanConnect, Is.False);
        Assert.That(viewModel.ConnectCommand.CanExecute(null), Is.False);

        viewModel.SelectedDevice = new BluetoothDeviceInfo("AA", "HC-05", true);

        Assert.That(viewModel.CanConnect, Is.True);
        Assert.That(viewModel.ConnectCommand.CanExecute(null), Is.True);
        Assert.That(viewModel.DisconnectCommand.CanExecute(null), Is.False);
    }

    private sealed class FakeTransport : IProtocolTransport
    {
        public List<string> SentMessages { get; } = new();
        public bool IsConnected { get; private set; }

        public event EventHandler<ProtocolDataReceivedEventArgs>? DataReceived;
        public event EventHandler? Disconnected
        {
            add { }
            remove { }
        }

        public Task ConnectAsync(string deviceId, CancellationToken cancellationToken = default)
        {
            IsConnected = true;
            return Task.CompletedTask;
        }

        public Task SendAsync(ReadOnlyMemory<byte> data, CancellationToken cancellationToken = default)
        {
            var message = Encoding.ASCII.GetString(data.Span);
            SentMessages.Add(message);
            var fields = message.TrimEnd('\r', '\n').Split('|');
            var name = fields[1];
            var sequence = fields[2];
            var response = name switch
            {
                "GET_INFO" => $"OK|GET_INFO|{sequence}|PROT=1,FW=0.1.0,HW=PICO\n",
                "SET_MODE" => $"OK|SET_MODE|{sequence}|AUTO\n",
                _ => $"ERR|{name}|{sequence}|UNKNOWN_CMD\n"
            };
            DataReceived?.Invoke(this, new ProtocolDataReceivedEventArgs(Encoding.ASCII.GetBytes(response)));
            return Task.CompletedTask;
        }

        public void Disconnect() => IsConnected = false;

        public void Dispose()
        {
        }
    }
}
