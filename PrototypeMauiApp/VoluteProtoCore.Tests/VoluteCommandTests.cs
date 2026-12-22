using System.Text;
using VoluteProtoApp.Protocol;

namespace VoluteProtoCore.Tests;

public sealed class VoluteCommandTests
{
    [Test]
    public async Task ConfigurationCommands_EncodeExpectedWireFrames()
    {
        var transport = new RecordingTransport();
        using var client = new VoluteProtocolClient(transport, TimeSpan.FromSeconds(1));

        Assert.That(await client.SetModeAsync(WorkingMode.Server), Is.EqualTo(WorkingMode.Server));
        Assert.That(await client.IsPaginatedSessionAsync(), Is.False);
        await client.CancelPaginatedSessionAsync();
        await client.SetSensorRateAsync("4hz");
        await client.GetSensorRateAsync();
        await client.SetWindowSizeAsync(3);
        await client.GetWindowSizeAsync();
        await client.SetSmoothingAsync(true);
        await client.GetSmoothingAsync("temp1");
        await client.GetLogRateAsync();
        await client.SetLogRateAsync("1hz");
        await client.ClearMemoryAsync();
        await client.SetTemperatureCalibrationAsync(23.5);
        await client.SetTimeAsync(123);
        await client.GetTemperatureSampleAsync("IDX=4");
        await client.GetTemperatureRangeAsync("REF=NEWEST,N=2");
        var uncalibrated = await client.GetTemperatureAsync(uncalibrated: true);

        Assert.That(uncalibrated.IsUncalibrated, Is.True);
        Assert.That(uncalibrated.Probe1, Is.EqualTo(23.25));
        Assert.That(uncalibrated.Probe2, Is.Null);
        Assert.That(transport.SentMessages, Is.EqualTo(new[]
        {
            "CMD|SET_MODE|1|SERVER\n",
            "CMD|IS_PAGINATED_SESSION|2\n",
            "CMD|CANCEL_PAGINATED_SESSION|3\n",
            "CMD|SET_SENSOR_RATE|4|4HZ\n",
            "CMD|GET_SENSOR_RATE|5\n",
            "CMD|SET_WINDOW_SIZE|6|3\n",
            "CMD|GET_WINDOW_SIZE|7\n",
            "CMD|SET_SMOOTHING|8|1\n",
            "CMD|GET_SMOOTHING|9|TEMP1\n",
            "CMD|GET_LOG_RATE|10\n",
            "CMD|SET_LOG_RATE|11|1HZ\n",
            "CMD|CLEAR_MEMORY|12\n",
            "CMD|SET_TEMP_CAL|13|23.50\n",
            "CMD|SET_TIME|14|123\n",
            "CMD|GET_TEMP_SAMPLE|15|IDX=4\n",
            "CMD|GET_TEMP_RANGE|16|REF=NEWEST,N=2\n",
            "CMD|GET_TEMP_UNCAL|17\n"
        }));
    }

    private sealed class RecordingTransport : IProtocolTransport
    {
        public List<string> SentMessages { get; } = new();
        public bool IsConnected => true;

        public event EventHandler<ProtocolDataReceivedEventArgs>? DataReceived;
        public event EventHandler? Disconnected
        {
            add { }
            remove { }
        }

        public Task ConnectAsync(string deviceId, CancellationToken cancellationToken = default) =>
            Task.CompletedTask;

        public Task SendAsync(ReadOnlyMemory<byte> data, CancellationToken cancellationToken = default)
        {
            var message = Encoding.ASCII.GetString(data.Span);
            SentMessages.Add(message);
            var fields = message.TrimEnd('\r', '\n').Split('|');
            var name = fields[1];
            var sequence = fields[2];
            var response = name switch
            {
                "SET_MODE" => $"OK|{name}|{sequence}|SERVER\n",
                "IS_PAGINATED_SESSION" => $"OK|{name}|{sequence}|NORMAL\n",
                "GET_TEMP_UNCAL" => $"OK|{name}|{sequence}|TUNCAL1=23.25,TUNCAL2=NA,TIMESTAMP=9\n",
                _ => $"OK|{name}|{sequence}|\n"
            };
            DataReceived?.Invoke(this, new ProtocolDataReceivedEventArgs(Encoding.ASCII.GetBytes(response)));
            return Task.CompletedTask;
        }

        public void Disconnect()
        {
        }

        public void Dispose()
        {
        }
    }
}
