using System.Collections.ObjectModel;
using System.ComponentModel;
using System.Runtime.CompilerServices;
using LiveChartsCore;
using LiveChartsCore.Defaults;
using LiveChartsCore.Kernel;
using LiveChartsCore.SkiaSharpView;
using LiveChartsCore.SkiaSharpView.Painting;
using SkiaSharp;
using VoluteProtoApp.Protocol;

namespace VoluteProtoApp.ViewModels;

public class ChartPageViewModel : INotifyPropertyChanged
{
    private static readonly double[] FakeTemperatures =
    {
        19.4, 19.8, 20.1, 20.0, 20.6, 21.2,
        21.8, 22.4, 23.1, 23.8, 24.2, 24.0,
        23.5, 22.9, 22.2, 21.7, 21.1, 20.8,
        20.4, 20.9, 21.5, 22.0, 21.6, 21.0
    };

    private readonly VoluteProtocolClient? _client;
    private readonly TemperatureSeriesBuilder _samples = new();
    private readonly ObservableCollection<ObservablePoint> _probe1Values = new();
    private readonly ObservableCollection<ObservablePoint> _probe2Values = new();
    private ISeries[] _series = Array.Empty<ISeries>();
    private Axis[] _xAxes = Array.Empty<Axis>();
    private Axis[] _yAxes = Array.Empty<Axis>();
    private AppTheme _theme;
    private bool _isAttached;

    public ChartPageViewModel(AppTheme theme)
    {
        _theme = theme;
        AddFakeSamples();
        ApplyTheme(theme);
    }

    public ChartPageViewModel(VoluteProtocolClient client, AppTheme theme)
    {
        _client = client ?? throw new ArgumentNullException(nameof(client));
        _theme = theme;
        ApplyTheme(theme);
    }

    public event PropertyChangedEventHandler? PropertyChanged;

    public ISeries[] Series
    {
        get => _series;
        private set => SetProperty(ref _series, value);
    }

    public Axis[] XAxes
    {
        get => _xAxes;
        private set => SetProperty(ref _xAxes, value);
    }

    public Axis[] YAxes
    {
        get => _yAxes;
        private set => SetProperty(ref _yAxes, value);
    }

    public IReadOnlyList<TemperatureChartPoint> Samples => _samples.Points;
    public int SampleCount => _samples.Points.Count;
    public string DataStatus => _client is null
        ? $"Fake data / {SampleCount} samples"
        : $"{SampleCount} samples received";

    public void Attach()
    {
        if (_isAttached)
            return;

        _isAttached = true;
        if (_client is not null)
            _client.TemperatureReceived += OnTemperatureReceived;
    }

    public void Detach()
    {
        if (!_isAttached)
            return;

        if (_client is not null)
            _client.TemperatureReceived -= OnTemperatureReceived;
        _isAttached = false;
    }

    public void AddTemperatureSample(TemperatureSample sample)
    {
        var update = _samples.Add(sample);
        if (update.Added is null)
            return;

        if (update.Removed is not null)
        {
            if (_probe1Values.Count > 0)
                _probe1Values.RemoveAt(0);
            if (_probe2Values.Count > 0)
                _probe2Values.RemoveAt(0);
        }

        _probe1Values.Add(CreatePoint(update.Added, point => point.Probe1));
        _probe2Values.Add(CreatePoint(update.Added, point => point.Probe2));

        OnPropertyChanged(nameof(SampleCount));
        OnPropertyChanged(nameof(DataStatus));
    }

    public void ClearSamples()
    {
        _samples.Clear();
        RebuildSeries();
    }

    public void ApplyTheme(AppTheme theme)
    {
        _theme = theme;
        RebuildSeries();
    }

    private void OnTemperatureReceived(object? sender, TemperatureSample sample) =>
        MainThread.BeginInvokeOnMainThread(() => AddTemperatureSample(sample));

    private void AddFakeSamples()
    {
        for (var index = 0; index < FakeTemperatures.Length; index++)
        {
            _samples.Add(new TemperatureSample(
                (uint)index,
                FakeTemperatures[index],
                FakeTemperatures[index] + 0.5));
        }
    }

    private void RebuildSeries()
    {
        var isDark = _theme == AppTheme.Dark;
        var accent1 = isDark ? new SKColor(0xA5, 0xB4, 0xFC) : new SKColor(0x63, 0x66, 0xF1);
        var accent2 = isDark ? new SKColor(0x5E, 0xEA, 0xD4) : new SKColor(0x0F, 0xA5, 0x8A);
        var text = isDark ? new SKColor(0x94, 0xA3, 0xB8) : new SKColor(0x64, 0x74, 0x8B);
        var grid = isDark ? new SKColor(0x33, 0x41, 0x55) : new SKColor(0xE2, 0xE8, 0xF0);

        SynchronizeValues();
        Series = new ISeries[]
        {
            CreateLineSeries("TEMP1", _probe1Values, accent1),
            CreateLineSeries("TEMP2", _probe2Values, accent2)
        };
        XAxes = new[] { CreateAxis("Uptime (s)", text, grid) };
        YAxes = new[] { CreateAxis("Temperature (°C)", text, grid) };

        OnPropertyChanged(nameof(SampleCount));
        OnPropertyChanged(nameof(DataStatus));
    }

    private void SynchronizeValues()
    {
        _probe1Values.Clear();
        _probe2Values.Clear();
        foreach (var point in _samples.Points)
        {
            _probe1Values.Add(CreatePoint(point, item => item.Probe1));
            _probe2Values.Add(CreatePoint(point, item => item.Probe2));
        }
    }

    private static ObservablePoint CreatePoint(
        TemperatureChartPoint point,
        Func<TemperatureChartPoint, double?> selector) =>
        new(point.TimestampSeconds, selector(point) ?? double.NaN);

    private static ISeries CreateLineSeries(
        string name,
        ObservableCollection<ObservablePoint> values,
        SKColor color)
    {
        var paint = new SolidColorPaint(color) { StrokeThickness = 3 };
        return new LineSeries<ObservablePoint>
        {
            Name = name,
            Values = values,
            Mapping = (point, _) => new Coordinate(point.X ?? double.NaN, point.Y ?? double.NaN),
            Stroke = paint,
            Fill = null,
            GeometrySize = 6,
            GeometryFill = paint,
            GeometryStroke = paint
        };
    }

    private static Axis CreateAxis(string name, SKColor text, SKColor grid) =>
        new()
        {
            Name = name,
            NamePaint = new SolidColorPaint(text),
            LabelsPaint = new SolidColorPaint(text),
            SeparatorsPaint = new SolidColorPaint(grid) { StrokeThickness = 1 },
            NameTextSize = 16,
            TextSize = 13
        };

    private bool SetProperty<T>(ref T field, T value, [CallerMemberName] string? propertyName = null)
    {
        if (EqualityComparer<T>.Default.Equals(field, value))
            return false;

        field = value;
        OnPropertyChanged(propertyName);
        return true;
    }

    private void OnPropertyChanged([CallerMemberName] string? propertyName = null) =>
        PropertyChanged?.Invoke(this, new PropertyChangedEventArgs(propertyName));
}
