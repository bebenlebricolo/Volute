namespace VoluteProtoApp.Protocol;

public sealed record TemperatureChartPoint(
    double TimestampSeconds,
    double? Probe1,
    double? Probe2);

public sealed record TemperatureSeriesUpdate(
    TemperatureChartPoint? Added,
    TemperatureChartPoint? Removed);

public sealed class TemperatureSeriesBuilder
{
    private const uint TimestampWrap = 65536;
    private readonly List<TemperatureChartPoint> _points = new();
    private readonly int _capacity;
    private ulong _wrapOffset;
    private uint? _lastRawTimestamp;
    private ulong? _lastUnwrappedTimestamp;

    public TemperatureSeriesBuilder(int capacity = 7200)
    {
        if (capacity <= 0)
            throw new ArgumentOutOfRangeException(nameof(capacity));
        _capacity = capacity;
    }

    public IReadOnlyList<TemperatureChartPoint> Points => _points;

    public TemperatureSeriesUpdate Add(TemperatureSample sample)
    {
        ArgumentNullException.ThrowIfNull(sample);

        if (_lastRawTimestamp is uint previousRaw
            && sample.Timestamp < previousRaw
            && previousRaw - sample.Timestamp > TimestampWrap / 2)
        {
            _wrapOffset += TimestampWrap;
        }

        var unwrapped = sample.Timestamp + _wrapOffset;
        if (_lastUnwrappedTimestamp is ulong previous && unwrapped <= previous)
            return new TemperatureSeriesUpdate(null, null);

        var point = new TemperatureChartPoint(
            unwrapped * 0.25,
            sample.Probe1,
            sample.Probe2);
        _points.Add(point);

        TemperatureChartPoint? removed = null;
        if (_points.Count > _capacity)
        {
            removed = _points[0];
            _points.RemoveAt(0);
        }

        _lastRawTimestamp = sample.Timestamp;
        _lastUnwrappedTimestamp = unwrapped;
        return new TemperatureSeriesUpdate(point, removed);
    }

    public void Clear()
    {
        _points.Clear();
        _wrapOffset = 0;
        _lastRawTimestamp = null;
        _lastUnwrappedTimestamp = null;
    }
}
