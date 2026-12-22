using VoluteProtoApp.Protocol;

namespace VoluteProtoCore.Tests;

public sealed class TemperatureSeriesBuilderTests
{
    [Test]
    public void Add_UnwrapsTimestampAndPreservesInvalidProbes()
    {
        var builder = new TemperatureSeriesBuilder();

        builder.Add(new TemperatureSample(65534, 20.0, null));
        builder.Add(new TemperatureSample(65535, 20.5, 21.0));
        builder.Add(new TemperatureSample(0, 21.5, null));
        builder.Add(new TemperatureSample(1, 22.0, 22.5));

        Assert.That(builder.Points.Select(point => point.TimestampSeconds), Is.EqualTo(
            new[] { 16383.5, 16383.75, 16384.0, 16384.25 }));
        Assert.That(builder.Points[0].Probe2, Is.Null);
        Assert.That(builder.Points[2].Probe2, Is.Null);
    }

    [Test]
    public void Add_IgnoresDuplicateAndOutOfOrderSamples()
    {
        var builder = new TemperatureSeriesBuilder();
        builder.Add(new TemperatureSample(10, 20.0, 21.0));
        builder.Add(new TemperatureSample(10, 99.0, 99.0));
        builder.Add(new TemperatureSample(9, 88.0, 88.0));

        Assert.That(builder.Points, Has.Count.EqualTo(1));
        Assert.That(builder.Points[0].Probe1, Is.EqualTo(20.0));
    }

    [Test]
    public void Add_EnforcesCapacityAndClearResetsWrapState()
    {
        var builder = new TemperatureSeriesBuilder(capacity: 2);
        builder.Add(new TemperatureSample(65535, 1.0, 1.0));
        builder.Add(new TemperatureSample(0, 2.0, 2.0));
        var update = builder.Add(new TemperatureSample(1, 3.0, 3.0));

        Assert.That(update.Added!.Probe1, Is.EqualTo(3.0));
        Assert.That(update.Removed!.Probe1, Is.EqualTo(1.0));
        Assert.That(builder.Points, Has.Count.EqualTo(2));
        Assert.That(builder.Points[0].Probe1, Is.EqualTo(2.0));

        builder.Clear();
        builder.Add(new TemperatureSample(2, 4.0, 4.0));
        Assert.That(builder.Points.Single().TimestampSeconds, Is.EqualTo(0.5));
    }
}
