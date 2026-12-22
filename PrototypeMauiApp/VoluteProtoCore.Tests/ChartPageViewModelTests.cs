using LiveChartsCore.Defaults;
using LiveChartsCore.SkiaSharpView;
using LiveChartsCore.SkiaSharpView.Painting;
using Microsoft.Maui.ApplicationModel;
using Microsoft.Maui.Controls;
using VoluteProtoApp.Protocol;
using VoluteProtoApp.ViewModels;

namespace VoluteProtoCore.Tests;

public sealed class ChartPageViewModelTests
{
    [Test]
    public void Constructor_CreatesFakeTemperatureSeriesAndAxes()
    {
        var viewModel = new ChartPageViewModel(AppTheme.Light);
        var series = (LineSeries<ObservablePoint>)viewModel.Series[0];

        Assert.That(viewModel.Series.Length, Is.EqualTo(2));
        Assert.That(series.Values!.Count, Is.EqualTo(24));
        Assert.That(viewModel.XAxes.Single().Name, Is.EqualTo("Uptime (s)"));
        Assert.That(viewModel.YAxes.Single().Name, Is.EqualTo("Temperature (°C)"));
        Assert.That(viewModel.YAxes.Single().MinLimit, Is.Null);
        Assert.That(viewModel.YAxes.Single().MaxLimit, Is.Null);
    }

    [Test]
    public void ApplyTheme_ChangesLinePaintAndNotifiesSeries()
    {
        var viewModel = new ChartPageViewModel(AppTheme.Light);
        var lightPaint = GetLinePaint(viewModel);
        var seriesChanged = false;
        viewModel.PropertyChanged += (_, args) =>
        {
            if (args.PropertyName == nameof(viewModel.Series))
                seriesChanged = true;
        };

        viewModel.ApplyTheme(AppTheme.Dark);
        var darkPaint = GetLinePaint(viewModel);

        Assert.That(darkPaint.Color, Is.Not.EqualTo(lightPaint.Color));
        Assert.That(seriesChanged, Is.True);
    }

    [Test]
    public void ApplyTheme_ChangesAxisPaint()
    {
        var viewModel = new ChartPageViewModel(AppTheme.Light);
        var lightPaint = (SolidColorPaint)viewModel.XAxes[0].LabelsPaint!;

        viewModel.ApplyTheme(AppTheme.Dark);
        var darkPaint = (SolidColorPaint)viewModel.XAxes[0].LabelsPaint!;

        Assert.That(darkPaint.Color, Is.Not.EqualTo(lightPaint.Color));
    }

    [Test]
    public void AddTemperatureSample_BuildsRealSeriesAndPreservesSamplesOnThemeChange()
    {
        using var client = new VoluteProtocolClient(new UnsupportedProtocolTransport());
        var viewModel = new ChartPageViewModel(client, AppTheme.Light);

        viewModel.AddTemperatureSample(new TemperatureSample(4, 23.5, null));
        viewModel.AddTemperatureSample(new TemperatureSample(8, 24.0, 25.0));

        Assert.That(viewModel.SampleCount, Is.EqualTo(2));
        Assert.That(viewModel.DataStatus, Is.EqualTo("2 samples received"));
        Assert.That(viewModel.Series.Length, Is.EqualTo(2));

        var probe1 = (LineSeries<ObservablePoint>)viewModel.Series[0];
        var probe2 = (LineSeries<ObservablePoint>)viewModel.Series[1];
        var probe1Values = probe1.Values!;
        var probe2Values = probe2.Values!;
        Assert.That(probe1Values.First().X, Is.EqualTo(1.0));
        Assert.That(probe1Values.First().Y, Is.EqualTo(23.5));
        Assert.That(double.IsNaN(probe2Values.First().Y!.Value), Is.True);

        viewModel.ApplyTheme(AppTheme.Dark);
        Assert.That(viewModel.SampleCount, Is.EqualTo(2));
    }

    [Test]
    public void AddTemperatureSample_AppendsWithoutReplacingSeriesOrValues()
    {
        using var client = new VoluteProtocolClient(new UnsupportedProtocolTransport());
        var viewModel = new ChartPageViewModel(client, AppTheme.Light);
        var series = (LineSeries<ObservablePoint>)viewModel.Series[0];
        var values = series.Values!;

        viewModel.AddTemperatureSample(new TemperatureSample(4, 23.5, 24.0));

        Assert.That(viewModel.Series[0], Is.SameAs(series));
        Assert.That(series.Values, Is.SameAs(values));
        Assert.That(values.Count, Is.EqualTo(1));

        viewModel.AddTemperatureSample(new TemperatureSample(8, 24.0, 25.0));

        Assert.That(viewModel.Series[0], Is.SameAs(series));
        Assert.That(series.Values, Is.SameAs(values));
        Assert.That(values.Count, Is.EqualTo(2));
        Assert.That(values.First().X, Is.EqualTo(1.0));
    }

    private static SolidColorPaint GetLinePaint(ChartPageViewModel viewModel) =>
        (SolidColorPaint)((LineSeries<ObservablePoint>)viewModel.Series[0]).Stroke!;
}
