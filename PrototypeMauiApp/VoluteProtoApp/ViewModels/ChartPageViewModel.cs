using LiveChartsCore;
using LiveChartsCore.SkiaSharpView;
using LiveChartsCore.SkiaSharpView.Painting;
using SkiaSharp;

namespace VoluteProtoApp.ViewModels;

public class ChartPageViewModel
{
	public ISeries[] Series { get; }
	public Axis[] XAxes { get; }
	public Axis[] YAxes { get; }

	public ChartPageViewModel()
	{
		var temperatures = new[]
		{
			19.4, 19.8, 20.1, 20.0, 20.6, 21.2,
			21.8, 22.4, 23.1, 23.8, 24.2, 24.0,
			23.5, 22.9, 22.2, 21.7, 21.1, 20.8,
			20.4, 20.9, 21.5, 22.0, 21.6, 21.0
		};
		var linePaint = new SolidColorPaint(SKColors.DodgerBlue) { StrokeThickness = 4 };

		Series = new ISeries[]
		{
			new LineSeries<double>
			{
				Name = "Temperature",
				Values = temperatures,
				Stroke = linePaint,
				Fill = null,
				GeometrySize = 8,
				GeometryFill = linePaint,
				GeometryStroke = linePaint
			}
		};

		XAxes = new[]
		{
			new Axis { Name = "Sample" }
		};

		YAxes = new[]
		{
			new Axis
			{
				Name = "Temperature (°C)",
				MinLimit = 15,
				MaxLimit = 30
			}
		};
	}
}
