using LiveChartsCore.SkiaSharpView.Maui;
using Microsoft.Extensions.DependencyInjection;
using Microsoft.Extensions.Logging;
using SkiaSharp.Views.Maui.Controls.Hosting;
using VoluteProtoApp.Services;
using VoluteProtoApp.ViewModels;

namespace VoluteProtoApp;

public static class MauiProgram
{
	public static MauiApp CreateMauiApp()
	{
		var builder = MauiApp.CreateBuilder();
		builder
			.UseSkiaSharp()
			.UseLiveCharts()
			.UseMauiApp<App>()
			.ConfigureFonts(fonts =>
			{
				fonts.AddFont("OpenSans-Regular.ttf", "OpenSansRegular");
				fonts.AddFont("OpenSans-Semibold.ttf", "OpenSansSemibold");
			});

	builder.Services.AddTransient<BluetoothDevicesPage>();
	builder.Services.AddTransient<BluetoothDevicesViewModel>();
#if ANDROID
	builder.Services.AddSingleton<IBluetoothDeviceService, BluetoothDeviceService>();
#else
	builder.Services.AddSingleton<IBluetoothDeviceService, UnsupportedBluetoothDeviceService>();
#endif

#if DEBUG
		builder.Logging.AddDebug();
#endif

		return builder.Build();
	}
}
