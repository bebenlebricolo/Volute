using LiveChartsCore.SkiaSharpView.Maui;
using Microsoft.Extensions.DependencyInjection;
using Microsoft.Extensions.Logging;
using SkiaSharp.Views.Maui.Controls.Hosting;
using VoluteProtoApp.Protocol;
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
	builder.Services.AddSingleton<BluetoothDevicesViewModel>();
	builder.Services.AddTransient<ChartPage>();
#if ANDROID
	builder.Services.AddSingleton<IBluetoothDeviceService, BluetoothDeviceService>();
	builder.Services.AddSingleton<IProtocolTransport, AndroidSppTransport>();
#else
	builder.Services.AddSingleton<IBluetoothDeviceService, UnsupportedBluetoothDeviceService>();
	builder.Services.AddSingleton<IProtocolTransport, UnsupportedProtocolTransport>();
#endif
	builder.Services.AddSingleton<VoluteProtocolClient>();

#if DEBUG
		builder.Logging.AddDebug();
#endif

		return builder.Build();
	}
}
