using System.ComponentModel;
using System.Runtime.CompilerServices;
using LiveChartsCore;
using LiveChartsCore.SkiaSharpView;
using LiveChartsCore.SkiaSharpView.Painting;
using SkiaSharp;

namespace VoluteProtoApp.ViewModels;

public class ChartPageViewModel : INotifyPropertyChanged
{
    private static readonly double[] Temperatures =
    {
        19.4, 19.8, 20.1, 20.0, 20.6, 21.2,
        21.8, 22.4, 23.1, 23.8, 24.2, 24.0,
        23.5, 22.9, 22.2, 21.7, 21.1, 20.8,
        20.4, 20.9, 21.5, 22.0, 21.6, 21.0
    };

    private ISeries[] _series = Array.Empty<ISeries>();
    private Axis[] _xAxes = Array.Empty<Axis>();
    private Axis[] _yAxes = Array.Empty<Axis>();

    public ChartPageViewModel()
        : this(Application.Current?.RequestedTheme ?? AppTheme.Light)
    {
    }

    public ChartPageViewModel(AppTheme theme)
    {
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

    public void ApplyTheme(AppTheme theme)
    {
        var isDark = theme == AppTheme.Dark;
        var accent = isDark
            ? new SKColor(0xA5, 0xB4, 0xFC)
            : new SKColor(0x63, 0x66, 0xF1);
        var text = isDark
            ? new SKColor(0x94, 0xA3, 0xB8)
            : new SKColor(0x64, 0x74, 0x8B);
        var grid = isDark
            ? new SKColor(0x33, 0x41, 0x55)
            : new SKColor(0xE2, 0xE8, 0xF0);
        var linePaint = new SolidColorPaint(accent) { StrokeThickness = 4 };

        Series = new ISeries[]
        {
            new LineSeries<double>
            {
                Name = "Temperature",
                Values = Temperatures,
                Stroke = linePaint,
                Fill = null,
                GeometrySize = 8,
                GeometryFill = linePaint,
                GeometryStroke = linePaint
            }
        };

        XAxes = new[] { CreateAxis("Sample", text, grid) };
        YAxes = new[] { CreateAxis("Temperature (°C)", text, grid, 15, 30) };
    }

    private static Axis CreateAxis(
        string name,
        SKColor text,
        SKColor grid,
        double? minLimit = null,
        double? maxLimit = null) =>
        new()
        {
            Name = name,
            NamePaint = new SolidColorPaint(text),
            LabelsPaint = new SolidColorPaint(text),
            SeparatorsPaint = new SolidColorPaint(grid) { StrokeThickness = 1 },
            NameTextSize = 16,
            TextSize = 13,
            MinLimit = minLimit,
            MaxLimit = maxLimit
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
