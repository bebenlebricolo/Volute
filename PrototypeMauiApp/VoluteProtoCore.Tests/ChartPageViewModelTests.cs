using LiveChartsCore.SkiaSharpView;
using LiveChartsCore.SkiaSharpView.Painting;
using VoluteProtoApp.ViewModels;

namespace VoluteProtoCore.Tests;

public sealed class ChartPageViewModelTests
{
    [Test]
    public void Constructor_CreatesFakeTemperatureSeriesAndAxes()
    {
        var viewModel = new ChartPageViewModel(AppTheme.Light);
        var series = (LineSeries<double>)viewModel.Series.Single();

        Assert.That(viewModel.Series.Length, Is.EqualTo(1));
        Assert.That(series.Values!.Count, Is.EqualTo(24));
        Assert.That(viewModel.XAxes.Single().Name, Is.EqualTo("Sample"));
        Assert.That(viewModel.YAxes.Single().MinLimit, Is.EqualTo(15));
        Assert.That(viewModel.YAxes.Single().MaxLimit, Is.EqualTo(30));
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

    private static SolidColorPaint GetLinePaint(ChartPageViewModel viewModel) =>
        (SolidColorPaint)((LineSeries<double>)viewModel.Series[0]).Stroke!;
}
