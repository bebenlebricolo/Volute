using Moq;
using VoluteProtoApp.Services;
using VoluteProtoApp.ViewModels;

namespace VoluteProtoCore.Tests;

public sealed class BluetoothDevicesViewModelTests
{
    private readonly Mock<IBluetoothDeviceService> _service = new();

    [SetUp]
    public void SetUp() => _service.Reset();

    [Test]
    public async Task RefreshAsync_LoadsPairedDevicesAndUpdatesStatus()
    {
        _service.Setup(service => service.GetPairedDevicesAsync(It.IsAny<CancellationToken>()))
            .ReturnsAsync(Devices(new BluetoothDeviceInfo("AA", "HC-05", true)));
        var viewModel = CreateViewModel();

        await viewModel.RefreshAsync();

        Assert.That(viewModel.Devices.Count, Is.EqualTo(1));
        Assert.That(viewModel.Devices[0].DisplayName, Is.EqualTo("HC-05"));
        Assert.That(viewModel.StatusMessage, Does.Contain("1 paired device"));
        Assert.That(viewModel.IsBusy, Is.False);
        Assert.That(viewModel.HasError, Is.False);
        _service.Verify(service => service.GetPairedDevicesAsync(It.IsAny<CancellationToken>()), Times.Once);
    }

    [Test]
    public async Task DiscoverAsync_MergesDevicesAndPreservesPairedState()
    {
        _service.Setup(service => service.GetPairedDevicesAsync(It.IsAny<CancellationToken>()))
            .ReturnsAsync(Devices(new BluetoothDeviceInfo("AA", "HC-05", true)));
        _service.Setup(service => service.DiscoverDevicesAsync(It.IsAny<CancellationToken>()))
            .ReturnsAsync(Devices(
                new BluetoothDeviceInfo("AA", "HC-05", false),
                new BluetoothDeviceInfo("BB", "HC-06", false)));
        var viewModel = CreateViewModel();

        await viewModel.DiscoverAsync();

        Assert.That(viewModel.Devices.Count, Is.EqualTo(2));
        Assert.That(viewModel.Devices.Count(device => device.Id == "AA" && device.IsPaired), Is.EqualTo(1));
        Assert.That(viewModel.Devices.Select(device => device.Id), Is.EqualTo(new[] { "AA", "BB" }));
        Assert.That(viewModel.StatusMessage, Is.EqualTo("2 device(s) found."));
        _service.Verify(service => service.DiscoverDevicesAsync(It.IsAny<CancellationToken>()), Times.Once);
    }

    [Test]
    public async Task DiscoverAsync_WithNoDevices_ShowsEmptyStatus()
    {
        _service.Setup(service => service.GetPairedDevicesAsync(It.IsAny<CancellationToken>()))
            .ReturnsAsync(Devices());
        _service.Setup(service => service.DiscoverDevicesAsync(It.IsAny<CancellationToken>()))
            .ReturnsAsync(Devices());
        var viewModel = CreateViewModel();

        await viewModel.DiscoverAsync();

        Assert.That(viewModel.Devices, Is.Empty);
        Assert.That(viewModel.StatusMessage, Is.EqualTo("No Bluetooth devices found."));
    }

    [Test]
    public async Task RefreshAsync_WhenServiceFails_CapturesErrorAndResetsBusyState()
    {
        _service.Setup(service => service.GetPairedDevicesAsync(It.IsAny<CancellationToken>()))
            .ThrowsAsync(new UnauthorizedAccessException("Permission denied"));
        var viewModel = CreateViewModel();

        await viewModel.RefreshAsync();

        Assert.That(viewModel.HasError, Is.True);
        Assert.That(viewModel.ErrorMessage, Is.EqualTo("Permission denied"));
        Assert.That(viewModel.StatusMessage, Is.EqualTo("Bluetooth operation failed."));
        Assert.That(viewModel.IsBusy, Is.False);
    }

    [Test]
    public async Task RefreshAsync_WhileBusy_DoesNotStartParallelOperation()
    {
        var completion = new TaskCompletionSource<IReadOnlyList<BluetoothDeviceInfo>>(
            TaskCreationOptions.RunContinuationsAsynchronously);
        _service.Setup(service => service.GetPairedDevicesAsync(It.IsAny<CancellationToken>()))
            .Returns(completion.Task);
        var viewModel = CreateViewModel();

        var firstRefresh = viewModel.RefreshAsync();
        await viewModel.RefreshAsync();

        Assert.That(viewModel.IsBusy, Is.True);
        Assert.That(viewModel.RefreshCommand.CanExecute(null), Is.False);
        _service.Verify(service => service.GetPairedDevicesAsync(It.IsAny<CancellationToken>()), Times.Once);

        completion.SetResult(Devices());
        await firstRefresh;

        Assert.That(viewModel.IsBusy, Is.False);
        Assert.That(viewModel.RefreshCommand.CanExecute(null), Is.True);
    }

    [Test]
    public async Task InitializeAsync_LoadsPairedDevicesOnlyOnce()
    {
        _service.Setup(service => service.GetPairedDevicesAsync(It.IsAny<CancellationToken>()))
            .ReturnsAsync(Devices());
        var viewModel = CreateViewModel();

        await viewModel.InitializeAsync();
        await viewModel.InitializeAsync();

        _service.Verify(service => service.GetPairedDevicesAsync(It.IsAny<CancellationToken>()), Times.Once);
    }

    [Test]
    public void SelectedDevice_UpdatesSelectionSummary()
    {
        var viewModel = CreateViewModel();

        viewModel.SelectedDevice = new BluetoothDeviceInfo("AA", "HC-05", true);

        Assert.That(viewModel.SelectionSummary, Is.EqualTo("Selected: HC-05 (AA)"));
    }

    private BluetoothDevicesViewModel CreateViewModel() => new(_service.Object);

    private static IReadOnlyList<BluetoothDeviceInfo> Devices(params BluetoothDeviceInfo[] devices) => devices;
}
