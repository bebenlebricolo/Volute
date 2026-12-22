using VoluteProtoApp.Services;

namespace VoluteProtoCore.Tests;

public sealed class UnsupportedBluetoothDeviceServiceTests
{
    private readonly UnsupportedBluetoothDeviceService _service = new();

    [Test]
    public async Task GetPairedDevicesAsync_ThrowsPlatformNotSupportedException()
    {
        var exception = await Assert.ThrowsAsync<PlatformNotSupportedException>(
            async () => await _service.GetPairedDevicesAsync());

        Assert.That(exception, Is.Not.Null);
        Assert.That(exception!.Message, Does.Contain("not implemented"));
    }

    [Test]
    public async Task DiscoverDevicesAsync_ThrowsPlatformNotSupportedException()
    {
        var exception = await Assert.ThrowsAsync<PlatformNotSupportedException>(
            async () => await _service.DiscoverDevicesAsync());

        Assert.That(exception, Is.Not.Null);
        Assert.That(exception!.Message, Does.Contain("not implemented"));
    }
}
