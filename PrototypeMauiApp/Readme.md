# Prototype Android application

This folder hosts a prototype application that will be wired on the Bluetooth SPP profile and decode the custom text protocol.
It will be a simpler version of the final Volute App, which will embed more functionality.

The point here is to try out:
* Acquiring data through the board's auto logging mode
* Acquiring data via custom commands
* Configuring the board via custom commands (through the Bluetooth Classic SPP mode, Android only)
* Displaying the temperature data on a chart

## Current scope

Android is the first target. The project also has a conditional iOS target for non-Linux hosts, but iOS has not been validated yet.

The first hardware target is a HC-0x module using Bluetooth Classic SPP. A Raspberry Pico W using Bluetooth LE GATT is the planned future transport. The protocol client and the UI are independent from the transport, so a GATT transport can be added later without changing the command codec.

## Application flow

The Shell currently provides three pages:

1. `MainPage` - the themed console with theme selection and navigation.
2. `BluetoothDevicesPage` - loads paired devices after the runtime permission request, discovers nearby Classic devices, merges them by address and tracks the selected device. **Connect** opens the SPP socket, calls `GET_INFO`, then selects `AUTO` mode for `EVT|TEMP` telemetry. **Disconnect** closes the transport.
3. `ChartPage` - consumes temperature samples from the shared protocol client and displays TEMP1/TEMP2 series. The deterministic fake-data constructor remains available for tests and design-time use.

## Appearance

The application supports light and dark themes through `AppThemeBinding` and a semantic Volute palette. The Home page includes a **System / Light / Dark** picker which sets `Application.UserAppTheme`; `System` follows the Android theme.

Cards, buttons, Shell colors, device rows and status messages use shared styles from `Resources/Styles`. `ChartPageViewModel.ApplyTheme` updates the LiveCharts line, labels and grid when `RequestedThemeChanged` fires, so the chart follows both the system theme and the manual picker without discarding samples.

## Bluetooth transport

For the HC-0x prototype, `Platforms/Android/AndroidSppTransport.cs` uses the native `Android.Bluetooth` APIs and `BluetoothSocket` with the standard SPP UUID:

```text
00001101-0000-1000-8000-00805F9B34FB
```

No Bluetooth NuGet package is required for this Android SPP implementation. `Plugin.BLE` is reserved for the future Pico W GATT transport; it does not implement Bluetooth Classic SPP.

`BluetoothDevicesPage` lists paired devices and discovers nearby Classic devices through `IBluetoothDeviceService`. The Android implementation uses `BluetoothAdapter` and discovery broadcasts; other targets currently report a clear not-supported error.

### Android permissions

The application supports both device discovery and SPP connections. `Platforms/Android/AndroidManifest.xml` declares:

* `BLUETOOTH` and `BLUETOOTH_ADMIN` on all API levels. These are normal install-time permissions, retained for OEM RFCOMM implementations that still check the legacy permission on Android 12+; they do not produce a runtime prompt.
* `ACCESS_FINE_LOCATION` on Android 11 and lower for device discovery.
* `BLUETOOTH_SCAN` and `BLUETOOTH_CONNECT` on Android 12 and higher, requested at runtime.

`BLUETOOTH_SCAN` uses `neverForLocation` because the application does not derive physical location from scan results. On Android 11 and lower, location services must also be enabled for discovery.

`Platforms/Android/BluetoothPermissions.cs` provides `RequestAsync(Activity)` for the runtime permission request. The device and SPP services call it before listing, discovery or connection, and `MainActivity` forwards Android's permission result to this helper. A denied request can require the user to grant the permission from Android system settings.

## Protocol client

`Protocol/VoluteProtocolClient.cs` exposes the firmware command set and keeps one request in flight at a time. `ProtocolCodec` encodes `CMD` and `NEXT` frames and parses `OK`, `ERR` and `EVT` frames, including empty OK payloads with or without the trailing pipe. `ProtocolLineDecoder` reassembles partial chunks, accepts CRLF, handles multiple frames per chunk and resynchronizes after malformed or oversized lines.

Responses are correlated by their echoed `SEQ` and have a configurable timeout. `ERR` responses become `ProtocolErrorException`; unknown error tokens remain generic protocol failures. `GET_INFO`, `GET_STATUS`, `GET_TEMP` and `GET_TEMP_UNCAL` also have typed response models.

The client exposes the implemented configuration commands (`SET_MODE`, sensor/log rates, window size, smoothing, session cancellation and `CLEAR_MEMORY`) and the draft wire commands (`SET_TEMP_CAL`, `SET_TIME`, `GET_TEMP_SAMPLE`, `GET_TEMP_RANGE` and `NEXT`). The draft commands are exposed for wire compatibility, but the current firmware answers them with `NOT_IMPLEMENTED` or `BAD_STATE`; their future pagination grammar is not emulated by the app.

## Temperature samples and chart

`EVT|TEMP|<t>,<p1>,<p2>` is decoded by `TemperatureSample`: `t` is in quarter-second units and each probe is either an invariant-culture Celsius value or `NA`. `TemperatureSeriesBuilder` converts samples to chart points, preserves invalid probes as gaps, ignores duplicates/out-of-order samples, bounds the buffer and unwraps the uint16 timestamp at 65536.

`ChartPageViewModel` subscribes to the shared client while the page is visible and builds two LiveCharts series, TEMP1 and TEMP2, against uptime in seconds. Each series keeps an `ObservableCollection<ObservablePoint>`: new samples are appended without replacing the series or its `Values` collection, and the oldest point is removed only when the buffer capacity is exceeded. Changing the theme rebuilds the paints without clearing the samples.

LiveCharts2 and SkiaSharp are initialized with `UseLiveCharts()` and `UseSkiaSharp()` in `MauiProgram.cs`; both calls are required. The package is `LiveChartsCore.SkiaSharpView.Maui`; its core is MIT-licensed and does not require a Syncfusion license key.

## Build

Prerequisites:

* .NET 11 SDK.
* The `maui-android` workload for Android builds.
* The `maui-ios` workload and an appropriate Apple build environment when targeting iOS.

From this directory:

```sh
dotnet restore VoluteProtoApp.slnx
dotnet build VoluteProtoApp.slnx
```

The application also targets `net11.0` as a library for shared-code consumers and tests. Platform targets use `OutputType=Exe` through the conditional property in the project file. On non-Linux hosts, the iOS target is appended to the target list.

## Tests and package management

`Directory.Packages.props` centralizes package versions for every project under `PrototypeMauiApp`; `PackageReference` items therefore omit local `Version` attributes. The application keeps its validated .NET 11 package versions, including `Microsoft.Maui.Controls` 11.0.20 and LiveCharts 2.2.0.

Run the complete solution tests with:

```sh
dotnet restore VoluteProtoApp.slnx
dotnet test VoluteProtoApp.slnx
```

`VoluteProtoCore.Tests` covers the protocol codec, stream reassembly, command correlation, errors and timeouts, temperature parsing, timestamp wrapping, Bluetooth device ViewModels, connection flow and chart ViewModels. The native Android adapter, SPP socket and broadcast receiver require on-device validation and are not replaced by these unit tests.

## Design guidelines

The protocol client currently lives in `VoluteProtoApp/Protocol` and can be extracted into a reusable project later. `VoluteProtoCore.Tests` already covers the current shared services, protocol client and ViewModels. A dedicated `VoluteProtocolClient.Tests` project can be added if the client is extracted; the future GATT transport should implement `IProtocolTransport` rather than duplicate the codec.
