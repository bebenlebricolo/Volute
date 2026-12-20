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

The first hardware target is a HC-0x module using Bluetooth Classic SPP. A Raspberry Pico W using Bluetooth LE GATT is the planned future transport. Keeping the transport behind an abstraction will allow the protocol client and the UI to remain independent from these hardware choices.

## Application flow

The Shell currently provides three pages:

1. `MainPage` - the template home page.
2. `BluetoothDevicesPage` - loads paired devices after the runtime permission request, discovers nearby Classic devices, merges them by address and tracks the selected device.
3. `ChartPage` - displays deterministic fake temperatures through `ChartPageViewModel`.

The device selection is only a UI selection for now. Opening an SPP socket and feeding real measurements into the chart are the next steps.

## Bluetooth transport

For the HC-0x prototype, the Android implementation will use the native `Android.Bluetooth` APIs and `BluetoothSocket` with the standard SPP UUID:

```text
00001101-0000-1000-8000-00805F9B34FB
```

No Bluetooth NuGet package is required for this Android SPP implementation. `Plugin.BLE` is reserved for the future Pico W GATT transport; it does not implement Bluetooth Classic SPP.

`BluetoothDevicesPage` lists paired devices and discovers nearby Classic devices through `IBluetoothDeviceService`. The Android implementation uses `BluetoothAdapter` and discovery broadcasts; other targets currently report a clear not-supported error. Selecting a device updates the page selection only.

The Bluetooth socket implementation itself is not written yet. The current pass provides the device-list flow and permissions; connecting to the selected device is the next step.

### Android permissions

The application supports both device discovery and SPP connections. `Platforms/Android/AndroidManifest.xml` declares:

* `BLUETOOTH` and `BLUETOOTH_ADMIN` on Android 11 and lower.
* `ACCESS_FINE_LOCATION` on Android 11 and lower for device discovery.
* `BLUETOOTH_SCAN` and `BLUETOOTH_CONNECT` on Android 12 and higher.

`BLUETOOTH_SCAN` uses `neverForLocation` because the application does not derive physical location from scan results. On Android 11 and lower, location services must also be enabled for discovery.

`Platforms/Android/BluetoothPermissions.cs` provides `RequestAsync(Activity)` for the runtime permission request. `BluetoothDeviceService` calls it before paired-device listing and discovery, and `MainActivity` forwards Android's permission result to this helper. A denied request can require the user to grant the permission from Android system settings.

## Chart smoke test

`ChartPage` is a small rendering smoke test using LiveCharts2 and SkiaSharp. It displays 24 deterministic fake temperature samples and does not require Bluetooth or a protocol client.

The page is registered as the `ChartPage` Shell route and appears alongside Home and Bluetooth devices. Its `ChartPageViewModel` owns the fake data, series and axes. LiveCharts2 and SkiaSharp are initialized with `UseLiveCharts()` and `UseSkiaSharp()` in `MauiProgram.cs`; both calls are required.

The package is `LiveChartsCore.SkiaSharpView.Maui`; its core is MIT-licensed and does not require a Syncfusion license key. Syncfusion was evaluated initially but is not used by the current prototype.

## Build

Prerequisites:

* .NET 11 SDK.
* The `maui-android` workload for Android builds.
* The `maui-ios` workload and an appropriate Apple build environment when targeting iOS.

From this directory:

```sh
dotnet restore VoluteProtoApp/VoluteProtoApp.csproj
dotnet build VoluteProtoApp/VoluteProtoApp.csproj -f net11.0-android
```

The project also targets `net11.0` as a library for shared-code consumers and tests. Platform targets use `OutputType=Exe` through the conditional property in the project file. On non-Linux hosts, the iOS target is appended to the target list.

## Design guidelines

This application will have its own C# core projects:

* `VoluteProtocolClient` - a C# client that maps all the endpoints provided by the Volute prototype client protocol and allows sending commands over a Bluetooth link from the host device. The transport abstraction will support Android SPP first, then Android and iOS Bluetooth GATT endpoints.
* `VoluteProtocolClient.Tests` - an NUnit project that tests the protocol client through unit testing. It will check contracts are met and generally secure development.

These projects are planned for a later pass; they are not created by the current device-list and chart smoke tests.
