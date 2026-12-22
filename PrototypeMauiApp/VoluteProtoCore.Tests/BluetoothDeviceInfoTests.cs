using VoluteProtoApp.Services;

namespace VoluteProtoCore.Tests;

public sealed class BluetoothDeviceInfoTests
{
    [Test]
    public void DisplayName_UsesNameAndPairedLabelWhenAvailable()
    {
        var device = new BluetoothDeviceInfo("AA", "HC-05", true);

        Assert.That(device.DisplayName, Is.EqualTo("HC-05"));
        Assert.That(device.PairingLabel, Is.EqualTo("Paired"));
    }

    [Test]
    public void DisplayName_FallsBackToIdAndNearbyLabelWhenNameIsMissing()
    {
        var device = new BluetoothDeviceInfo("BB", " ", false);

        Assert.That(device.DisplayName, Is.EqualTo("BB"));
        Assert.That(device.PairingLabel, Is.EqualTo("Nearby"));
    }
}
